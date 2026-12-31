#include "Basics/Logging.hpp"
#include "Basics/Stop.hpp"
#include "Blocks/Blocks.hpp"
#include "Growth/Growth.hpp"
#include "Growth/Phases.hpp"
#include "Growth/RiverAndRailway.hpp"
#include "Layout/Layout.hpp"
#include "Layout/LotsFacts.hpp"
#include "Lots/Lots.hpp"
#include "Placement/Amenities.hpp"
#include "Placement/DistrictPlacement.hpp"
#include "Placement/Placement.hpp"
#include "Placement/PlantTrees.hpp"
#include "Rules/Facts.hpp"
#include "Rules/RuleFile.hpp"
#include "Settlement/SettlementAccess.hpp"

#include <CityGrammar/Executor.hpp>
#include <CityGrammar/Log.hpp>
#include <CityGrammar/Result.hpp>
#include <CityGrammar/RuleFiles.hpp>
#include <CityGrammar/Settlement.hpp>
#include <CityGrammar/SettlementSettings.hpp>

#include <algorithm>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <format>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace CityGrammar {

namespace {

using Detail::Layout;
using Detail::Log;
using Detail::RuleFile;

// The District that the first Phase's Growth adds: the first of the Layout.
constexpr std::uint32_t kFirstDistrict = 0;

// Counts the Main Buildings of each Phase into Phase::mMainBuildingsMade: the Footprints that are
// Main Buildings on the Lots of its Districts.
void CountMainBuildings(Layout& layout) {
    for (Detail::Phase& phase : layout.mPhases) {
        phase.mMainBuildingsMade = 0;
    }
    for (const Detail::Footprint& footprint : layout.mFootprints) {
        if (footprint.mPart != Detail::BuildingPart::MainBuilding) {
            continue;
        }
        const std::uint32_t block = layout.mLots[footprint.mLot].mBlock;
        const std::uint32_t phase = layout.mDistricts[layout.mBlocks[block].mDistrict].mPhase;
        ++layout.mPhases[phase].mMainBuildingsMade;
    }
}

// The mistake of a river or a railway in `settings`: a value out of range, or else that Growth
// can't build around them yet.
Result<void> LinesNotYetMade(const SettlementSettings& settings) {
    if (Result<void> checked = Detail::CheckLineSettings(settings.mRiver, settings.mRailway);
        !checked.has_value()) {
        return checked;
    }
    if (settings.mRiver.has_value() || settings.mRailway.has_value()) {
        const bool river = settings.mRiver.has_value();
        return Unexpected(Error{
            .mCode = ErrorCode::OutOfRange,
            .mMessage = std::format("The settings have a {}, but a Settlement with a river or a "
                                    "railway can't be made yet",
                                    river ? "river" : "railway"),
            .mKeyPath = river ? "river" : "railway"});
    }
    return {};
}

// Whether `text` is the built-in Rule File of the Era `era`, byte for byte.
bool IsBuiltIn(std::string_view era, std::string_view text) noexcept {
    return std::ranges::any_of(BuiltInRuleFiles(), [&](const BuiltInRuleFile& file) {
        return file.mEra == era && file.mText == text;
    });
}

// Runs the steps that make a Settlement, and tells `progress` and the log about each one.
class SettlementMaker {
public:
    SettlementMaker(Executor* executor, LogSink* logSink, ProgressRef progress,
                    const std::atomic<bool>* stop) noexcept
        : mExecutor(executor), mLogSink(logSink), mProgress(progress), mStop(stop) {}

    Result<Settlement> Make(const SettlementSettings& settings,
                            std::span<const std::string_view> texts) {
        const Detail::Stopwatch whole(Detail::Wants(mLogSink, LogLevel::Info));
        if (Detail::IsStopped(mStop)) {
            return Unexpected(Detail::StoppedError());
        }
        Result<std::vector<RuleFile>> files = Detail::ReadRuleFiles(texts);
        if (!files.has_value()) {
            return Unexpected(std::move(files).error());
        }
        const Result<std::vector<Detail::ResolvedPhase>> phases =
            Detail::ResolvePhases(settings, files.value());
        if (!phases.has_value()) {
            return Unexpected(phases.error());
        }
        if (phases.value().size() > 1) {
            return Unexpected(Error{
                .mCode = ErrorCode::OutOfRange,
                .mMessage = std::format("The settings have {} Phases, but only one Phase can be "
                                        "made yet",
                                        phases.value().size()),
                .mKeyPath = "phases"});
        }
        if (Result<void> lines = LinesNotYetMade(settings); !lines.has_value()) {
            return Unexpected(std::move(lines).error());
        }
        const Detail::ResolvedPhase& phase = phases.value().front();
        const RuleFile& file = files.value()[phase.mRuleFile];
        Layout layout;
        Result<void> made = Steps(layout, settings, phase, file, files.value());
        if (!made.has_value()) {
            Error error = std::move(made).error();
            // Some mistakes in a Rule File only show when its rules are carried out, such as rules
            // that call each other without end. The steps know the file, but not its place.
            if (error.mCode == ErrorCode::RuleFileInvalid) {
                error.mRuleFile = static_cast<std::uint32_t>(phase.mRuleFile);
            }
            return Unexpected(std::move(error));
        }
        // The host may stop the work while it hears that the last step has ended.
        if (Detail::IsStopped(mStop)) {
            return Unexpected(Detail::StoppedError());
        }
        CountMainBuildings(layout);
        Detail::WarnOfMissingAmenities(layout, files.value(), settings, mLogSink);
        const Detail::Phase& madePhase = layout.mPhases.front();
        Log(mLogSink, LogLevel::Info, LogSource::Settlement,
            "Made a Settlement of the seed {}: {} of {} Main Buildings asked for, of the District "
            "Kind {} of the Era {}, in {:.0f} ms.",
            settings.mSeed, madePhase.mMainBuildingsMade, madePhase.mMainBuildingsAsked,
            layout.mDistricts[kFirstDistrict].mDistrictKind, madePhase.mEra, whole.ElapsedMs());
        return Detail::SettlementAccess::Make(
            std::move(layout),
            {.mSettings = settings,
             .mRuleFiles = std::move(files).value(),
             .mBuiltInRuleFile = {IsBuiltIn(phase.mEra, texts[phase.mRuleFile])}});
    }

private:
    // Growth, Streets, Blocks, Lots and Placement of the first Phase, `phase`, into `layout`.
    Result<void> Steps(Layout& layout, const SettlementSettings& settings,
                       const Detail::ResolvedPhase& phase, const RuleFile& file,
                       std::span<const RuleFile> files) {
        const std::uint64_t seed = settings.mSeed;
        // The trees of the green stand along its middle, which only Growth knows.
        std::vector<Detail::PointM> greenMiddle;
        Result<void> step = Run(Step::Growth, [&]() -> Result<void> {
            Result<Detail::GrowthChoice> grown =
                Detail::GrowFirstPhase(layout, phase, file, seed, mLogSink, mStop);
            if (!grown.has_value()) {
                return Unexpected(grown.error());
            }
            greenMiddle = std::move(grown.value().mGreenMiddle);
            return {};
        });
        if (!step.has_value()) {
            return step;
        }
        // The first Phase's streets come with its Growth (Growth/Growth.hpp), so Streets has
        // nothing left to do. The host still hears of it, so its steps are the same for every
        // Phase.
        step = Run(Step::Streets, []() -> Result<void> { return {}; });
        if (!step.has_value()) {
            return step;
        }
        step = Run(Step::Blocks, [&]() -> Result<void> {
            Detail::AddBlocks(layout, kFirstDistrict, mLogSink);
            return {};
        });
        if (!step.has_value()) {
            return step;
        }
        const Detail::PhaseFacts facts{.mRank = std::string(Detail::RankWord(phase.mRank)),
                                       .mRegion = std::string(Detail::RegionWord(phase.mRegion)),
                                       .mMainBuildings = static_cast<double>(phase.mMainBuildings),
                                       .mSettlementMainBuildings =
                                           static_cast<double>(phase.mSettlementMainBuildings)};
        step = Run(Step::Lots, [&]() -> Result<void> {
            Result<void> lots = Detail::AddLots(layout, kFirstDistrict, file, seed, facts,
                                                mExecutor, mLogSink, mStop);
            if (!lots.has_value()) {
                return lots;
            }
            // The Blocks of the Amenities at the Centre, which AddLots leaves alone.
            Detail::AddAmenityLots(layout, kFirstDistrict, file, settings, mLogSink);
            return {};
        });
        if (!step.has_value()) {
            return step;
        }
        const Detail::PlacementSettings placement{.mSeed = seed,
                                                  .mPhase = 0,
                                                  .mPhaseFacts = facts,
                                                  .mCentre = layout.mCentre,
                                                  .mParkBlocks = {}};
        return Run(Step::Placement, [&]() -> Result<void> {
            Result<void> placed =
                Detail::PlaceDistrict(layout, kFirstDistrict, files, placement, mExecutor, mStop);
            if (!placed.has_value()) {
                return placed;
            }
            Detail::PlantTrees(layout, kFirstDistrict, seed, greenMiddle);
            return {};
        });
    }

    // Runs `work`, one step, between its progress of 0 and of 1, and logs its time. Returns
    // ErrorCode::Stopped when the host has stopped the work, before the step or during it, and
    // else the step's mistake, if any.
    template <class Work>
    Result<void> Run(Step step, const Work& work) {
        if (Detail::IsStopped(mStop)) {
            return Unexpected(Detail::StoppedError());
        }
        mProgress({.mStep = step, .mShare = 0.0});
        if (Detail::IsStopped(mStop)) {
            return Unexpected(Detail::StoppedError());
        }
        const Detail::Stopwatch stopwatch(Detail::Wants(mLogSink, LogLevel::Debug));
        Result<void> done = work();
        // A step that was stopped may still have finished, or have found a mistake on the way:
        // either way the host asked for nothing more.
        if (Detail::IsStopped(mStop)) {
            return Unexpected(Detail::StoppedError());
        }
        if (!done.has_value()) {
            return done;
        }
        Log(mLogSink, LogLevel::Debug, LogSource::Settlement, "{} took {:.1f} ms.", ToString(step),
            stopwatch.ElapsedMs());
        mProgress({.mStep = step, .mShare = 1.0});
        return {};
    }

    Executor* mExecutor;
    LogSink* mLogSink;
    ProgressRef mProgress;
    const std::atomic<bool>* mStop;
};

} // namespace

Result<Settlement> MakeSettlement(const SettlementSettings& settings,
                                  std::span<const std::string_view> ruleFiles, Executor* executor,
                                  LogSink* logSink, ProgressRef progress,
                                  const std::atomic<bool>* stop) noexcept {
    return SettlementMaker(executor, logSink, progress, stop).Make(settings, ruleFiles);
}

} // namespace CityGrammar
