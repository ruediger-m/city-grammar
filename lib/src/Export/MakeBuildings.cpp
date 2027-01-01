#include "Basics/Assert.hpp"
#include "Basics/Hash.hpp"
#include "Basics/Logging.hpp"
#include "Basics/NotEnoughMemory.hpp"
#include "Basics/RunTasks.hpp"
#include "Basics/Stop.hpp"
#include "Export/LevelOfGlbDetail.hpp"
#include "Facades/Facade.hpp"
#include "Geometry/Grid.hpp"
#include "Layout/Layout.hpp"
#include "Objects/BuildingObjects.hpp"
#include "Objects/PartsOfBuildings.hpp"
#include "Rules/Colours.hpp"
#include "Settlement/SettlementAccess.hpp"

#include <CityGrammar/Buildings.hpp>
#include <CityGrammar/Executor.hpp>
#include <CityGrammar/Export.hpp>
#include <CityGrammar/Log.hpp>
#include <CityGrammar/Mesh.hpp>
#include <CityGrammar/Result.hpp>
#include <CityGrammar/Settlement.hpp>

#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <iterator>
#include <optional>
#include <span>
#include <string>
#include <utility>
#include <vector>

namespace CityGrammar {

namespace {

using Detail::IsStopped;
using Detail::StoppedError;

// A hash that takes one word after the other, each mixed in as Hash mixes a coordinate. It only
// compares two results on one system, so it needs no StreamId and draws no random value.
class WordHash {
public:
    void Add(std::uint64_t word) noexcept {
        mState = Detail::MixBits(mState ^ (word * Detail::kGoldenGamma));
    }

    void Add(double value) noexcept { Add(std::bit_cast<std::uint64_t>(value)); }

    // Two words of 32 bits as one, so that a mesh takes half as many steps.
    void Add(std::uint32_t low, std::uint32_t high) noexcept {
        Add(static_cast<std::uint64_t>(low) | (static_cast<std::uint64_t>(high) << 32U));
    }

    void Add(float low, float high) noexcept {
        Add(std::bit_cast<std::uint32_t>(low), std::bit_cast<std::uint32_t>(high));
    }

    [[nodiscard]] std::uint64_t Value() const noexcept { return mState; }

private:
    std::uint64_t mState = 0;
};

// The hash of every byte of `part` that DistrictBuildings::mChanged compares.
std::uint64_t HashOfPart(const PartOfBuildings& part) noexcept {
    WordHash hash;
    hash.Add(part.mZero.mEast);
    hash.Add(part.mZero.mNorth);
    hash.Add(static_cast<std::uint64_t>(part.mPoints.size()));
    for (const MeshPoint& point : part.mPoints) {
        hash.Add(point.mPosition[0], point.mPosition[1]);
        hash.Add(point.mPosition[2], point.mNormal[0]);
        hash.Add(point.mNormal[1], point.mNormal[2]);
    }
    hash.Add(static_cast<std::uint64_t>(part.mTriangles.size()));
    for (const std::array<std::uint32_t, 3>& triangle : part.mTriangles) {
        hash.Add(triangle[0], triangle[1]);
        hash.Add(static_cast<std::uint64_t>(triangle[2]));
    }
    hash.Add(static_cast<std::uint64_t>(part.mColours.size()));
    for (const ColourTriangles& colour : part.mColours) {
        hash.Add(static_cast<std::uint64_t>(colour.mColour));
        hash.Add(static_cast<std::uint64_t>(colour.mFirstPoint));
        hash.Add(static_cast<std::uint64_t>(colour.mPointCount));
        hash.Add(static_cast<std::uint64_t>(colour.mFirstTriangle));
        hash.Add(static_cast<std::uint64_t>(colour.mTriangleCount));
    }
    hash.Add(static_cast<std::uint64_t>(part.mBuildings.size()));
    for (const BuildingTriangles& building : part.mBuildings) {
        hash.Add(static_cast<std::uint64_t>(building.mBuilding));
        hash.Add(static_cast<std::uint64_t>(building.mFirstTriangle));
        hash.Add(static_cast<std::uint64_t>(building.mTriangleCount));
    }
    return hash.Value();
}

// `part` for the host: its points and triangles moved over, not copied, and its zero point in
// metres.
PartOfBuildings PublicPart(Detail::PartOfBuildings&& part) {
    PartOfBuildings made;
    made.mZero = {.mEast = Detail::GuToMetres(part.mZero.mEast),
                  .mNorth = Detail::GuToMetres(part.mZero.mNorth)};
    made.mPoints = std::move(part.mMesh.mPoints);
    made.mTriangles = std::move(part.mMesh.mTriangles);
    made.mColours.reserve(part.mMesh.mParts.size());
    for (const Detail::FacadePart& colour : part.mMesh.mParts) {
        made.mColours.push_back({.mColour = static_cast<std::uint32_t>(colour.mColour),
                                 .mFirstPoint = colour.mFirstPoint,
                                 .mPointCount = colour.mPointCount,
                                 .mFirstTriangle = colour.mFirstTriangle,
                                 .mTriangleCount = colour.mTriangleCount});
    }
    made.mBuildings.reserve(part.mRuns.size());
    for (const Detail::BuildingTriangles& run : part.mRuns) {
        made.mBuildings.push_back({.mBuilding = run.mBuilding,
                                   .mFirstTriangle = run.mFirstTriangle,
                                   .mTriangleCount = run.mTriangleCount});
    }
    part.mRuns = {};
    part.mMesh.mParts = {};
    return made;
}

// Every colour of the library, in the order of Colours().
std::vector<MeshColour> MeshColours() {
    std::vector<MeshColour> colours;
    for (const Detail::NamedColour& colour : Detail::Colours()) {
        colours.push_back({.mName = std::string(colour.mName), .mRgb = colour.mRgb});
    }
    return colours;
}

// Makes the 3D buildings of a Settlement in their parts, one sub-step after the other.
class BuildingsMaker {
public:
    BuildingsMaker(Executor* executor, LogSink* logSink, ProgressRef progress,
                   const std::atomic<bool>* stop) noexcept
        : mExecutor(executor), mLogSink(logSink), mProgress(progress), mStop(stop) {}

    Result<BuildingsOfSettlement> Make(const Settlement& settlement, GlbDetail detail,
                                       const BuildingsOfSettlement* last) {
        if (IsStopped(mStop)) {
            return Unexpected(StoppedError());
        }
        const std::optional<Detail::LevelOfDetail> level = Detail::LevelOf(detail);
        if (!level.has_value()) {
            return Unexpected(Detail::DetailOutOfRange(detail));
        }
        mProgress({.mStep = Step::Buildings, .mShare = 0.0});
        if (IsStopped(mStop)) {
            return Unexpected(StoppedError());
        }
        const bool timed = Detail::Wants(mLogSink, LogLevel::Debug);
        const Detail::Stopwatch whole(timed || Detail::Wants(mLogSink, LogLevel::Info));
        const Detail::Layout& layout = Detail::SettlementAccess::LayoutOf(settlement);

        Detail::Stopwatch stopwatch(timed);
        Result<std::vector<Detail::PartOfBuildings>> parts = MakeParts(settlement, *level);
        if (IsStopped(mStop)) {
            return Unexpected(StoppedError());
        }
        if (!parts.has_value()) {
            return Unexpected(std::move(parts).error());
        }

        stopwatch = Detail::Stopwatch(timed);
        BuildingsOfSettlement made{.mDetail = detail, .mDistricts = {}, .mColours = MeshColours()};
        made.mDistricts.resize(layout.mDistricts.size());
        for (Detail::PartOfBuildings& part : *parts) {
            CITY_GRAMMAR_ASSERT(part.mDistrict < made.mDistricts.size(), "its District exists");
            made.mDistricts[part.mDistrict].mParts.push_back(PublicPart(std::move(part)));
        }
        parts->clear();
        parts->shrink_to_fit();
        const double movedMs = stopwatch.ElapsedMs();

        stopwatch = Detail::Stopwatch(timed);
        Compare(made, last);
        if (IsStopped(mStop)) {
            return Unexpected(StoppedError());
        }
        const double comparedMs = stopwatch.ElapsedMs();

        std::size_t partCount = 0;
        std::size_t changed = 0;
        for (const DistrictBuildings& district : made.mDistricts) {
            partCount += district.mParts.size();
            changed += district.mChanged ? 1U : 0U;
        }
        Detail::Log(
            mLogSink, LogLevel::Debug, LogSource::Settlement,
            "Making the buildings took {:.1f} ms, joining them {:.1f} ms, handing the parts "
            "over {:.1f} ms and comparing them {:.1f} ms.",
            mMadeMs, mJoinedMs, movedMs, comparedMs);
        mProgress({.mStep = Step::Buildings, .mShare = 1.0});
        // The host may stop the work while it hears that the step has ended.
        if (IsStopped(mStop)) {
            return Unexpected(StoppedError());
        }
        Detail::Log(mLogSink, LogLevel::Info, LogSource::Settlement,
                    "Made the 3D buildings of {} Districts in {} parts, {} Districts changed, in "
                    "{:.0f} ms.",
                    made.mDistricts.size(), partCount, changed, whole.ElapsedMs());
        return made;
    }

private:
    // The buildings of `settlement` in `level`, joined into parts. The objects are gone once the
    // parts are made, so that they never take the memory beside the parts for long.
    Result<std::vector<Detail::PartOfBuildings>> MakeParts(const Settlement& settlement,
                                                           Detail::LevelOfDetail level) {
        const bool timed = Detail::Wants(mLogSink, LogLevel::Debug);
        const Detail::Layout& layout = Detail::SettlementAccess::LayoutOf(settlement);
        const Detail::SettlementOrigin& origin = Detail::SettlementAccess::OriginOf(settlement);
        const Detail::Stopwatch made(timed);
        Result<std::vector<Detail::BuildingObject>> objects =
            Detail::MakeBuildingObjects(layout,
                                        {.mFiles = origin.mRuleFiles,
                                         .mSeed = origin.mSettings.mSeed,
                                         .mRegion = origin.mSettings.mRegion,
                                         .mDetail = level},
                                        mExecutor, mLogSink, mStop);
        mMadeMs = made.ElapsedMs();
        if (!objects.has_value()) {
            return Unexpected(std::move(objects).error());
        }
        if (IsStopped(mStop)) {
            return Unexpected(StoppedError());
        }
        const Detail::Stopwatch joined(timed);
        Result<std::vector<Detail::PartOfBuildings>> parts =
            Detail::MakePartsOfBuildings(layout, *objects, mExecutor, mStop);
        mJoinedMs = joined.ElapsedMs();
        return parts;
    }

    // Sets the hash of each District of `made`, one task for each part, and whether it changed
    // since `last`. Leaves the rest when the host stops the work.
    void Compare(BuildingsOfSettlement& made, const BuildingsOfSettlement* last) {
        std::vector<const PartOfBuildings*> parts;
        for (const DistrictBuildings& district : made.mDistricts) {
            for (const PartOfBuildings& part : district.mParts) {
                parts.push_back(&part);
            }
        }
        std::vector<std::uint64_t> hashes(parts.size(), 0);
        Detail::RunTasks(mExecutor, parts.size(), [&](std::size_t i) {
            if (!IsStopped(mStop)) {
                hashes[i] = HashOfPart(*parts[i]);
            }
        });
        if (IsStopped(mStop)) {
            return;
        }
        const bool sameDetail = last != nullptr && last->mDetail == made.mDetail;
        std::size_t next = 0;
        for (std::size_t d = 0; d < made.mDistricts.size(); ++d) {
            DistrictBuildings& district = made.mDistricts[d];
            WordHash hash;
            hash.Add(static_cast<std::uint64_t>(made.mDetail));
            hash.Add(static_cast<std::uint64_t>(district.mParts.size()));
            for (const std::uint64_t ofPart :
                 std::span(hashes).subspan(next, district.mParts.size())) {
                hash.Add(ofPart);
            }
            next += district.mParts.size();
            district.mHash = hash.Value();
            district.mChanged = !(sameDetail && d < last->mDistricts.size() &&
                                  last->mDistricts[d].mHash == district.mHash);
        }
    }

    Executor* mExecutor;
    LogSink* mLogSink;
    ProgressRef mProgress;
    const std::atomic<bool>* mStop;
    double mMadeMs = 0.0;
    double mJoinedMs = 0.0;
};

} // namespace

Result<BuildingsOfSettlement> MakeBuildings(const Settlement& settlement, GlbDetail detail,
                                            Executor* executor, LogSink* logSink,
                                            const BuildingsOfSettlement* last, ProgressRef progress,
                                            const std::atomic<bool>* stop) noexcept {
    try {
        return BuildingsMaker(executor, logSink, progress, stop).Make(settlement, detail, last);
    } catch (...) {
        return Unexpected(Detail::NotEnoughMemory("make the buildings"));
    }
}

std::uint32_t BuildingOfTriangle(const PartOfBuildings& part, std::size_t triangle) noexcept {
    CITY_GRAMMAR_ASSERT(triangle < part.mTriangles.size(), "the triangle exists");
    // The last run that begins at or before the triangle holds it.
    const auto after =
        std::ranges::upper_bound(part.mBuildings, triangle, {}, &BuildingTriangles::mFirstTriangle);
    CITY_GRAMMAR_ASSERT(after != part.mBuildings.begin(), "the runs cover every triangle");
    return std::prev(after)->mBuilding;
}

Result<std::vector<BuildingTriangles>> TrianglesOfBuilding(const PartOfBuildings& part,
                                                           std::uint32_t building) noexcept {
    try {
        std::vector<BuildingTriangles> runs;
        for (const BuildingTriangles& run : part.mBuildings) {
            if (run.mBuilding == building) {
                runs.push_back(run);
            }
        }
        return runs;
    } catch (...) {
        return Unexpected(Detail::NotEnoughMemory("list the triangles of a building"));
    }
}

} // namespace CityGrammar
