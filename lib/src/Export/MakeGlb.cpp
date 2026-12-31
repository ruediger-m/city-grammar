#include "Basics/Logging.hpp"
#include "Basics/Stop.hpp"
#include "Export/Glb.hpp"
#include "Export/SettlementGlb.hpp"
#include "Facades/Facade.hpp"
#include "Layout/Layout.hpp"
#include "Objects/BuildingObjects.hpp"
#include "Objects/GroundObjects.hpp"
#include "Rules/Facts.hpp"
#include "Settlement/SettlementAccess.hpp"
#include "SettlementFile/CompassSides.hpp"
#include "SettlementFile/Version.hpp"

#include <CityGrammar/Executor.hpp>
#include <CityGrammar/Export.hpp>
#include <CityGrammar/Log.hpp>
#include <CityGrammar/Plan.hpp>
#include <CityGrammar/Result.hpp>
#include <CityGrammar/Settlement.hpp>
#include <CityGrammar/SettlementSettings.hpp>

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <format>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <vector>

namespace CityGrammar {

namespace {

using Detail::IsStopped;
using Detail::StoppedError;

std::optional<Detail::LevelOfDetail> LevelOf(GlbDetail detail) noexcept {
    switch (detail) {
    case GlbDetail::Simpler:
        return Detail::LevelOfDetail::Simpler;
    case GlbDetail::WallsAndRoofs:
        return Detail::LevelOfDetail::WallsAndRoofs;
    case GlbDetail::Full:
        return Detail::LevelOfDetail::Full;
    }
    return std::nullopt;
}

// Adds the values of a line that is there, `line` "River" or "Railway": `line` with the value
// `yes`, then its side, distance and width, each if it was set, such as `west`, `280 m` and
// `45.5 m`.
void AddLineValues(std::vector<OriginValue>& values, std::string_view line,
                   const std::optional<CompassSide>& side, const std::optional<double>& distanceM,
                   const std::optional<double>& widthM) {
    values.push_back({.mName = std::string(line), .mValue = "yes"});
    if (side.has_value()) {
        values.push_back({.mName = std::format("{} side", line),
                          .mValue = std::string(Detail::CompassSideWord(*side))});
    }
    if (distanceM.has_value()) {
        values.push_back(
            {.mName = std::format("{} distance", line), .mValue = std::format("{} m", *distanceM)});
    }
    if (widthM.has_value()) {
        values.push_back(
            {.mName = std::format("{} width", line), .mValue = std::format("{} m", *widthM)});
    }
}

// Makes the GLB file of a Settlement, one step after the other, and tells `progress` of each.
class GlbMaker {
public:
    GlbMaker(Executor* executor, LogSink* logSink, ProgressRef progress,
             const std::atomic<bool>* stop) noexcept
        : mExecutor(executor), mLogSink(logSink), mProgress(progress), mStop(stop) {}

    Result<std::vector<std::uint8_t>> Make(const Settlement& settlement,
                                           const GlbOptions& options) {
        const Detail::Stopwatch whole(Detail::Wants(mLogSink, LogLevel::Info));
        if (IsStopped(mStop)) {
            return Unexpected(StoppedError());
        }
        const std::optional<Detail::LevelOfDetail> level = LevelOf(options.mDetail);
        if (!level.has_value()) {
            return Unexpected(
                Error{.mCode = ErrorCode::OutOfRange,
                      .mMessage =
                          std::format("The detail {} is none of simpler, walls_and_roofs and full",
                                      static_cast<int>(options.mDetail)),
                      .mKeyPath = "detail"});
        }
        const Detail::Layout& layout = Detail::SettlementAccess::LayoutOf(settlement);
        const Detail::SettlementOrigin& origin = Detail::SettlementAccess::OriginOf(settlement);

        Result<std::vector<Detail::BuildingObject>> buildings = Run(Step::Buildings, [&] {
            return Detail::MakeBuildingObjects(layout,
                                               {.mFiles = origin.mRuleFiles,
                                                .mSeed = origin.mSettings.mSeed,
                                                .mRegion = origin.mSettings.mRegion,
                                                .mDetail = *level},
                                               mExecutor, mLogSink, mStop);
        });
        if (!buildings.has_value()) {
            return Unexpected(std::move(buildings).error());
        }
        Result<Detail::GroundObjects> ground = Run(Step::Ground, [&] {
            return Result<Detail::GroundObjects>(
                Detail::MakeGroundObjects(layout, mExecutor, mLogSink, mStop));
        });
        if (!ground.has_value()) {
            return Unexpected(std::move(ground).error());
        }
        Result<std::vector<std::uint8_t>> bytes =
            Run(Step::Encoding, [&]() -> Result<std::vector<std::uint8_t>> {
                const std::vector<OriginValue> values = OriginValuesOf(settlement);
                const Detail::GlbScene scene =
                    Detail::SettlementScene(layout, *buildings, *ground, values, mStop);
                if (IsStopped(mStop)) {
                    return Unexpected(StoppedError());
                }
                return Detail::EncodeGlb(scene, mStop);
            });
        if (!bytes.has_value()) {
            return bytes;
        }
        // The host may stop the work while it hears that the last step has ended.
        if (IsStopped(mStop)) {
            return Unexpected(StoppedError());
        }
        Detail::Log(mLogSink, LogLevel::Info, LogSource::Settlement,
                    "Made a GLB file of {} bytes with {} buildings and {} trees in {:.0f} ms.",
                    bytes->size(), buildings->size(), ground->mTrees.size(), whole.ElapsedMs());
        return bytes;
    }

private:
    // Runs `work`, one step that returns a Result, between its progress of 0 and of 1, and logs its
    // time. Returns ErrorCode::Stopped when the host has stopped the work, before the step or
    // during it, and else what the step returns.
    template <class Work>
    std::invoke_result_t<const Work&> Run(Step step, const Work& work) {
        if (IsStopped(mStop)) {
            return Unexpected(StoppedError());
        }
        mProgress({.mStep = step, .mShare = 0.0});
        if (IsStopped(mStop)) {
            return Unexpected(StoppedError());
        }
        const Detail::Stopwatch stopwatch(Detail::Wants(mLogSink, LogLevel::Debug));
        std::invoke_result_t<const Work&> done = work();
        // A step that was stopped may still have finished, or have found a mistake on the way:
        // either way the host asked for nothing more.
        if (IsStopped(mStop)) {
            return Unexpected(StoppedError());
        }
        if (!done.has_value()) {
            return done;
        }
        Detail::Log(mLogSink, LogLevel::Debug, LogSource::Settlement, "{} took {:.1f} ms.",
                    ToString(step), stopwatch.ElapsedMs());
        mProgress({.mStep = step, .mShare = 1.0});
        return done;
    }

    Executor* mExecutor;
    LogSink* mLogSink;
    ProgressRef mProgress;
    const std::atomic<bool>* mStop;
};

} // namespace

std::vector<OriginValue> OriginValuesOf(const Settlement& settlement) noexcept {
    const Detail::SettlementOrigin& origin = Detail::SettlementAccess::OriginOf(settlement);
    const SettlementSettings& settings = origin.mSettings;
    std::vector<OriginValue> values = {
        {.mName = "City Grammar", .mValue = Detail::VersionText(Detail::ThisVersion())},
        {.mName = "Seed", .mValue = std::format("{}", settings.mSeed)},
        {.mName = "Borough", .mValue = settings.mBorough ? "yes" : "no"}};
    if (settings.mRiver.has_value()) {
        AddLineValues(values, "River", settings.mRiver->mSide, settings.mRiver->mDistanceM,
                      settings.mRiver->mWidthM);
    }
    if (settings.mRailway.has_value()) {
        AddLineValues(values, "Railway", settings.mRailway->mSide, settings.mRailway->mDistanceM,
                      std::nullopt);
    }
    values.push_back(
        {.mName = "Region", .mValue = std::string(Detail::RegionWord(settings.mRegion))});
    const std::span<const SettlementPhase> phases = settlement.Phases();
    for (std::size_t i = 0; i < phases.size(); ++i) {
        const SettlementPhase& phase = phases[i];
        const std::size_t number = i + 1;
        std::string kinds;
        for (const std::string& kind : phase.mDistrictKinds) {
            kinds += kinds.empty() ? kind : ", " + kind;
        }
        values.push_back({.mName = std::format("Phase {} Era", number), .mValue = phase.mEra});
        values.push_back(
            {.mName = std::format("Phase {} District Kinds", number), .mValue = std::move(kinds)});
        values.push_back({.mName = std::format("Phase {} Rank", number),
                          .mValue = std::string(Detail::RankWord(phase.mRank))});
        values.push_back({.mName = std::format("Phase {} Main Buildings", number),
                          .mValue = std::format("{}", phase.mMainBuildingsMade)});
        values.push_back({.mName = std::format("Phase {} Main Buildings asked for", number),
                          .mValue = std::format("{}", phase.mMainBuildingsAsked)});
        // A Settlement made without its origin knows nothing of its Rule Files, so it says none.
        if (i < origin.mBuiltInRuleFile.size() && !origin.mBuiltInRuleFile[i]) {
            values.push_back(
                {.mName = std::format("Phase {} Rule File", number), .mValue = "changed"});
        }
    }
    return values;
}

Result<std::vector<std::uint8_t>> MakeGlb(const Settlement& settlement, const GlbOptions& options,
                                          Executor* executor, LogSink* logSink,
                                          ProgressRef progress,
                                          const std::atomic<bool>* stop) noexcept {
    try {
        return GlbMaker(executor, logSink, progress, stop).Make(settlement, options);
    } catch (...) {
        return Unexpected(Error{.mCode = ErrorCode::FileWriteFailed,
                                .mMessage = "There was not enough memory to make the GLB file"});
    }
}

} // namespace CityGrammar
