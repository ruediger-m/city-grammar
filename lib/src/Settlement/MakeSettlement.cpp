#include "Basics/Logging.hpp"
#include "Basics/Stop.hpp"
#include "Blocks/BlockCorners.hpp"
#include "Blocks/Blocks.hpp"
#include "Growth/Directions.hpp"
#include "Growth/Growth.hpp"
#include "Growth/LaterPhase.hpp"
#include "Growth/Phases.hpp"
#include "Growth/RiverAndRailway.hpp"
#include "Layout/BlockSides.hpp"
#include "Layout/Layout.hpp"
#include "Layout/LotsFacts.hpp"
#include "Layout/PhaseEnds.hpp"
#include "Lots/Lots.hpp"
#include "Placement/Amenities.hpp"
#include "Placement/AmenityLand.hpp"
#include "Placement/AxisTrees.hpp"
#include "Placement/DistrictPlacement.hpp"
#include "Placement/LotAmenities.hpp"
#include "Placement/PhaseAmenities.hpp"
#include "Placement/PhaseEstimate.hpp"
#include "Placement/Placement.hpp"
#include "Placement/PlantTrees.hpp"
#include "Rules/CompleteRuleFile.hpp"
#include "Rules/Facts.hpp"
#include "Rules/RuleFile.hpp"
#include "Settlement/KeptPhases.hpp"
#include "Settlement/PhaseKeys.hpp"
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
#include <optional>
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

// Whether the Blocks of `district`, of a District Kind of `file`, stay whole as one Lot each, as
// in `apartments` and `inner_city` of the Contemporary Era (#394): their rules lay a ring of
// buildings round each side, which a cut-off corner breaks into short sides without room for one.
bool StaysWhole(const RuleFile& file, const Detail::District& district) {
    const Detail::DistrictKind* kind = Detail::DistrictKindNamed(file, district.mDistrictKind);
    return kind != nullptr && Detail::CutsWholeBlocks(*kind);
}

// Whether `text` is the built-in Rule File of the Era `era`, byte for byte.
bool IsBuiltIn(std::string_view era, std::string_view text) noexcept {
    return std::ranges::any_of(BuiltInRuleFiles(), [&](const BuiltInRuleFile& file) {
        return file.mEra == era && file.mText == text;
    });
}

// The facts of `phase` that Lots and Placement read: its Rank, its Region and the Main Buildings it
// and the whole Settlement ask for.
Detail::PhaseFacts FactsOf(const Detail::ResolvedPhase& phase) {
    return {.mRank = std::string(Detail::RankWord(phase.mRank)),
            .mRegion = std::string(Detail::RegionWord(phase.mRegion)),
            .mMainBuildings = static_cast<double>(phase.mMainBuildings),
            .mSettlementMainBuildings = static_cast<double>(phase.mSettlementMainBuildings)};
}

// The District Kinds of the Districts of Phase `phase`, each once, in the order of the Districts,
// such as "tenements, villas".
std::string DistrictKindsOf(const Layout& layout, std::uint32_t phase) {
    std::vector<std::string_view> kinds;
    for (const Detail::District& district : layout.mDistricts) {
        if (district.mPhase == phase &&
            std::ranges::find(kinds, district.mDistrictKind) == kinds.end()) {
            kinds.emplace_back(district.mDistrictKind);
        }
    }
    std::string text;
    for (const std::string_view kind : kinds) {
        text += text.empty() ? "" : ", ";
        text += kind;
    }
    return text;
}

// Checks that each of `files` that a Phase of `settings` uses is complete (CheckComplete), that of
// the earliest Phase first. A Phase's file is the first that builds its Era, as ResolvePhases
// finds it; one whose Era no file builds is left to ResolvePhases. A file that no Phase uses isn't
// checked, so an unfinished Era doesn't stand in the way of the others.
Result<void> CheckUsedRuleFiles(const SettlementSettings& settings,
                                std::span<const RuleFile> files) noexcept {
    std::vector<bool> checked(files.size(), false);
    for (const PhaseSettings& phase : settings.mPhases) {
        const auto file = std::ranges::find(files, phase.mEra, &RuleFile::mEra);
        if (file == files.end()) {
            continue;
        }
        const auto index = static_cast<std::size_t>(file - files.begin());
        if (checked[index]) {
            continue;
        }
        checked[index] = true;
        if (Result<void> complete = Detail::CheckComplete(*file); !complete.has_value()) {
            Error error = std::move(complete).error();
            error.mRuleFile = static_cast<std::uint32_t>(index);
            return Unexpected(std::move(error));
        }
    }
    return {};
}

// Runs the steps that make a Settlement, and tells `progress` and the log about each one.
class SettlementMaker {
public:
    SettlementMaker(Executor* executor, LogSink* logSink, ProgressRef progress,
                    const std::atomic<bool>* stop) noexcept
        : mExecutor(executor), mLogSink(logSink), mProgress(progress), mStop(stop) {}

    Result<Settlement> Make(const SettlementSettings& settings,
                            std::span<const std::string_view> texts, const Settlement* last) {
        const Detail::Stopwatch whole(Detail::Wants(mLogSink, LogLevel::Info));
        if (Detail::IsStopped(mStop)) {
            return Unexpected(Detail::StoppedError());
        }
        Result<std::vector<RuleFile>> files = Detail::ReadRuleFiles(texts);
        if (!files.has_value()) {
            return Unexpected(std::move(files).error());
        }
        if (Result<void> complete = CheckUsedRuleFiles(settings, files.value());
            !complete.has_value()) {
            return Unexpected(std::move(complete).error());
        }
        const Result<std::vector<Detail::ResolvedPhase>> phases =
            Detail::ResolvePhases(settings, files.value());
        if (!phases.has_value()) {
            return Unexpected(phases.error());
        }
        if (Result<void> lines = Detail::CheckLinesToMake(settings, phases.value());
            !lines.has_value()) {
            return Unexpected(std::move(lines).error());
        }
        // The Phases of `last` that nothing changed come as they are, and of the next ones the
        // first halves whose Growth, Streets and Blocks nothing changed for
        // (Settlement/KeptPhases.hpp).
        // What comparing costs, the keys of the Rule Files and of the Layout, goes into the log.
        const Detail::Stopwatch keying(Detail::Wants(mLogSink, LogLevel::Info));
        std::vector<Detail::PhaseKeys> keys = Detail::KeysOfPhases(files.value(), phases.value());
        double comparingMs = keying.ElapsedMs();
        Detail::TakenOver taken = Detail::TakeOverPhases(last, settings, phases.value(), keys);
        Layout layout = std::move(taken.mLayout);
        for (std::size_t p = 0; p < taken.mKept; ++p) {
            keys[p].mOlderReads = taken.mOlderReads[p];
        }
        // Where the trees of the green of a village stand, which only its Growth knows.
        std::vector<Detail::PointM> greenMiddle;
        if (taken.mKept > 0) {
            greenMiddle = Detail::SettlementAccess::OriginOf(*last).mGreenMiddle;
        }
        // Without a Phase to make, no step would see that the host stopped the work while the Rule
        // Files were read.
        if (Detail::IsStopped(mStop)) {
            return Unexpected(Detail::StoppedError());
        }
        bool halvesGoOn = last != nullptr;
        std::size_t halvesKept = 0;
        for (std::size_t p = taken.mKept; p < phases.value().size(); ++p) {
            const Detail::ResolvedPhase& phase = phases.value()[p];
            const Detail::Stopwatch ofPhase(Detail::Wants(mLogSink, LogLevel::Info));
            const auto index = static_cast<std::uint32_t>(p);
            // A first Phase that grows as a later one takes the steps of a later one.
            const bool firstSteps = p == 0 && !phase.mGrowsAsLater;
            const Detail::Stopwatch reading(Detail::Wants(mLogSink, LogLevel::Info));
            keys[p].mOlderReads = Detail::FirstHalfReads(layout);
            halvesGoOn = halvesGoOn && Detail::KeepsFirstHalf(last, settings, p, phase, keys[p]);
            comparingMs += reading.ElapsedMs();
            halvesGoOn =
                halvesGoOn && Detail::TakeOverFirstHalf(layout, *last, p, taken.mKept,
                                                        taken.mPhaseEnds, taken.mFirstHalfEnds);
            Result<void> made;
            if (halvesGoOn) {
                ++halvesKept;
                if (firstSteps) {
                    greenMiddle = Detail::SettlementAccess::OriginOf(*last).mGreenMiddle;
                }
            } else {
                made = firstSteps
                           ? FirstHalfOfFirst(layout, settings, phase, files.value(), greenMiddle)
                           : FirstHalfOfLater(layout, settings, index, phase, files.value());
            }
            if (made.has_value()) {
                taken.mFirstHalfEnds.push_back(Detail::EndOf(layout));
                const std::size_t oldDistricts = p == 0 ? 0 : taken.mPhaseEnds[p - 1].mDistricts;
                made = firstSteps
                           ? SecondHalfOfFirst(layout, settings, phase, files.value(), greenMiddle)
                           : SecondHalfOfLater(layout, settings, index, phase, files.value(),
                                               oldDistricts);
            }
            if (!made.has_value()) {
                Error error = std::move(made).error();
                // Some mistakes in a Rule File only show when its rules are carried out, such as
                // rules that call each other without end. The steps know the file, but not its
                // place.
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
            const Detail::Phase& madePhase = layout.mPhases[p];
            Log(mLogSink, LogLevel::Info, LogSource::Settlement,
                "Made Phase {} of the Era {}: {} of {} Main Buildings asked for, of the District "
                "Kinds {}, in {:.0f} ms.",
                p + 1, madePhase.mEra, madePhase.mMainBuildingsMade, madePhase.mMainBuildingsAsked,
                DistrictKindsOf(layout, index), ofPhase.ElapsedMs());
            taken.mPhaseEnds.push_back(Detail::EndOf(layout));
        }
        if (last != nullptr) {
            Log(mLogSink, LogLevel::Info, LogSource::Settlement,
                "Kept {} of the {} Phases of the last Settlement whole, and the streets and Blocks "
                "of {} more; comparing took {:.1f} ms.",
                taken.mKept, Detail::SettlementAccess::LayoutOf(*last).mPhases.size(), halvesKept,
                comparingMs);
        }
        // The host may stop the work while it hears how many Phases were kept, and when it kept
        // every one, no step saw that.
        if (Detail::IsStopped(mStop)) {
            return Unexpected(Detail::StoppedError());
        }
        std::vector<bool> builtIn;
        for (const Detail::ResolvedPhase& phase : phases.value()) {
            builtIn.push_back(IsBuiltIn(phase.mEra, texts[phase.mRuleFile]));
        }
        Detail::WarnOfMissingAmenities(layout, files.value(), settings, mLogSink);
        std::int64_t made = 0;
        std::int64_t asked = 0;
        for (const Detail::Phase& phase : layout.mPhases) {
            made += phase.mMainBuildingsMade;
            asked += phase.mMainBuildingsAsked;
        }
        Log(mLogSink, LogLevel::Info, LogSource::Settlement,
            "Made a Settlement of the seed {}: {} of {} Main Buildings asked for, in {} Phase{}, "
            "in {:.0f} ms.",
            settings.mSeed, made, asked, layout.mPhases.size(),
            layout.mPhases.size() == 1 ? "" : "s", whole.ElapsedMs());
        return Detail::SettlementAccess::Make(std::move(layout),
                                              {.mSettings = settings,
                                               .mRuleFiles = std::move(files).value(),
                                               .mBuiltInRuleFile = std::move(builtIn),
                                               .mResolvedPhases = phases.value(),
                                               .mKeys = std::move(keys),
                                               .mPhaseEnds = std::move(taken.mPhaseEnds),
                                               .mFirstHalfEnds = std::move(taken.mFirstHalfEnds),
                                               .mGreenMiddle = std::move(greenMiddle)});
    }

private:
    // Growth, Streets and Blocks of the first Phase, `phase`, into `layout`, with the middle of its
    // green into `greenMiddle`.
    Result<void> FirstHalfOfFirst(Layout& layout, const SettlementSettings& settings,
                                  const Detail::ResolvedPhase& phase,
                                  std::span<const RuleFile> files,
                                  std::vector<Detail::PointM>& greenMiddle) {
        const RuleFile& file = files[phase.mRuleFile];
        const std::uint64_t seed = settings.mSeed;
        // The trees of the green stand along its middle, which only Growth knows.
        Result<void> step = Run(Step::Growth, [&]() -> Result<void> {
            Result<Detail::GrowthChoice> grown =
                Detail::GrowFirstPhase(layout, phase, file, seed, mLogSink, mStop,
                                       {.mRiver = settings.mRiver, .mBorough = settings.mBorough});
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
        return Run(Step::Blocks, [&]() -> Result<void> {
            Detail::AddBlocks(layout, kFirstDistrict, mLogSink);
            return {};
        });
    }

    // Lots and Placement of the first Phase, `phase`, into `layout`, which holds its first half,
    // whose green has its middle at `greenMiddle`.
    Result<void> SecondHalfOfFirst(Layout& layout, const SettlementSettings& settings,
                                   const Detail::ResolvedPhase& phase,
                                   std::span<const RuleFile> files,
                                   std::span<const Detail::PointM> greenMiddle) {
        const RuleFile& file = files[phase.mRuleFile];
        const std::uint64_t seed = settings.mSeed;
        const Detail::PhaseFacts facts = FactsOf(phase);
        Result<void> step = Run(Step::Lots, [&]() -> Result<void> {
            Result<void> lots = Detail::AddLots(layout, kFirstDistrict, file, seed, facts,
                                                mExecutor, mLogSink, mStop);
            if (!lots.has_value()) {
                return lots;
            }
            // The Blocks of the Amenities at the Centre, which AddLots leaves alone.
            Detail::AddAmenityLots(layout, kFirstDistrict, file, settings, mLogSink);
            Detail::AddLotAmenities(layout, 0, files, settings, mLogSink);
            return {};
        });
        if (!step.has_value()) {
            return step;
        }
        const Detail::PlacementSettings placement{.mSeed = seed,
                                                  .mPhase = 0,
                                                  .mPhaseFacts = facts,
                                                  .mCentre = layout.mCentre,
                                                  .mBlockSides = {}};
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

    // Growth, Streets and Blocks of `phase`, Phase `index` after the first, into `layout`, which
    // holds the Phases before it; or of the first Phase, `index` 0, when it grows as a later one.
    Result<void> FirstHalfOfLater(Layout& layout, const SettlementSettings& settings,
                                  std::uint32_t index, const Detail::ResolvedPhase& phase,
                                  std::span<const RuleFile> files) {
        const RuleFile& file = files[phase.mRuleFile];
        const std::uint64_t seed = settings.mSeed;
        const std::size_t oldDistricts = layout.mDistricts.size();
        Result<void> step = Run(Step::Growth, [&]() -> Result<void> {
            // The Centre of a first Phase comes with its Growth.
            const auto grow = index == 0 ? &Detail::GrowFirstPhaseAsLater : &Detail::GrowLaterPhase;
            Result<Detail::LaterPhaseChoice> grown =
                grow(layout, phase, files, settings, &Detail::EstimatePhaseMainBuildings, mExecutor,
                     mLogSink, mStop);
            if (!grown.has_value()) {
                return Unexpected(grown.error());
            }
            return {};
        });
        if (!step.has_value()) {
            return step;
        }
        // GrowLaterPhase lays out the streets of the Phase too.
        step = Run(Step::Streets, []() -> Result<void> { return {}; });
        if (!step.has_value()) {
            return step;
        }
        const std::vector<std::uint32_t> districts = DistrictsFrom(layout, oldDistricts);
        return Run(Step::Blocks, [&]() -> Result<void> {
            for (const std::uint32_t district : districts) {
                Detail::AddBlocks(layout, district, mLogSink);
            }
            // The Amenities take their Blocks before any corner is cut, as the estimate of Growth
            // counts them (Placement/PhaseEstimate.hpp).
            Detail::AddPhaseAmenities(layout, index, files, settings, mLogSink);
            for (const std::uint32_t district : districts) {
                if (!StaysWhole(file, layout.mDistricts[district])) {
                    Detail::CutBlockCorners(layout, district, seed, mLogSink);
                }
            }
            return {};
        });
    }

    // Lots and Placement of `phase`, Phase `index` after the first, or the first when it grows as
    // a later one, into `layout`, which holds the Phases before it and its first half, whose
    // Districts start at `oldDistricts`.
    Result<void> SecondHalfOfLater(Layout& layout, const SettlementSettings& settings,
                                   std::uint32_t index, const Detail::ResolvedPhase& phase,
                                   std::span<const RuleFile> files, std::size_t oldDistricts) {
        const RuleFile& file = files[phase.mRuleFile];
        const std::uint64_t seed = settings.mSeed;
        const std::vector<std::uint32_t> districts = DistrictsFrom(layout, oldDistricts);
        const Detail::PhaseFacts facts = FactsOf(phase);
        Result<void> step = Run(Step::Lots, [&]() -> Result<void> {
            for (const std::uint32_t district : districts) {
                Result<void> lots = Detail::AddLots(layout, district, file, seed, facts, mExecutor,
                                                    mLogSink, mStop);
                if (!lots.has_value()) {
                    return lots;
                }
            }
            // The Amenities that take Lots, once they are cut.
            Detail::AddLotAmenities(layout, index, files, settings, mLogSink);
            return {};
        });
        if (!step.has_value()) {
            return step;
        }
        // What the sides of the Blocks face, for `block.park` and `street.park`, now that the
        // Blocks of the Phase are finished. When Clipper2 fails, which on the grid is our bug, no
        // Block is at a park, and the log says so.
        std::optional<std::vector<Detail::SidesOfBlock>> sides = Detail::FindBlockSides(layout);
        if (!sides.has_value()) {
            Log(mLogSink, LogLevel::Error, LogSource::Settlement,
                "What the sides of the Blocks face could not be worked out, so no Block of Phase "
                "{} is at a park.",
                index);
        }
        const Detail::PlacementSettings placement{
            .mSeed = seed,
            .mPhase = index,
            .mPhaseFacts = facts,
            .mCentre = layout.mCentre,
            .mBlockSides = std::move(sides).value_or(std::vector<Detail::SidesOfBlock>{})};
        return Run(Step::Placement, [&]() -> Result<void> {
            for (const std::uint32_t district : districts) {
                Result<void> placed =
                    Detail::PlaceDistrict(layout, district, files, placement, mExecutor, mStop);
                if (!placed.has_value()) {
                    return placed;
                }
            }
            // A later Phase has no green of a village, so no middle for its trees.
            for (const std::uint32_t district : districts) {
                Detail::PlantTrees(layout, district, seed, {});
                Detail::FurnishAmenityLand(layout, district, seed);
                Detail::PlantAxisTrees(layout, district, seed, mLogSink);
            }
            return {};
        });
    }

    // The Districts of `layout` from `oldDistricts` on, those that the Growth of a Phase added, in
    // their order.
    static std::vector<std::uint32_t> DistrictsFrom(const Layout& layout,
                                                    std::size_t oldDistricts) {
        std::vector<std::uint32_t> districts;
        for (std::size_t d = oldDistricts; d < layout.mDistricts.size(); ++d) {
            districts.push_back(static_cast<std::uint32_t>(d));
        }
        return districts;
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
                                  const std::atomic<bool>* stop, const Settlement* last) noexcept {
    return SettlementMaker(executor, logSink, progress, stop).Make(settings, ruleFiles, last);
}

} // namespace CityGrammar
