#include "Basics/Assert.hpp"
#include "Basics/Logging.hpp"
#include "Basics/NotEnoughMemory.hpp"
#include "Basics/RunTasks.hpp"
#include "Basics/Stop.hpp"
#include "Basics/WordHash.hpp"
#include "Export/HostMeshes.hpp"
#include "Export/LevelOfGlbDetail.hpp"
#include "Facades/Facade.hpp"
#include "Geometry/Grid.hpp"
#include "Layout/Layout.hpp"
#include "Objects/BuildingObjects.hpp"
#include "Objects/MadeFrom.hpp"
#include "Objects/PartsOfBuildings.hpp"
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
#include <cstddef>
#include <cstdint>
#include <iterator>
#include <optional>
#include <span>
#include <utility>
#include <vector>

namespace CityGrammar {

namespace {

using Detail::IsStopped;
using Detail::StoppedError;
using Detail::WordHash;

// The hash of every byte of `part` that DistrictBuildings::mChanged compares.
std::uint64_t HashOfPart(const PartOfBuildings& part) noexcept {
    WordHash hash;
    hash.Add(part.mZero.mEast);
    hash.Add(part.mZero.mNorth);
    Detail::AddMesh(hash, part.mPoints, part.mTriangles, part.mColours);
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
    made.mColours = Detail::ColourRunsOf(part.mMesh.mParts);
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

// Makes the 3D buildings of a Settlement in their parts, one sub-step after the other, and takes
// over those of the Districts that didn't change since the last result.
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
        const Detail::SettlementOrigin& origin = Detail::SettlementAccess::OriginOf(settlement);
        Detail::BuildingObjectsSettings settings{.mFiles = origin.mRuleFiles,
                                                 .mSeed = origin.mSettings.mSeed,
                                                 .mRegion = origin.mSettings.mRegion,
                                                 .mDetail = *level};

        Detail::Stopwatch stopwatch(timed);
        Result<std::vector<std::optional<std::uint64_t>>> madeFrom =
            Detail::MadeFromHashes(layout, settings, mExecutor, mStop);
        if (IsStopped(mStop)) {
            return Unexpected(StoppedError());
        }
        if (!madeFrom.has_value()) {
            return Unexpected(std::move(madeFrom).error());
        }
        const double hashedMs = stopwatch.ElapsedMs();
        const std::vector<bool> make = ToMake(*madeFrom, detail, last);
        const auto madeCount = static_cast<std::size_t>(std::ranges::count(make, true));

        stopwatch = Detail::Stopwatch(timed);
        BuildingsOfSettlement made{
            .mDetail = detail, .mDistricts = {}, .mColours = Detail::MeshColours()};
        made.mDistricts.resize(layout.mDistricts.size());
        if (madeCount > 0) {
            settings.mDistricts = &make;
            Result<std::vector<Detail::PartOfBuildings>> parts = MakeParts(layout, settings);
            if (IsStopped(mStop)) {
                return Unexpected(StoppedError());
            }
            if (!parts.has_value()) {
                return Unexpected(std::move(parts).error());
            }
            stopwatch = Detail::Stopwatch(timed);
            for (Detail::PartOfBuildings& part : *parts) {
                CITY_GRAMMAR_ASSERT(part.mDistrict < made.mDistricts.size() && make[part.mDistrict],
                                    "its District exists and is made");
                made.mDistricts[part.mDistrict].mParts.push_back(PublicPart(std::move(part)));
            }
        }
        for (std::size_t d = 0; d < made.mDistricts.size(); ++d) {
            DistrictBuildings& district = made.mDistricts[d];
            // A District without a hash is refused by MakeBuildingObjects, so it has none here.
            district.mMadeFrom = (*madeFrom)[d].value_or(0);
            if (!make[d]) {
                // The host keeps both results, so the Parts are copied.
                const DistrictBuildings& kept = last->mDistricts[d];
                district.mParts = kept.mParts;
                district.mHash = kept.mHash;
                district.mChanged = false;
            }
        }
        const double movedMs = stopwatch.ElapsedMs();

        stopwatch = Detail::Stopwatch(timed);
        Compare(made, make, last);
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
            "Hashing what the buildings are made from took {:.1f} ms, making the buildings "
            "{:.1f} ms, joining them {:.1f} ms, handing the parts over and taking the others "
            "over {:.1f} ms and comparing them {:.1f} ms.",
            hashedMs, mMadeMs, mJoinedMs, movedMs, comparedMs);
        mProgress({.mStep = Step::Buildings, .mShare = 1.0});
        // The host may stop the work while it hears that the step has ended.
        if (IsStopped(mStop)) {
            return Unexpected(StoppedError());
        }
        Detail::Log(
            mLogSink, LogLevel::Info, LogSource::Settlement,
            "Made the 3D buildings of {} Districts in {} parts, took over {} Districts from "
            "the last result, {} Districts changed, in {:.0f} ms.",
            made.mDistricts.size(), partCount, made.mDistricts.size() - madeCount, changed,
            whole.ElapsedMs());
        return made;
    }

private:
    // Whether each District with a hash in `madeFrom` is made: all but those whose hash is that of
    // the District with the same number in `last`, when `last` was made in `detail`.
    static std::vector<bool> ToMake(const std::vector<std::optional<std::uint64_t>>& madeFrom,
                                    GlbDetail detail, const BuildingsOfSettlement* last) {
        std::vector<bool> make(madeFrom.size(), true);
        if (last == nullptr || last->mDetail != detail) {
            return make;
        }
        for (std::size_t d = 0; d < madeFrom.size() && d < last->mDistricts.size(); ++d) {
            const std::optional<std::uint64_t>& hash = madeFrom[d];
            make[d] = !hash.has_value() || *hash != last->mDistricts[d].mMadeFrom;
        }
        return make;
    }

    // The buildings of the Districts that `settings` asks for, of `layout`, joined into parts. The
    // objects are gone once the parts are made, so that they never take the memory beside the
    // parts for long.
    Result<std::vector<Detail::PartOfBuildings>>
    MakeParts(const Detail::Layout& layout, const Detail::BuildingObjectsSettings& settings) {
        const bool timed = Detail::Wants(mLogSink, LogLevel::Debug);
        const Detail::Stopwatch made(timed);
        Result<std::vector<Detail::BuildingObject>> objects =
            Detail::MakeBuildingObjects(layout, settings, mExecutor, mLogSink, mStop);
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

    // Sets the hash of each District of `made` that `make` says was made, one task for each of its
    // parts, and whether it changed since `last`. Those taken over have theirs. Leaves the rest
    // when the host stops the work.
    void Compare(BuildingsOfSettlement& made, const std::vector<bool>& make,
                 const BuildingsOfSettlement* last) {
        std::vector<const PartOfBuildings*> parts;
        for (std::size_t d = 0; d < made.mDistricts.size(); ++d) {
            if (make[d]) {
                for (const PartOfBuildings& part : made.mDistricts[d].mParts) {
                    parts.push_back(&part);
                }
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
            if (!make[d]) {
                continue;
            }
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
