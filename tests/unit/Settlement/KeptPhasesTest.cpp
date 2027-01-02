#include "Settlement/KeptPhases.hpp"

#include "Basics/Hash.hpp"
#include "Growth/Phases.hpp"
#include "Layout/Layout.hpp"
#include "Layout/LayoutHash.hpp"
#include "Layout/PhaseEnds.hpp"
#include "Settlement/SettlementAccess.hpp"
#include "fakes/RecordingLogSink.hpp"

#include <CityGrammar/Executor.hpp>
#include <CityGrammar/Log.hpp>
#include <CityGrammar/Progress.hpp>
#include <CityGrammar/Result.hpp>
#include <CityGrammar/RuleFiles.hpp>
#include <CityGrammar/Settlement.hpp>
#include <CityGrammar/SettlementSettings.hpp>
#include <CityGrammar/WhatIsHere.hpp>

#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <charconv>
#include <cstddef>
#include <cstdint>
#include <format>
#include <optional>
#include <ranges>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

// An edit keeps the Phases before it (#373): MakeSettlement with the last Settlement takes over
// every Phase, from the first, that nothing it was made from has changed for, makes only the rest,
// and comes to the same Settlement as without it.

using CityGrammar::ErrorCode;
using CityGrammar::LogLevel;
using CityGrammar::LogSource;
using CityGrammar::MakeSettlement;
using CityGrammar::PhaseSettings;
using CityGrammar::Progress;
using CityGrammar::Rank;
using CityGrammar::Region;
using CityGrammar::Result;
using CityGrammar::Settlement;
using CityGrammar::SettlementSettings;
using CityGrammar::Step;
using CityGrammar::ThreadPool;
using CityGrammar::Detail::Hash;
using CityGrammar::Detail::Layout;
using CityGrammar::Detail::LayoutDifferences;
using CityGrammar::Detail::LayoutOf;
using CityGrammar::Detail::SettlementAccess;
using CityGrammar::Detail::SettlementOrigin;
using CityGrammar::Detail::StreamId;
using CityGrammar::Testing::RecordingLogSink;

namespace {

// The texts of the Rule Files, which a test may edit.
using Texts = std::vector<std::string>;

// The texts of the Rule Files that ship, in their order.
Texts ShippedTexts() {
    Texts texts;
    for (const CityGrammar::BuiltInRuleFile& file : CityGrammar::BuiltInRuleFiles()) {
        texts.emplace_back(file.mText);
    }
    return texts;
}

// The place of the Rule File of `era` among `texts`, as ShippedTexts gives them.
std::size_t PlaceOf(std::string_view era) {
    const auto files = CityGrammar::BuiltInRuleFiles();
    for (std::size_t i = 0; i < files.size(); ++i) {
        if (files[i].mEra == era) {
            return i;
        }
    }
    ADD_FAILURE() << "No Rule File ships for " << era;
    return 0;
}

std::vector<std::string_view> ViewsOf(const Texts& texts) {
    return {texts.begin(), texts.end()};
}

// `texts` with the Rule File of `era` edited: a comment added at its end.
Texts EditedAtEnd(Texts texts, std::string_view era) {
    texts[PlaceOf(era)] += "\n# An edit.\n";
    return texts;
}

// `texts` with `lines` lines of comments added at the top of the Rule File of `era`.
Texts EditedAtTop(Texts texts, std::string_view era, int lines) {
    std::string top;
    for (int i = 0; i < lines; ++i) {
        top += "# A line added at the top.\n";
    }
    texts[PlaceOf(era)].insert(0, top);
    return texts;
}

// A Settlement of the ticket: a first Phase and two later ones of one Era.
struct Town {
    std::string_view mName;
    PhaseSettings mFirst;
    PhaseSettings mSecond;
    PhaseSettings mThird;
    // The Era that no Phase builds by.
    std::string_view mUnusedEra;
};

// A village of 150 with two Phases of village_edge, and a grown_town of 130 with two Phases of the
// Gründerzeit.
const std::vector<Town>& Towns() {
    static const std::vector<Town> towns = {
        {.mName = "village",
         .mFirst = {.mEra = "Pre-industrial", .mMainBuildings = 150, .mDistrictKind = "village"},
         .mSecond = {.mEra = "Contemporary",
                     .mMainBuildings = 120,
                     .mDistrictKind = "village_edge"},
         .mThird = {.mEra = "Contemporary", .mMainBuildings = 100, .mDistrictKind = "village_edge"},
         .mUnusedEra = "Gründerzeit"},
        {.mName = "grown_town",
         .mFirst = {.mEra = "Pre-industrial", .mMainBuildings = 130, .mDistrictKind = "grown_town"},
         .mSecond = {.mEra = "Gründerzeit", .mMainBuildings = 300, .mDistrictKind = "tenements"},
         .mThird = {.mEra = "Gründerzeit", .mMainBuildings = 200, .mDistrictKind = "villas"},
         .mUnusedEra = "Contemporary"},
    };
    return towns;
}

// The settings of `town` with its first `phases` Phases.
SettlementSettings SettingsOf(const Town& town, std::size_t phases = 3) {
    SettlementSettings settings{.mSeed = 1};
    const std::vector<PhaseSettings> all = {town.mFirst, town.mSecond, town.mThird};
    settings.mPhases.assign(all.begin(), all.begin() + static_cast<std::ptrdiff_t>(phases));
    return settings;
}

// What a call of MakeSettlement gave, and what the host heard of it.
struct Made {
    Result<Settlement> mSettlement;
    std::vector<Progress> mHeard = {};
    std::vector<RecordingLogSink::Record> mRecords = {};
};

// Makes a Settlement from `settings` and `texts` on `pool`, with `last`, and sets `stop` in the
// progress call `stopAt`, counted from 0, if there is one.
Made MakeWith(const SettlementSettings& settings, const Texts& texts, const Settlement* last,
              ThreadPool& pool, std::optional<std::size_t> stopAt = std::nullopt) {
    RecordingLogSink sink(LogLevel::Info);
    std::atomic<bool> stop = false;
    std::vector<Progress> heard;
    const auto progress = [&](const Progress& call) {
        if (stopAt.has_value() && heard.size() == *stopAt) {
            stop = true;
        }
        heard.push_back(call);
    };
    const std::vector<std::string_view> views = ViewsOf(texts);
    Result<Settlement> made = MakeSettlement(settings, views, &pool, &sink, progress, &stop, last);
    return {.mSettlement = std::move(made), .mHeard = std::move(heard), .mRecords = sink.Records()};
}

// How the info record that says how many Phases were kept starts.
constexpr std::string_view kKeptRecord = "Kept ";

// How many Phases the info record of `made` says were kept, or std::nullopt when it has none, or
// more than one.
std::optional<std::size_t> KeptOf(const Made& made) {
    std::optional<std::size_t> kept;
    int records = 0;
    for (const RecordingLogSink::Record& record : made.mRecords) {
        const std::string_view message = record.mMessage;
        if (record.mLevel != LogLevel::Info || record.mSource != LogSource::Settlement ||
            !message.starts_with(kKeptRecord)) {
            continue;
        }
        ++records;
        std::size_t number = 0;
        const std::string_view rest = message.substr(kKeptRecord.size());
        const auto [end, error] = std::from_chars(rest.data(), rest.data() + rest.size(), number);
        if (error == std::errc{}) {
            kept = number;
        }
    }
    return records == 1 ? kept : std::nullopt;
}

// How many Phases `made` made, by the starts of Growth that the host heard.
std::size_t PhasesHeard(const Made& made) {
    return static_cast<std::size_t>(std::ranges::count_if(made.mHeard, [](const Progress& heard) {
        return heard.mStep == Step::Growth && heard.mShare == 0.0;
    }));
}

// The messages of the warnings of `made`.
std::vector<std::string> WarningsOf(const Made& made) {
    std::vector<std::string> warnings;
    for (const RecordingLogSink::Record& record : made.mRecords) {
        if (record.mLevel == LogLevel::Warning) {
            warnings.push_back(record.mMessage);
        }
    }
    return warnings;
}

// A failure for each way in which `edited` differs from `scratch`, the same settings made without
// a last Settlement: its Layout, field by field, its Phases and what it keeps of its origin.
void ExpectSame(const Settlement& edited, const Settlement& scratch) {
    for (const std::string& difference : LayoutDifferences(LayoutOf(edited), LayoutOf(scratch))) {
        ADD_FAILURE() << difference;
    }
    EXPECT_TRUE(std::ranges::equal(edited.Phases(), scratch.Phases()));
    const SettlementOrigin& editedOrigin = SettlementAccess::OriginOf(edited);
    const SettlementOrigin& scratchOrigin = SettlementAccess::OriginOf(scratch);
    EXPECT_EQ(editedOrigin.mSettings.mPhases.size(), scratchOrigin.mSettings.mPhases.size());
    EXPECT_EQ(editedOrigin.mSettings.mSeed, scratchOrigin.mSettings.mSeed);
    EXPECT_EQ(editedOrigin.mRuleFiles.size(), scratchOrigin.mRuleFiles.size());
    EXPECT_EQ(editedOrigin.mBuiltInRuleFile, scratchOrigin.mBuiltInRuleFile);
    EXPECT_EQ(editedOrigin.mResolvedPhases, scratchOrigin.mResolvedPhases);
    EXPECT_EQ(editedOrigin.mRuleFileTexts, scratchOrigin.mRuleFileTexts);
    EXPECT_EQ(editedOrigin.mPhaseEnds, scratchOrigin.mPhaseEnds);
}

// Makes `settings` with `texts` from scratch, and checks that `edited`, made with a last
// Settlement, came to the same: the same Settlement, or the same mistake, and the same warnings.
void ExpectSameAsFromScratch(const Made& edited, const SettlementSettings& settings,
                             const Texts& texts, ThreadPool& pool) {
    const Made scratch = MakeWith(settings, texts, nullptr, pool);
    ASSERT_EQ(edited.mSettlement.has_value(), scratch.mSettlement.has_value());
    if (!scratch.mSettlement.has_value()) {
        EXPECT_EQ(edited.mSettlement.error().mCode, scratch.mSettlement.error().mCode);
        EXPECT_EQ(edited.mSettlement.error().mMessage, scratch.mSettlement.error().mMessage);
        EXPECT_EQ(edited.mSettlement.error().mKeyPath, scratch.mSettlement.error().mKeyPath);
        EXPECT_EQ(edited.mSettlement.error().mLine, scratch.mSettlement.error().mLine);
        EXPECT_EQ(edited.mSettlement.error().mColumn, scratch.mSettlement.error().mColumn);
        EXPECT_EQ(edited.mSettlement.error().mRuleFile, scratch.mSettlement.error().mRuleFile);
        return;
    }
    ExpectSame(*edited.mSettlement, *scratch.mSettlement);
    EXPECT_EQ(WarningsOf(edited), WarningsOf(scratch));
}

// One edit of the table of the ticket.
struct Edit {
    std::string mName;
    // The Phases of the Settlement made before, of the town with the Rule Files that ship.
    std::size_t mLastPhases = 3;
    // The settings and texts after the edit.
    SettlementSettings mSettings;
    Texts mTexts;
    std::size_t mKept = 0;
};

// The edits of the table of the ticket, on `town`.
std::vector<Edit> EditsOf(const Town& town) {
    const SettlementSettings three = SettingsOf(town);
    const SettlementSettings two = SettingsOf(town, 2);
    const Texts texts = ShippedTexts();
    std::vector<Edit> edits;
    const auto edit = [&](std::string name, SettlementSettings settings, Texts edited,
                          std::size_t kept) {
        edits.push_back({.mName = std::move(name),
                         .mSettings = std::move(settings),
                         .mTexts = std::move(edited),
                         .mKept = kept});
    };
    edit("none", three, texts, 3);
    edits.push_back({.mName = "a Phase more at the end",
                     .mLastPhases = 2,
                     .mSettings = three,
                     .mTexts = texts,
                     .mKept = 2});
    edit("the last Phase taken away", two, texts, 2);
    SettlementSettings changed = three;
    changed.mPhases[2].mMainBuildings += 40;
    edit("the count of the last Phase", changed, texts, 2);
    changed = three;
    changed.mPhases[1].mMainBuildings += 40;
    edit("the count of the second Phase", changed, texts, 1);
    changed = three;
    changed.mPhases[1].mDistrictKind = three.mPhases[2].mDistrictKind == "village_edge"
                                           ? std::optional<std::string>("apartments")
                                           : three.mPhases[2].mDistrictKind;
    edit("the District Kind of the second Phase", changed, texts, 1);
    changed = three;
    changed.mPhases[2].mRank = Rank::MiddleSizedTown;
    edit("the Rank of the last Phase", changed, texts, 2);
    edit("the Rule File of the later Phases", three, EditedAtEnd(texts, town.mSecond.mEra), 1);
    edit("the Rule File of the first Phase", three, EditedAtEnd(texts, town.mFirst.mEra), 0);
    edit("a Rule File that no Phase uses", three, EditedAtEnd(texts, town.mUnusedEra), 3);
    changed = three;
    changed.mSeed = 2;
    edit("the seed", changed, texts, 0);
    changed = three;
    changed.mBorough = true;
    edit("a Borough", changed, texts, 0);
    changed = three;
    changed.mRegion = Region::North;
    edit("the Region", changed, texts, 0);
    return edits;
}

// The number of the first Main Building of each Phase of `layout`, as DescribeBuilding takes it.
std::vector<std::uint32_t> FirstMainBuildingOfEachPhase(const Layout& layout) {
    std::vector<std::optional<std::uint32_t>> first(layout.mPhases.size());
    for (std::size_t i = 0; i < layout.mFootprints.size(); ++i) {
        const CityGrammar::Detail::Footprint& footprint = layout.mFootprints[i];
        if (footprint.mPart != CityGrammar::Detail::BuildingPart::MainBuilding) {
            continue;
        }
        const std::uint32_t block = layout.mLots[footprint.mLot].mBlock;
        const std::uint32_t phase = layout.mDistricts[layout.mBlocks[block].mDistrict].mPhase;
        if (!first[phase].has_value()) {
            first[phase] = static_cast<std::uint32_t>(i);
        }
    }
    std::vector<std::uint32_t> buildings;
    for (const std::optional<std::uint32_t>& building : first) {
        EXPECT_TRUE(building.has_value());
        if (building.has_value()) {
            buildings.push_back(*building);
        }
    }
    return buildings;
}

// What DescribeBuilding says of `building` of `settlement` with `texts`.
CityGrammar::AboutBuilding Describe(const Settlement& settlement, std::uint32_t building,
                                    const Texts& texts) {
    const std::vector<std::string_view> views = ViewsOf(texts);
    Result<CityGrammar::AboutBuilding> about =
        CityGrammar::DescribeBuilding(settlement, building, views);
    EXPECT_TRUE(about.has_value());
    return about.has_value() ? std::move(about).value() : CityGrammar::AboutBuilding{};
}

// Makes each edit of the table on `town`, and checks which Phases it kept and that it came to the
// same as from scratch.
void CheckEditsOfTheTable(const Town& town) {
    ThreadPool pool(8);
    const Texts texts = ShippedTexts();
    const Made lastOfTwo = MakeWith(SettingsOf(town, 2), texts, nullptr, pool);
    const Made lastOfThree = MakeWith(SettingsOf(town, 3), texts, nullptr, pool);
    ASSERT_TRUE(lastOfTwo.mSettlement.has_value()) << lastOfTwo.mSettlement.error().mMessage;
    ASSERT_TRUE(lastOfThree.mSettlement.has_value()) << lastOfThree.mSettlement.error().mMessage;
    for (const Edit& edit : EditsOf(town)) {
        SCOPED_TRACE(edit.mName);
        const Settlement& last = *(edit.mLastPhases == 2 ? lastOfTwo : lastOfThree).mSettlement;
        const Made made = MakeWith(edit.mSettings, edit.mTexts, &last, pool);
        ASSERT_TRUE(made.mSettlement.has_value()) << made.mSettlement.error().mMessage;
        EXPECT_EQ(KeptOf(made), edit.mKept);
        EXPECT_EQ(PhasesHeard(made), edit.mSettings.mPhases.size() - edit.mKept);
        ASSERT_NO_FATAL_FAILURE(ExpectSameAsFromScratch(made, edit.mSettings, edit.mTexts, pool));
    }
}

TEST(KeptPhases, EachEditOfTheTableOnAVillageKeepsItsPhasesAndMakesTheSameSettlement) {
    CheckEditsOfTheTable(Towns().front());
}

TEST(KeptPhases, EachEditOfTheTableOnAGrownTownKeepsItsPhasesAndMakesTheSameSettlement) {
    CheckEditsOfTheTable(Towns().back());
}

TEST(KeptPhases, AChangeToTheRiverKeepsNoPhase) {
    ThreadPool pool(8);
    const Texts texts = ShippedTexts();
    const SettlementSettings without = SettingsOf(Towns().front(), 1);
    SettlementSettings with = without;
    with.mRiver = CityGrammar::RiverSettings{};
    SettlementSettings wider = with;
    wider.mRiver->mWidthM = 30.0;
    const Made last = MakeWith(without, texts, nullptr, pool);
    ASSERT_TRUE(last.mSettlement.has_value());
    const Made river = MakeWith(with, texts, &*last.mSettlement, pool);
    ASSERT_TRUE(river.mSettlement.has_value()) << river.mSettlement.error().mMessage;
    EXPECT_EQ(KeptOf(river), 0U);
    ASSERT_NO_FATAL_FAILURE(ExpectSameAsFromScratch(river, with, texts, pool));
    const Made same = MakeWith(with, texts, &*river.mSettlement, pool);
    EXPECT_EQ(KeptOf(same), 1U);
    const Made widened = MakeWith(wider, texts, &*river.mSettlement, pool);
    ASSERT_TRUE(widened.mSettlement.has_value()) << widened.mSettlement.error().mMessage;
    EXPECT_EQ(KeptOf(widened), 0U);
    ASSERT_NO_FATAL_FAILURE(ExpectSameAsFromScratch(widened, wider, texts, pool));
}

// No Settlement with a railway can be made yet (CheckLinesToMake), so the railway is compared
// where KeptPhases decides.
TEST(KeptPhases, AChangeToTheRailwayKeepsNoPhase) {
    ThreadPool pool(8);
    const Texts texts = ShippedTexts();
    const std::vector<std::string_view> views = ViewsOf(texts);
    const SettlementSettings settings = SettingsOf(Towns().front());
    const Made last = MakeWith(settings, texts, nullptr, pool);
    ASSERT_TRUE(last.mSettlement.has_value());
    const std::vector<CityGrammar::Detail::ResolvedPhase>& phases =
        SettlementAccess::OriginOf(*last.mSettlement).mResolvedPhases;
    EXPECT_EQ(CityGrammar::Detail::KeptPhases(&*last.mSettlement, settings, phases, views), 3U);
    SettlementSettings railway = settings;
    railway.mRailway = CityGrammar::RailwaySettings{};
    EXPECT_EQ(CityGrammar::Detail::KeptPhases(&*last.mSettlement, railway, phases, views), 0U);
    EXPECT_EQ(CityGrammar::Detail::KeptPhases(nullptr, settings, phases, views), 0U);
    // With a railway, MakeSettlement returns the same mistake with a last Settlement as without.
    const Made made = MakeWith(railway, texts, &*last.mSettlement, pool);
    ASSERT_FALSE(made.mSettlement.has_value());
    ASSERT_NO_FATAL_FAILURE(ExpectSameAsFromScratch(made, railway, texts, pool));
}

// A Settlement whose origin doesn't say what it needs, such as one put together by hand, keeps
// nothing.
TEST(KeptPhases, ASettlementThatDoesNotKnowItsPhasesKeepsNone) {
    ThreadPool pool(8);
    const Texts texts = ShippedTexts();
    const std::vector<std::string_view> views = ViewsOf(texts);
    const SettlementSettings settings = SettingsOf(Towns().front());
    const Made last = MakeWith(settings, texts, nullptr, pool);
    ASSERT_TRUE(last.mSettlement.has_value());
    const SettlementOrigin& origin = SettlementAccess::OriginOf(*last.mSettlement);
    SettlementOrigin withoutEnds = origin;
    withoutEnds.mPhaseEnds.clear();
    const Settlement byHand =
        SettlementAccess::Make(LayoutOf(*last.mSettlement), std::move(withoutEnds));
    EXPECT_EQ(CityGrammar::Detail::KeptPhases(&byHand, settings, origin.mResolvedPhases, views),
              0U);
    // Another Layout than the one its lengths were counted on.
    Layout shorter = LayoutOf(*last.mSettlement);
    shorter.mTrees.pop_back();
    const Settlement changed = SettlementAccess::Make(std::move(shorter), origin);
    EXPECT_EQ(CityGrammar::Detail::KeptPhases(&changed, settings, origin.mResolvedPhases, views),
              0U);
}

TEST(KeptPhases, AnEditOfTheFirstPhaseMakesTheLaterOneAgainToo) {
    ThreadPool pool(8);
    const Texts texts = ShippedTexts();
    for (const Town& town : Towns()) {
        SCOPED_TRACE(town.mName);
        const SettlementSettings settings = SettingsOf(town, 2);
        SettlementSettings edited = settings;
        edited.mPhases[0].mMainBuildings += 10;
        const Made last = MakeWith(settings, texts, nullptr, pool);
        ASSERT_TRUE(last.mSettlement.has_value());
        const Made made = MakeWith(edited, texts, &*last.mSettlement, pool);
        ASSERT_TRUE(made.mSettlement.has_value()) << made.mSettlement.error().mMessage;
        EXPECT_EQ(KeptOf(made), 0U);
        EXPECT_EQ(PhasesHeard(made), 2U);
        ASSERT_NO_FATAL_FAILURE(ExpectSameAsFromScratch(made, edited, texts, pool));
        // The later Phase, whose settings stayed the same, came out otherwise.
        const Layout& before = LayoutOf(*last.mSettlement);
        const Layout& after = LayoutOf(*made.mSettlement);
        ASSERT_EQ(before.mPhases.size(), 2U);
        ASSERT_EQ(after.mPhases.size(), 2U);
        EXPECT_NE(SettlementAccess::OriginOf(*last.mSettlement).mPhaseEnds,
                  SettlementAccess::OriginOf(*made.mSettlement).mPhaseEnds);
    }
}

// A Rule File that isn't complete (#374) is refused before any Phase is taken over, with the same
// mistake as from scratch, so the log doesn't say how many Phases were kept.
TEST(KeptPhases, ARuleFileThatIsNotCompleteIsRefusedBeforeAnyPhaseIsKept) {
    ThreadPool pool(8);
    const Texts texts = ShippedTexts();
    const Town& town = Towns().back();
    const SettlementSettings settings = SettingsOf(town);
    const Made last = MakeWith(settings, texts, nullptr, pool);
    ASSERT_TRUE(last.mSettlement.has_value());
    // The later Phases lack the count that Growth needs; the first one stays as it was.
    const std::size_t place = PlaceOf(town.mSecond.mEra);
    Texts lacking = texts;
    const std::size_t at = lacking[place].find("main_buildings_per_100_m = 4.2");
    ASSERT_NE(at, std::string::npos);
    lacking[place].insert(at, "# ");
    const Made made = MakeWith(settings, lacking, &*last.mSettlement, pool);
    ASSERT_FALSE(made.mSettlement.has_value());
    EXPECT_EQ(made.mSettlement.error().mCode, ErrorCode::RuleFileInvalid);
    EXPECT_EQ(made.mSettlement.error().mRuleFile, place);
    EXPECT_TRUE(made.mHeard.empty());
    EXPECT_EQ(KeptOf(made), std::nullopt);
    ASSERT_NO_FATAL_FAILURE(ExpectSameAsFromScratch(made, settings, lacking, pool));
}

TEST(KeptPhases, RuleFilesInAnotherOrderKeepEveryPhaseAndAnswerWithTheirNewPlaces) {
    ThreadPool pool(8);
    const Texts texts = ShippedTexts();
    Texts reversed = texts;
    std::ranges::reverse(reversed);
    const Town& town = Towns().back();
    const SettlementSettings settings = SettingsOf(town);
    const Made last = MakeWith(settings, texts, nullptr, pool);
    ASSERT_TRUE(last.mSettlement.has_value());
    const Made made = MakeWith(settings, reversed, &*last.mSettlement, pool);
    ASSERT_TRUE(made.mSettlement.has_value()) << made.mSettlement.error().mMessage;
    EXPECT_EQ(KeptOf(made), 3U);
    EXPECT_TRUE(made.mHeard.empty());
    ASSERT_NO_FATAL_FAILURE(ExpectSameAsFromScratch(made, settings, reversed, pool));
    const Made scratch = MakeWith(settings, reversed, nullptr, pool);
    ASSERT_TRUE(scratch.mSettlement.has_value());
    const std::vector<std::uint32_t> buildings =
        FirstMainBuildingOfEachPhase(LayoutOf(*made.mSettlement));
    ASSERT_EQ(buildings.size(), 3U);
    for (const std::uint32_t building : buildings) {
        SCOPED_TRACE(building);
        const CityGrammar::AboutBuilding about = Describe(*made.mSettlement, building, reversed);
        EXPECT_EQ(about, Describe(*scratch.mSettlement, building, reversed));
        ASSERT_TRUE(about.mPlacedBy.has_value());
        const CityGrammar::AboutBuilding before = Describe(*last.mSettlement, building, texts);
        ASSERT_TRUE(before.mPlacedBy.has_value());
        // The same line, in the text at its new place.
        EXPECT_EQ(about.mPlacedBy->mRuleFile, texts.size() - 1 - before.mPlacedBy->mRuleFile);
        EXPECT_EQ(about.mPlacedBy->mLine, before.mPlacedBy->mLine);
    }
}

TEST(KeptPhases, DescribeBuildingFindsItsLineAfterLinesWereAddedAtTheTop) {
    ThreadPool pool(8);
    constexpr int kAdded = 4;
    const Texts texts = ShippedTexts();
    const Town& town = Towns().front();
    const Texts edited = EditedAtTop(texts, town.mSecond.mEra, kAdded);
    const SettlementSettings settings = SettingsOf(town);
    const Made last = MakeWith(settings, texts, nullptr, pool);
    ASSERT_TRUE(last.mSettlement.has_value());
    const Made made = MakeWith(settings, edited, &*last.mSettlement, pool);
    ASSERT_TRUE(made.mSettlement.has_value()) << made.mSettlement.error().mMessage;
    EXPECT_EQ(KeptOf(made), 1U);
    const std::vector<std::uint32_t> buildings =
        FirstMainBuildingOfEachPhase(LayoutOf(*made.mSettlement));
    ASSERT_EQ(buildings.size(), 3U);
    for (std::size_t p = 0; p < buildings.size(); ++p) {
        SCOPED_TRACE(p);
        const CityGrammar::AboutBuilding about = Describe(*made.mSettlement, buildings[p], edited);
        const CityGrammar::AboutBuilding before = Describe(*last.mSettlement, buildings[p], texts);
        ASSERT_TRUE(about.mPlacedBy.has_value());
        ASSERT_TRUE(before.mPlacedBy.has_value());
        // The first Phase was kept, and its Rule File has no new lines; the later ones have.
        EXPECT_EQ(about.mPlacedBy->mLine, before.mPlacedBy->mLine + (p == 0 ? 0 : kAdded));
        EXPECT_EQ(about.mPlacedBy->mRuleFile, before.mPlacedBy->mRuleFile);
    }
}

TEST(KeptPhases, TheLastSettlementStaysAsItIsAndTheNewOneOutlivesIt) {
    ThreadPool pool(8);
    const Texts texts = ShippedTexts();
    const Town& town = Towns().front();
    const SettlementSettings settings = SettingsOf(town);
    SettlementSettings edited = settings;
    edited.mPhases[2].mMainBuildings += 30;
    std::optional<Made> last = MakeWith(settings, texts, nullptr, pool);
    ASSERT_TRUE(last->mSettlement.has_value());
    const Layout copy = LayoutOf(*last->mSettlement);
    const SettlementOrigin origin = SettlementAccess::OriginOf(*last->mSettlement);
    const std::vector<CityGrammar::SettlementPhase> phases(last->mSettlement->Phases().begin(),
                                                           last->mSettlement->Phases().end());
    const auto expectUnchanged = [&] {
        EXPECT_TRUE(LayoutDifferences(LayoutOf(*last->mSettlement), copy).empty());
        EXPECT_TRUE(std::ranges::equal(last->mSettlement->Phases(), phases));
        const SettlementOrigin& now = SettlementAccess::OriginOf(*last->mSettlement);
        EXPECT_EQ(now.mPhaseEnds, origin.mPhaseEnds);
        EXPECT_EQ(now.mResolvedPhases, origin.mResolvedPhases);
        EXPECT_EQ(now.mRuleFileTexts, origin.mRuleFileTexts);
    };

    // Made, stopped half-way and ended with a mistake.
    Made made = MakeWith(edited, texts, &*last->mSettlement, pool);
    ASSERT_TRUE(made.mSettlement.has_value());
    expectUnchanged();
    const Made stopped = MakeWith(edited, texts, &*last->mSettlement, pool, 3);
    ASSERT_FALSE(stopped.mSettlement.has_value());
    EXPECT_EQ(stopped.mSettlement.error().mCode, ErrorCode::Stopped);
    expectUnchanged();
    SettlementSettings wrong = edited;
    wrong.mPhases[2].mMainBuildings = 5;
    const Made mistake = MakeWith(wrong, texts, &*last->mSettlement, pool);
    ASSERT_FALSE(mistake.mSettlement.has_value());
    EXPECT_EQ(mistake.mSettlement.error().mCode, ErrorCode::OutOfRange);
    expectUnchanged();

    // The new one works once the last one is gone.
    last.reset();
    ASSERT_NO_FATAL_FAILURE(ExpectSameAsFromScratch(made, edited, texts, pool));
    const Made next = MakeWith(settings, texts, &*made.mSettlement, pool);
    ASSERT_TRUE(next.mSettlement.has_value());
    EXPECT_EQ(KeptOf(next), 2U);
    ASSERT_NO_FATAL_FAILURE(ExpectSameAsFromScratch(next, settings, texts, pool));
}

TEST(KeptPhases, TheHostHearsTheStepsOfThePhasesMadeAndTheLogSaysHowManyWereKept) {
    ThreadPool pool(8);
    const Texts texts = ShippedTexts();
    const Town& town = Towns().front();
    const SettlementSettings settings = SettingsOf(town);
    SettlementSettings edited = settings;
    edited.mPhases[2].mMainBuildings += 30;
    const Made last = MakeWith(settings, texts, nullptr, pool);
    ASSERT_TRUE(last.mSettlement.has_value());
    // Without a last Settlement, no record says how many were kept.
    EXPECT_EQ(KeptOf(last), std::nullopt);
    EXPECT_TRUE(std::ranges::none_of(last.mRecords, [](const RecordingLogSink::Record& record) {
        return record.mMessage.starts_with(kKeptRecord);
    }));

    const Made made = MakeWith(edited, texts, &*last.mSettlement, pool);
    ASSERT_TRUE(made.mSettlement.has_value());
    const Made scratch = MakeWith(edited, texts, nullptr, pool);
    ASSERT_TRUE(scratch.mSettlement.has_value());
    // The steps of the last Phase, as the host hears them when it is made from scratch.
    const std::size_t ofOnePhase = scratch.mHeard.size() / 3;
    ASSERT_EQ(ofOnePhase * 3, scratch.mHeard.size());
    const std::vector<Progress> ofLast(
        scratch.mHeard.end() - static_cast<std::ptrdiff_t>(ofOnePhase), scratch.mHeard.end());
    EXPECT_EQ(made.mHeard, ofLast);

    // One record says how many were kept, and no record of a kept Phase comes again.
    const auto count = [](const Made& of, std::string_view start) {
        return std::ranges::count_if(of.mRecords, [&](const RecordingLogSink::Record& record) {
            return record.mMessage.starts_with(start);
        });
    };
    EXPECT_EQ(KeptOf(made), 2U);
    EXPECT_NE(std::ranges::find_if(made.mRecords,
                                   [](const RecordingLogSink::Record& record) {
                                       return record.mMessage ==
                                              "Kept 2 of the 3 Phases of the last Settlement.";
                                   }),
              made.mRecords.end());
    EXPECT_EQ(count(made, "Made Phase 1 "), 0);
    EXPECT_EQ(count(made, "Made Phase 2 "), 0);
    EXPECT_EQ(count(made, "Made Phase 3 "), 1);
    EXPECT_EQ(count(made, "Made a Settlement "), 1);
    // The warnings about Amenities come for every Phase, as from scratch.
    EXPECT_EQ(WarningsOf(made), WarningsOf(scratch));
}

// A log that stops the work when it hears how many Phases were kept, after the Rule Files were read
// and the Phases resolved.
class StopWhenKept : public CityGrammar::LogSink {
public:
    explicit StopWhenKept(std::atomic<bool>& stop) noexcept : mStop(stop) {}

    [[nodiscard]] LogLevel HighestLevel() const noexcept override { return LogLevel::Info; }

    void Write(const CityGrammar::LogRecord& record) noexcept override {
        if (record.mMessage.starts_with(kKeptRecord)) {
            mStop = true;
        }
    }

private:
    std::atomic<bool>& mStop;
};

TEST(KeptPhases, StoppingWhenEveryPhaseIsKeptStopsTheWork) {
    ThreadPool pool(8);
    const Texts texts = ShippedTexts();
    const SettlementSettings settings = SettingsOf(Towns().front());
    const Made last = MakeWith(settings, texts, nullptr, pool);
    ASSERT_TRUE(last.mSettlement.has_value());
    std::atomic<bool> stop = false;
    StopWhenKept sink(stop);
    std::size_t heard = 0;
    const auto progress = [&](const Progress&) {
        ++heard;
    };
    const std::vector<std::string_view> views = ViewsOf(texts);
    const Result<Settlement> made =
        MakeSettlement(settings, views, &pool, &sink, progress, &stop, &*last.mSettlement);
    ASSERT_TRUE(stop);
    ASSERT_FALSE(made.has_value());
    EXPECT_EQ(made.error().mCode, ErrorCode::Stopped);
    EXPECT_EQ(heard, 0U);
}

// The warnings about Amenities that found no room come for the kept Phases too: a grown_town whose
// town hall is too large for its market square, with an edit of its last Phase.
TEST(KeptPhases, TheWarningsAboutAmenitiesComeForKeptPhasesToo) {
    ThreadPool pool(8);
    Texts texts = ShippedTexts();
    constexpr std::string_view kTownHall =
        R"(town_hall     = { where = "square", width = 12, length = 12 })";
    std::string& preIndustrial = texts[PlaceOf("Pre-industrial")];
    const std::size_t at = preIndustrial.find(kTownHall);
    ASSERT_NE(at, std::string::npos);
    preIndustrial.replace(at, kTownHall.size(),
                          R"(town_hall     = { where = "square", width = 90, length = 12 })");
    const SettlementSettings settings = SettingsOf(Towns().back());
    SettlementSettings edited = settings;
    edited.mPhases[2].mMainBuildings += 30;
    const Made last = MakeWith(settings, texts, nullptr, pool);
    ASSERT_TRUE(last.mSettlement.has_value()) << last.mSettlement.error().mMessage;
    const Made made = MakeWith(edited, texts, &*last.mSettlement, pool);
    ASSERT_TRUE(made.mSettlement.has_value()) << made.mSettlement.error().mMessage;
    EXPECT_EQ(KeptOf(made), 2U);
    const std::vector<std::string> warnings = WarningsOf(made);
    EXPECT_NE(std::ranges::find(warnings, "The Amenity town_hall of Phase 1 found no room, so it "
                                          "is left out."),
              warnings.end());
    ASSERT_NO_FATAL_FAILURE(ExpectSameAsFromScratch(made, edited, texts, pool));
}

TEST(KeptPhases, OneThreadAndSeveralKeepTheSameLayout) {
    ThreadPool one(1);
    ThreadPool eight(8);
    const Texts texts = ShippedTexts();
    const Town& town = Towns().back();
    const SettlementSettings settings = SettingsOf(town);
    SettlementSettings edited = settings;
    edited.mPhases[2].mMainBuildings += 30;
    const Made lastOnOne = MakeWith(settings, texts, nullptr, one);
    const Made lastOnEight = MakeWith(settings, texts, nullptr, eight);
    ASSERT_TRUE(lastOnOne.mSettlement.has_value());
    ASSERT_TRUE(lastOnEight.mSettlement.has_value());
    const Made onOne = MakeWith(edited, texts, &*lastOnOne.mSettlement, one);
    const Made onEight = MakeWith(edited, texts, &*lastOnEight.mSettlement, eight);
    ASSERT_TRUE(onOne.mSettlement.has_value());
    ASSERT_TRUE(onEight.mSettlement.has_value());
    EXPECT_EQ(KeptOf(onOne), 2U);
    EXPECT_EQ(KeptOf(onEight), 2U);
    ExpectSame(*onOne.mSettlement, *onEight.mSettlement);
}

// A random edit of `settings` and `texts`, the `index`-th of a row: a count, a District Kind, a
// Rank, a Phase more or less, a Rule File edited or moved, the seed, or a mistake.
void EditAtRandom(std::uint64_t index, const Town& town, SettlementSettings& settings,
                  Texts& texts) {
    const auto roll = [index](std::uint64_t what, std::uint64_t of) {
        return Hash(0x373, StreamId::Choice, index, what) % of;
    };
    const std::size_t phases = settings.mPhases.size();
    const std::size_t phase = 1 + roll(1, phases - 1 == 0 ? 1 : phases - 1);
    switch (roll(0, 10)) {
    case 0:
    case 1:
        if (phases > 1) {
            settings.mPhases[phase].mMainBuildings = 80 + static_cast<std::int64_t>(roll(2, 200));
        }
        break;
    case 2:
        if (phases < 4) {
            PhaseSettings added = town.mThird;
            added.mMainBuildings = 60 + static_cast<std::int64_t>(roll(2, 100));
            settings.mPhases.push_back(added);
        }
        break;
    case 3:
        if (phases > 1) {
            settings.mPhases.pop_back();
        }
        break;
    case 4:
        if (phases > 1) {
            settings.mPhases[phase].mDistrictKind =
                roll(2, 2) == 0 ? town.mSecond.mDistrictKind : town.mThird.mDistrictKind;
            settings.mPhases[phase].mRank =
                roll(3, 3) == 0 ? std::optional<Rank>(Rank::SmallTown) : std::nullopt;
        }
        break;
    case 5: {
        const auto era = std::array<std::string_view, 3>{town.mFirst.mEra, town.mSecond.mEra,
                                                         town.mUnusedEra}[roll(2, 3)];
        // Only rarely the first Era, which makes everything again.
        texts = EditedAtEnd(texts, roll(3, 3) == 0 ? era : town.mSecond.mEra);
        break;
    }
    case 6:
        std::ranges::rotate(texts, texts.begin() + 1);
        break;
    case 7:
        settings.mSeed = 1 + roll(2, 3);
        break;
    case 8:
        // A mistake in the settings.
        settings.mPhases.back().mMainBuildings = 5;
        break;
    default:
        // A mistake in a Rule File.
        texts[roll(2, texts.size())] += "\n= =\n";
        break;
    }
}

TEST(KeptPhases, ThirtyRandomEditsInARowComeToTheSameAsFromScratch) {
    constexpr std::uint64_t kEdits = 30;
    ThreadPool pool(8);
    const Town& town = Towns().front();
    SettlementSettings settings = SettingsOf(town);
    Texts texts = ShippedTexts();
    Made last = MakeWith(settings, texts, nullptr, pool);
    ASSERT_TRUE(last.mSettlement.has_value());
    std::size_t madeCount = 0;
    std::size_t stoppedCount = 0;
    std::size_t mistakeCount = 0;
    std::size_t keptCount = 0;
    for (std::uint64_t index = 0; index < kEdits; ++index) {
        SCOPED_TRACE(index);
        SettlementSettings nextSettings = settings;
        Texts nextTexts = texts;
        EditAtRandom(index, town, nextSettings, nextTexts);
        // Every third edit is stopped after a few progress calls.
        const std::optional<std::size_t> stopAt =
            index % 3 == 2 ? std::optional<std::size_t>(Hash(0x373, StreamId::Choice, index) % 8)
                           : std::nullopt;
        const Layout before = LayoutOf(*last.mSettlement);
        Made made = MakeWith(nextSettings, nextTexts, &*last.mSettlement, pool, stopAt);
        EXPECT_TRUE(LayoutDifferences(LayoutOf(*last.mSettlement), before).empty());
        if (!made.mSettlement.has_value() && made.mSettlement.error().mCode == ErrorCode::Stopped) {
            ASSERT_TRUE(stopAt.has_value());
            ++stoppedCount;
            continue;
        }
        ASSERT_NO_FATAL_FAILURE(ExpectSameAsFromScratch(made, nextSettings, nextTexts, pool));
        if (!made.mSettlement.has_value()) {
            ++mistakeCount;
            continue;
        }
        ++madeCount;
        keptCount += KeptOf(made).value_or(0);
        settings = std::move(nextSettings);
        texts = std::move(nextTexts);
        last = std::move(made);
    }
    // The row has all three kinds of ends, and keeps Phases on the way.
    EXPECT_GE(madeCount, 10U);
    EXPECT_GE(stoppedCount, 3U);
    EXPECT_GE(mistakeCount, 3U);
    EXPECT_GE(keptCount, 10U);
}

} // namespace
