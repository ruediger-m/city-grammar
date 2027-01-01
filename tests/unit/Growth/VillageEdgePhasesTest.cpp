#include "Layout/Layout.hpp"
#include "Layout/LayoutCheck.hpp"
#include "Layout/LayoutHash.hpp"
#include "Placement/Amenities.hpp"
#include "Rules/RuleFile.hpp"
#include "Settlement/SettlementAccess.hpp"
#include "fakes/FakeExecutors.hpp"
#include "fakes/RecordingLogSink.hpp"
#include "unit/Placement/PlacementChecks.hpp"

#include <CityGrammar/Executor.hpp>
#include <CityGrammar/Result.hpp>
#include <CityGrammar/RuleFiles.hpp>
#include <CityGrammar/Settlement.hpp>
#include <CityGrammar/SettlementSettings.hpp>

#include <gtest/gtest.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <format>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

// Later Phases of the village edge, made by MakeSettlement (#351): a village of 150 with two
// Phases of village_edge of 120 and 100, example 2 of #93, and a grown town of 130 with one of
// 250, each for 40 seeds, in parts that ctest runs side by side. CheckLayout and
// CheckOlderPhasesKept find nothing after any Phase, and every Amenity that a Phase is due has its
// place, or the log says why not (#352).

using CityGrammar::PhaseSettings;
using CityGrammar::Result;
using CityGrammar::Settlement;
using CityGrammar::SettlementSettings;
using CityGrammar::Detail::AmenityKind;
using CityGrammar::Detail::Layout;
using CityGrammar::Detail::RuleFile;
using CityGrammar::Testing::RecordingLogSink;

namespace {

// How many seeds each test makes.
constexpr std::uint64_t kSeedsOfEachPart = 10;

std::vector<std::string_view> BuiltInTexts() {
    std::vector<std::string_view> texts;
    for (const CityGrammar::BuiltInRuleFile& file : CityGrammar::BuiltInRuleFiles()) {
        texts.push_back(file.mText);
    }
    return texts;
}

// A Settlement of the ticket: its first Phase, then the Phases of the village edge.
struct Example {
    std::string_view mName;
    std::string_view mFirstKind;
    std::int64_t mFirstMainBuildings = 0;
    std::vector<std::int64_t> mLater = {};
};

const std::array<Example, 2>& Examples() {
    static const std::array<Example, 2> kExamples = {{
        {.mName = "village",
         .mFirstKind = "village",
         .mFirstMainBuildings = 150,
         .mLater = {120, 100}},
        {.mName = "grown_town",
         .mFirstKind = "grown_town",
         .mFirstMainBuildings = 130,
         .mLater = {250}},
    }};
    return kExamples;
}

// The settings of `example` with its first `phases` Phases, for `seed`.
SettlementSettings SettingsOf(const Example& example, std::uint64_t seed, std::size_t phases) {
    SettlementSettings settings{.mSeed = seed};
    settings.mPhases.push_back(PhaseSettings{.mEra = "Pre-industrial",
                                             .mMainBuildings = example.mFirstMainBuildings,
                                             .mDistrictKind = std::string(example.mFirstKind)});
    for (std::size_t p = 0; p + 1 < phases && p < example.mLater.size(); ++p) {
        settings.mPhases.push_back(PhaseSettings{.mEra = "Contemporary",
                                                 .mMainBuildings = example.mLater[p],
                                                 .mDistrictKind = "village_edge"});
    }
    return settings;
}

std::vector<RuleFile> FilesOf(const std::vector<std::string_view>& texts) {
    std::vector<RuleFile> files;
    for (const std::string_view text : texts) {
        Result<RuleFile> file = CityGrammar::Detail::ReadRuleFile(text);
        EXPECT_TRUE(file.has_value());
        if (file.has_value()) {
            files.push_back(std::move(file).value());
        }
    }
    return files;
}

// How many Amenities the last Phases of some Settlements are due, by the name of their line, and
// how many of them were left out.
struct AmenityCounts {
    std::map<std::string, std::size_t> mDue = {};
    std::map<std::string, std::size_t> mLeftOut = {};
};

// Adds to `counts` the Amenities of the last Phase of `layout`, one of the village edge made with
// the log `sink`, and a failure for each that is due but has no place without a word in the log,
// for a kindergarten without its building, and for a building on a rain basin or a playground.
void CheckVillageEdgeAmenities(const Layout& layout, const std::vector<RuleFile>& files,
                               const SettlementSettings& settings, const RecordingLogSink& sink,
                               AmenityCounts& counts) {
    const std::vector<RecordingLogSink::Record> records = sink.Records();
    for (const RecordingLogSink::Record& record : records) {
        EXPECT_NE(record.mLevel, CityGrammar::LogLevel::Error) << record.mMessage;
    }
    for (const std::string& mistake : CityGrammar::Detail::CheckAmenities(
             layout, files, settings, CityGrammar::Testing::AsLogRecords(records))) {
        ADD_FAILURE() << mistake;
    }
    const std::size_t last = layout.mPhases.size() - 1;
    for (const auto& due : CityGrammar::Detail::DueAmenities(layout, files, settings)) {
        if (due.mPhase == last) {
            counts.mDue[due.mDefinition->mName] += static_cast<std::size_t>(due.mCount);
        }
    }
    for (const auto& missing : CityGrammar::Detail::MissingAmenities(layout, files, settings)) {
        if (missing.mPhase == last) {
            ++counts.mLeftOut[missing.mName];
        }
    }
    std::vector<std::size_t> buildings(layout.mLots.size(), 0);
    for (const CityGrammar::Detail::Footprint& footprint : layout.mFootprints) {
        ++buildings[footprint.mLot];
        if (layout.mLots[footprint.mLot].mAmenity == AmenityKind::Kindergarten) {
            PlacementChecks::ExpectKindergarten(footprint);
        }
    }
    for (std::size_t lot = 0; lot < layout.mLots.size(); ++lot) {
        const std::optional<AmenityKind>& amenity = layout.mLots[lot].mAmenity;
        if (amenity == AmenityKind::Kindergarten) {
            EXPECT_EQ(buildings[lot], 1U) << "the kindergarten on Lot " << lot;
        } else if (amenity == AmenityKind::RainBasin || amenity == AmenityKind::Playground) {
            EXPECT_EQ(buildings[lot], 0U) << "the rain basin or playground on Lot " << lot;
        }
    }
}

// Makes `example` with its first Phase, then with each Phase more, for the seeds of part `part`,
// kSeedsOfEachPart of them, and adds a failure for each mistake that CheckLayout finds, and that
// CheckOlderPhasesKept finds against the Settlement without the last Phase, and checks the
// Amenities of each Phase of the village edge (CheckVillageEdgeAmenities).
void CheckPart(const Example& example, std::uint64_t part) {
    const std::vector<std::string_view> texts = BuiltInTexts();
    const std::vector<RuleFile> files = FilesOf(texts);
    CityGrammar::ThreadPool pool;
    AmenityCounts counts;
    const std::uint64_t firstSeed = 1 + (part * kSeedsOfEachPart);
    std::size_t checked = 0;
    for (std::uint64_t seed = firstSeed; seed < firstSeed + kSeedsOfEachPart; ++seed) {
        std::optional<Layout> before;
        for (std::size_t phases = 1; phases <= example.mLater.size() + 1; ++phases) {
            SCOPED_TRACE(std::format("{}, seed {}, {} Phases", example.mName, seed, phases));
            const SettlementSettings settings = SettingsOf(example, seed, phases);
            RecordingLogSink sink;
            const Result<Settlement> settlement =
                CityGrammar::MakeSettlement(settings, texts, &pool, &sink);
            if (!settlement.has_value()) {
                ADD_FAILURE() << settlement.error().mMessage;
                break;
            }
            const Layout& layout = CityGrammar::Detail::LayoutOf(settlement.value());
            for (const CityGrammar::Detail::LayoutMistake& mistake :
                 CityGrammar::Detail::CheckLayout(layout)) {
                ADD_FAILURE() << CityGrammar::Detail::Describe(mistake);
            }
            if (before.has_value()) {
                for (const CityGrammar::Detail::LayoutMistake& mistake :
                     CityGrammar::Detail::CheckOlderPhasesKept(*before, layout)) {
                    ADD_FAILURE() << CityGrammar::Detail::Describe(mistake);
                }
            }
            ASSERT_EQ(layout.mPhases.size(), phases);
            if (phases > 1) {
                CheckVillageEdgeAmenities(layout, files, settings, sink, counts);
            }
            checked += phases > 1 ? 1U : 0U;
            before = layout;
        }
    }
    EXPECT_EQ(checked, kSeedsOfEachPart * example.mLater.size());
    for (const std::string_view name : {"rain_basin", "playground", "kindergarten"}) {
        const std::string line(name);
        std::printf("%s, seeds from %llu: %s due %zu, left out %zu\n",
                    std::string(example.mName).c_str(), static_cast<unsigned long long>(firstSeed),
                    line.c_str(), counts.mDue[line], counts.mLeftOut[line]);
        // Each is due, and most find a place, so the checks above ran on them.
        EXPECT_GT(counts.mDue[line], 0U) << line;
        EXPECT_LE(counts.mLeftOut[line] * 4, counts.mDue[line]) << line;
    }
}

} // namespace

TEST(VillageEdgePhases, AVillageWithTwoPhasesOfTheVillageEdgeKeepsTheChecksForSeeds1To10) {
    CheckPart(Examples()[0], 0);
}

TEST(VillageEdgePhases, AVillageWithTwoPhasesOfTheVillageEdgeKeepsTheChecksForSeeds11To20) {
    CheckPart(Examples()[0], 1);
}

TEST(VillageEdgePhases, AVillageWithTwoPhasesOfTheVillageEdgeKeepsTheChecksForSeeds21To30) {
    CheckPart(Examples()[0], 2);
}

TEST(VillageEdgePhases, AVillageWithTwoPhasesOfTheVillageEdgeKeepsTheChecksForSeeds31To40) {
    CheckPart(Examples()[0], 3);
}

TEST(VillageEdgePhases, AGrownTownWithAPhaseOfTheVillageEdgeKeepsTheChecksForSeeds1To10) {
    CheckPart(Examples()[1], 0);
}

TEST(VillageEdgePhases, AGrownTownWithAPhaseOfTheVillageEdgeKeepsTheChecksForSeeds11To20) {
    CheckPart(Examples()[1], 1);
}

TEST(VillageEdgePhases, AGrownTownWithAPhaseOfTheVillageEdgeKeepsTheChecksForSeeds21To30) {
    CheckPart(Examples()[1], 2);
}

TEST(VillageEdgePhases, AGrownTownWithAPhaseOfTheVillageEdgeKeepsTheChecksForSeeds31To40) {
    CheckPart(Examples()[1], 3);
}

// Both Settlements of seed 1 come out the same with one thread, with several and with the tasks
// in any order, and, by the pinned hashes, in Debug and Release, on Linux and Windows.
TEST(VillageEdgePhases, AreTheSameWithOneThreadOrSeveralAndOnEverySystem) {
    const std::vector<std::string_view> texts = BuiltInTexts();
    CityGrammar::ThreadPool one(1);
    CityGrammar::ThreadPool several(8);
    CityGrammar::Testing::ShuffledExecutor shuffled;
    // Pinned: Debug and Release, on Linux and Windows, give these.
    const std::array<std::uint64_t, 2> pinned = {0xCCF228FD1B10A614ULL, 0x050811CB54F8078DULL};
    for (std::size_t e = 0; e < Examples().size(); ++e) {
        const Example& example = Examples()[e];
        SCOPED_TRACE(example.mName);
        const SettlementSettings settings = SettingsOf(example, 1, example.mLater.size() + 1);
        std::vector<Layout> layouts;
        for (CityGrammar::Executor* executor :
             std::array<CityGrammar::Executor*, 3>{&one, &several, &shuffled}) {
            const Result<Settlement> settlement =
                CityGrammar::MakeSettlement(settings, texts, executor, nullptr);
            ASSERT_TRUE(settlement.has_value()) << settlement.error().mMessage;
            layouts.push_back(CityGrammar::Detail::LayoutOf(settlement.value()));
        }
        EXPECT_TRUE(layouts[0] == layouts[1]);
        EXPECT_TRUE(layouts[0] == layouts[2]);
        const std::uint64_t hash = CityGrammar::Detail::HashLayout(layouts[0]);
        std::printf("%s: 0x%016llX\n", std::string(example.mName).c_str(),
                    static_cast<unsigned long long>(hash));
        EXPECT_EQ(hash, pinned[e]);
    }
}

// A Settlement that starts with the village edge is still refused, as before #351.
TEST(VillageEdgePhases, ASettlementThatStartsWithTheVillageEdgeIsStillRefused) {
    const std::vector<std::string_view> texts = BuiltInTexts();
    CityGrammar::ThreadPool pool;
    SettlementSettings settings{.mSeed = 1};
    settings.mPhases.push_back(PhaseSettings{
        .mEra = "Contemporary", .mMainBuildings = 120, .mDistrictKind = "village_edge"});
    const Result<Settlement> settlement =
        CityGrammar::MakeSettlement(settings, texts, &pool, nullptr);
    ASSERT_FALSE(settlement.has_value());
    EXPECT_EQ(settlement.error().mMessage,
              "The streets of the District Kind village_edge lack centre");
}
