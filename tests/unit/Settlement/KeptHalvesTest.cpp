#include "Basics/Hash.hpp"
#include "Layout/Layout.hpp"
#include "Settlement/PhaseKeys.hpp"
#include "Settlement/SettlementAccess.hpp"
#include "fakes/RecordingLogSink.hpp"
#include "unit/Settlement/Edits.hpp"

#include <CityGrammar/Executor.hpp>
#include <CityGrammar/Progress.hpp>
#include <CityGrammar/Result.hpp>
#include <CityGrammar/Settlement.hpp>
#include <CityGrammar/SettlementSettings.hpp>
#include <CityGrammar/WhatIsHere.hpp>

#include <gtest/gtest.h>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

// An edit keeps the streets and Blocks that it does not change (#396): MakeSettlement with the last
// Settlement takes over the first half of a Phase, its Growth, Streets and Blocks, when nothing
// that it reads has changed, and makes only its Lots and Placement again. An edit that no step
// reads keeps everything. Either way it comes to the same Settlement as from scratch.

using CityGrammar::ErrorCode;
using CityGrammar::PhaseSettings;
using CityGrammar::Progress;
using CityGrammar::Rank;
using CityGrammar::Settlement;
using CityGrammar::SettlementSettings;
using CityGrammar::Step;
using CityGrammar::ThreadPool;
using CityGrammar::Detail::Hash;
using CityGrammar::Detail::LayoutOf;
using CityGrammar::Detail::PhaseKeys;
using CityGrammar::Detail::SettlementAccess;
using CityGrammar::Detail::StreamId;
using CityGrammar::Testing::ExpectSame;
using CityGrammar::Testing::ExpectSameAsFromScratch;
using CityGrammar::Testing::FirstMainBuildingOfEachPhase;
using CityGrammar::Testing::HalvesKeptOf;
using CityGrammar::Testing::KeptOf;
using CityGrammar::Testing::Made;
using CityGrammar::Testing::MakeWith;
using CityGrammar::Testing::PhasesHeard;
using CityGrammar::Testing::PlaceOf;
using CityGrammar::Testing::Replaced;
using CityGrammar::Testing::ShippedTexts;
using CityGrammar::Testing::Texts;
using CityGrammar::Testing::ViewsOf;

namespace {

constexpr std::string_view kGruenderzeit = "Gründerzeit";

// The Settlement of the ticket: a Phase of each of the three Eras, the second of the Gründerzeit.
SettlementSettings ThreeEras() {
    return {.mSeed = 1,
            .mPhases = {{.mEra = "Pre-industrial",
                         .mMainBuildings = 130,
                         .mDistrictKind = "grown_town",
                         .mRank = Rank::SmallTown},
                        {.mEra = std::string(kGruenderzeit), .mMainBuildings = 300},
                        {.mEra = "Contemporary", .mMainBuildings = 250}}};
}

// The keys that `made` keeps for its Phases.
const std::vector<PhaseKeys>& KeysOf(const Made& made) {
    return SettlementAccess::OriginOf(*made.mSettlement).mKeys;
}

// An edit of the Rule File of the Gründerzeit, the second Phase's, of the table of the ticket, and
// what it keeps: so many Phases whole, then the first halves of at least `mLeastHalves` more, and
// of at most `mMostHalves`.
struct Row {
    std::string_view mName;
    std::string_view mFrom;
    std::string_view mTo;
    std::size_t mWhole = 0;
    std::size_t mLeastHalves = 0;
    std::size_t mMostHalves = 0;
};

// What nothing reads, and what only the 3D buildings read.
constexpr Row kKeepAll[] = {
    {.mName = "a comment at the top", .mFrom = "", .mTo = "# A comment.\n", .mWhole = 3},
    {.mName = "a label",
     .mFrom = R"(label = "Rear buildings")",
     .mTo = R"(label = "Rear houses")",
     .mWhole = 3},
    {.mName = "a limit of a Slider",
     .mFrom = "value = 50, min = 0, max = 100",
     .mTo = "value = 50, min = 0, max = 95",
     .mWhole = 3},
    {.mName = "the step of a Slider",
     .mFrom = "value = 50, min = 0, max = 100, step = 5",
     .mTo = "value = 50, min = 0, max = 100, step = 10",
     .mWhole = 3},
    {.mName = "a Slider that nothing uses",
     .mFrom = "[sliders]\n",
     .mTo = "[sliders]\nunused = { value = 1, min = 0, max = 2, step = 1, unit = \"m\", label = "
            "\"Unused\" }\n",
     .mWhole = 3},
    {.mName = "a colour",
     .mFrom = R"({ when = "building.roof is mansard and roofing is slate", do = "tin" })",
     .mTo = R"({ when = "building.roof is mansard and roofing is slate", do = "slate" })",
     .mWhole = 3},
    {.mName = "a size of the windows",
     .mFrom = "{ when = \"building.amenity is market_hall\", do = 2.5 }, { do = 0.75 }",
     .mTo = "{ when = \"building.amenity is market_hall\", do = 2.5 }, { do = 0.8 }",
     .mWhole = 3},
    {.mName = "a rule of Buildings",
     .mFrom = R"(GableWindows = "across { repeat 2.7: Window }")",
     .mTo = R"(GableWindows = "across { repeat 2.8: Window }")",
     .mWhole = 3},
};

// What Placement or the Lots read: the streets and Blocks of the second Phase stay, and those of
// the third when what they read of the second has not changed.
constexpr Row kKeepStreets[] = {
    {.mName = "storeys",
     .mFrom = R"({ when = "lot.amenity is market_hall or lot.amenity is church", do = 1 })",
     .mTo = R"({ when = "lot.amenity is market_hall or lot.amenity is church", do = 2 })",
     .mWhole = 1,
     .mLeastHalves = 1,
     .mMostHalves = 2},
    {.mName = "roof",
     .mFrom =
         R"({ when = "not lot.amenity is none and not lot.amenity is church", do = "hipped" })",
     .mTo = R"({ when = "not lot.amenity is none and not lot.amenity is church", do = "gabled" })",
     .mWhole = 1,
     .mLeastHalves = 1,
     .mMostHalves = 2},
    {.mName = "placement",
     .mFrom = R"({ chance = 92, do = "back { 12: Wing | rest: Courtyard }" })",
     .mTo = R"({ chance = 92, do = "back { 13: Wing | rest: Courtyard }" })",
     .mWhole = 1,
     .mLeastHalves = 1,
     .mMostHalves = 2},
    {.mName = "a choice used only in placement",
     .mFrom = R"(fullness      = { per = "block", from = "25%: nearly_empty | 50%: normal)",
     .mTo = R"(fullness      = { per = "block", from = "30%: nearly_empty | 45%: normal)",
     .mWhole = 1,
     .mLeastHalves = 1,
     .mMostHalves = 2},
    {.mName = "lots",
     .mFrom = "vary = 14",
     .mTo = "vary = 12",
     .mWhole = 1,
     .mLeastHalves = 1,
     .mMostHalves = 2},
    // No choice of the Gründerzeit is used only in `lots`; this Slider is.
    {.mName = "a Slider used only in lots",
     .mFrom = "tenement_width = { value = 18",
     .mTo = "tenement_width = { value = 18.5",
     .mWhole = 1,
     .mLeastHalves = 1,
     .mMostHalves = 2},
};

// What Growth, Streets and Blocks read: only the first Phase stays.
constexpr Row kKeepFirst[] = {
    {.mName = "short_side_depth to 0",
     .mFrom = "short_side_depth = 30",
     .mTo = "short_side_depth = 0",
     .mWhole = 1},
    {.mName = "streets", .mFrom = "side_street = 15", .mTo = "side_street = 16", .mWhole = 1},
    {.mName = "main_buildings_per_100_m",
     .mFrom = "main_buildings_per_100_m = 4.2",
     .mTo = "main_buildings_per_100_m = 4.5",
     .mWhole = 1},
    {.mName = "main_buildings_per_hectare",
     .mFrom = "main_buildings_per_hectare = 10.5",
     .mTo = "main_buildings_per_hectare = 12.5",
     .mWhole = 1},
    {.mName = "amenities",
     .mFrom = R"(school      = { one_per = 300,)",
     .mTo = R"(school      = { one_per = 350,)",
     .mWhole = 1},
};

// Makes the edit of `row` to the Settlement `settings`, made before as `last` with `texts`, and
// checks what it kept and that it came to the same as from scratch.
void CheckRow(const Row& row, const SettlementSettings& settings, const Texts& texts,
              const Made& last, ThreadPool& pool) {
    SCOPED_TRACE(row.mName);
    const Texts edited = Replaced(texts, kGruenderzeit, row.mFrom, row.mTo);
    const Made made = MakeWith(settings, edited, &*last.mSettlement, pool);
    ASSERT_TRUE(made.mSettlement.has_value()) << made.mSettlement.error().mMessage;
    ASSERT_NO_FATAL_FAILURE(ExpectSameAsFromScratch(made, settings, edited, pool));
    EXPECT_EQ(KeptOf(made), row.mWhole);
    const std::optional<std::size_t> halves = HalvesKeptOf(made);
    ASSERT_TRUE(halves.has_value());
    EXPECT_GE(*halves, row.mLeastHalves);
    EXPECT_LE(*halves, row.mMostHalves);
    // The host hears Growth of each Phase whose first half is made.
    EXPECT_EQ(PhasesHeard(made), settings.mPhases.size() - row.mWhole - *halves);
    if (row.mMostHalves == row.mLeastHalves) {
        return;
    }
    // The third Phase keeps its streets and Blocks exactly when what it reads of the second has
    // stayed the same, since the Rule Files are the same for them.
    const std::vector<PhaseKeys>& before = KeysOf(last);
    const std::vector<PhaseKeys>& after = KeysOf(made);
    ASSERT_EQ(before.size(), 3U);
    ASSERT_EQ(after.size(), 3U);
    EXPECT_EQ(after[2].mFirstHalf, before[2].mFirstHalf);
    EXPECT_NE(after[2].mWhole, before[2].mWhole);
    EXPECT_EQ(*halves == 2, after[2].mOlderReads == before[2].mOlderReads);
}

void CheckRows(std::span<const Row> rows) {
    ThreadPool pool(8);
    const Texts texts = ShippedTexts();
    const SettlementSettings settings = ThreeEras();
    const Made last = MakeWith(settings, texts, nullptr, pool);
    ASSERT_TRUE(last.mSettlement.has_value()) << last.mSettlement.error().mMessage;
    for (const Row& row : rows) {
        CheckRow(row, settings, texts, last, pool);
    }
}

TEST(KeptHalves, AnEditThatNoStepOrOnlyThe3DBuildingsReadKeepsEveryPhase) {
    CheckRows(kKeepAll);
}

TEST(KeptHalves, AnEditOfPlacementOrTheLotsKeepsTheStreetsAndBlocksOfItsPhase) {
    CheckRows(kKeepStreets);
}

TEST(KeptHalves, AnEditOfWhatGrowthReadsKeepsOnlyThePhasesBefore) {
    CheckRows(kKeepFirst);
}

// Blocks that stay whole as one Lot keep their corners, and Blocks cut into Lots lose them (#394),
// so an edit from one to the other makes the Blocks of the Phase again, in both directions.
TEST(KeptHalves, AnEditOfWhetherBlocksStayWholeMakesTheBlocksAgain) {
    ThreadPool pool(8);
    SettlementSettings settings = ThreeEras();
    // Under 300 Main Buildings a small town gets only a village edge, whose Blocks are cut.
    settings.mPhases[2].mMainBuildings = 400;
    const Texts cut =
        Replaced(ShippedTexts(), "Contemporary", R"(lots = { technique = "whole_block" })",
                 R"(lots = { technique = "strips", width = 20, depth = 30, leftover = "green" })");
    const Made whole = MakeWith(settings, ShippedTexts(), nullptr, pool);
    ASSERT_TRUE(whole.mSettlement.has_value()) << whole.mSettlement.error().mMessage;
    const Made strips = MakeWith(settings, cut, &*whole.mSettlement, pool);
    ASSERT_TRUE(strips.mSettlement.has_value()) << strips.mSettlement.error().mMessage;
    EXPECT_EQ(KeptOf(strips), 2U);
    EXPECT_EQ(HalvesKeptOf(strips), 0U);
    ASSERT_NO_FATAL_FAILURE(ExpectSameAsFromScratch(strips, settings, cut, pool));
    // The edit reaches the corners of this Settlement, or the test would show nothing.
    EXPECT_GT(LayoutOf(*strips.mSettlement).mCornerLand.size(),
              LayoutOf(*whole.mSettlement).mCornerLand.size());

    const Made back = MakeWith(settings, ShippedTexts(), &*strips.mSettlement, pool);
    ASSERT_TRUE(back.mSettlement.has_value()) << back.mSettlement.error().mMessage;
    EXPECT_EQ(KeptOf(back), 2U);
    EXPECT_EQ(HalvesKeptOf(back), 0U);
    ASSERT_NO_FATAL_FAILURE(ExpectSameAsFromScratch(back, settings, ShippedTexts(), pool));
}

TEST(KeptHalves, ShortSideDepthBackFromZeroKeepsOnlyTheFirstPhase) {
    ThreadPool pool(8);
    const SettlementSettings settings = ThreeEras();
    const Texts zero =
        Replaced(ShippedTexts(), kGruenderzeit, "short_side_depth = 30", "short_side_depth = 0");
    const Made last = MakeWith(settings, zero, nullptr, pool);
    ASSERT_TRUE(last.mSettlement.has_value()) << last.mSettlement.error().mMessage;
    // Another number above 0 keeps the streets, back to 30 doesn't.
    const Made back = MakeWith(settings, ShippedTexts(), &*last.mSettlement, pool);
    ASSERT_TRUE(back.mSettlement.has_value()) << back.mSettlement.error().mMessage;
    EXPECT_EQ(KeptOf(back), 1U);
    EXPECT_EQ(HalvesKeptOf(back), 0U);
    ASSERT_NO_FATAL_FAILURE(ExpectSameAsFromScratch(back, settings, ShippedTexts(), pool));
    const Texts deeper =
        Replaced(ShippedTexts(), kGruenderzeit, "short_side_depth = 30", "short_side_depth = 32");
    const Made another = MakeWith(settings, deeper, &*back.mSettlement, pool);
    ASSERT_TRUE(another.mSettlement.has_value()) << another.mSettlement.error().mMessage;
    EXPECT_EQ(KeptOf(another), 1U);
    EXPECT_GE(HalvesKeptOf(another), 1U);
    ASSERT_NO_FATAL_FAILURE(ExpectSameAsFromScratch(another, settings, deeper, pool));
}

// Deeper fronts move the outlines of the tenements of the Gründerzeit, which the streets of the
// Contemporary Phase keep off (OlderRoads), so that Phase is made again; the storeys of a church
// change no outline, so its streets stay.
TEST(KeptHalves, APlacementEditThatChangesWhatTheStreetsOfALaterPhaseReadMakesThemAgain) {
    ThreadPool pool(8);
    const Texts texts = ShippedTexts();
    const SettlementSettings settings = ThreeEras();
    const Made last = MakeWith(settings, texts, nullptr, pool);
    ASSERT_TRUE(last.mSettlement.has_value()) << last.mSettlement.error().mMessage;

    const Texts moved =
        Replaced(texts, kGruenderzeit, R"({ do = "back { 12.5: Front | rest: Yard }" })",
                 R"({ do = "back { 13.5: Front | rest: Yard }" })");
    const Made made = MakeWith(settings, moved, &*last.mSettlement, pool);
    ASSERT_TRUE(made.mSettlement.has_value()) << made.mSettlement.error().mMessage;
    EXPECT_EQ(KeptOf(made), 1U);
    EXPECT_EQ(HalvesKeptOf(made), 1U);
    EXPECT_NE(KeysOf(made)[2].mOlderReads, KeysOf(last)[2].mOlderReads);
    EXPECT_EQ(KeysOf(made)[2].mFirstHalf, KeysOf(last)[2].mFirstHalf);
    ASSERT_NO_FATAL_FAILURE(ExpectSameAsFromScratch(made, settings, moved, pool));
    // The Footprints of the second Phase did change.
    EXPECT_FALSE(LayoutOf(*made.mSettlement).mFootprints ==
                 LayoutOf(*last.mSettlement).mFootprints);

    const Texts higher =
        Replaced(texts, kGruenderzeit,
                 R"({ when = "lot.amenity is market_hall or lot.amenity is church", do = 1 })",
                 R"({ when = "lot.amenity is market_hall or lot.amenity is church", do = 2 })");
    const Made storeys = MakeWith(settings, higher, &*last.mSettlement, pool);
    ASSERT_TRUE(storeys.mSettlement.has_value()) << storeys.mSettlement.error().mMessage;
    EXPECT_EQ(KeptOf(storeys), 1U);
    EXPECT_EQ(HalvesKeptOf(storeys), 2U);
    ASSERT_NO_FATAL_FAILURE(ExpectSameAsFromScratch(storeys, settings, higher, pool));
}

// The outline of a Phase of the village edge follows its Lots (ADR 0010), so wider Lots move its
// streets, and an edit of `lots` keeps none of them. What only its Placement reads keeps them.
TEST(KeptHalves, AnEditOfTheLotsOfTheVillageEdgeMakesItsStreetsAgain) {
    ThreadPool pool(8);
    const Texts texts = ShippedTexts();
    const SettlementSettings settings{
        .mSeed = 1,
        .mPhases = {
            {.mEra = "Pre-industrial", .mMainBuildings = 60, .mDistrictKind = "village"},
            {.mEra = "Contemporary", .mMainBuildings = 120, .mDistrictKind = "village_edge"}}};
    const Made last = MakeWith(settings, texts, nullptr, pool);
    ASSERT_TRUE(last.mSettlement.has_value()) << last.mSettlement.error().mMessage;

    const Texts wider =
        Replaced(texts, "Contemporary", "width = 18   # a single house", "width = 24");
    const Made lots = MakeWith(settings, wider, &*last.mSettlement, pool);
    ASSERT_TRUE(lots.mSettlement.has_value()) << lots.mSettlement.error().mMessage;
    EXPECT_EQ(KeptOf(lots), 1U);
    EXPECT_EQ(HalvesKeptOf(lots), 0U);
    EXPECT_FALSE(LayoutOf(*lots.mSettlement).mStreets == LayoutOf(*last.mSettlement).mStreets);
    ASSERT_NO_FATAL_FAILURE(ExpectSameAsFromScratch(lots, settings, wider, pool));

    const Texts larger =
        Replaced(texts, "Contemporary", R"(SmallHouse = "across { rest: Green | 7: Front)",
                 R"(SmallHouse = "across { rest: Green | 8: Front)");
    const Made placement = MakeWith(settings, larger, &*last.mSettlement, pool);
    ASSERT_TRUE(placement.mSettlement.has_value()) << placement.mSettlement.error().mMessage;
    EXPECT_EQ(KeptOf(placement), 1U);
    EXPECT_EQ(HalvesKeptOf(placement), 1U);
    ASSERT_NO_FATAL_FAILURE(ExpectSameAsFromScratch(placement, settings, larger, pool));
}

TEST(KeptHalves, TheHostHearsOnlyTheStepsThatAreMade) {
    ThreadPool pool(8);
    const Texts texts = ShippedTexts();
    const SettlementSettings settings = ThreeEras();
    const Made last = MakeWith(settings, texts, nullptr, pool);
    ASSERT_TRUE(last.mSettlement.has_value());
    const Texts moved =
        Replaced(texts, kGruenderzeit, R"({ do = "back { 12.5: Front | rest: Yard }" })",
                 R"({ do = "back { 13.5: Front | rest: Yard }" })");
    const Made made = MakeWith(settings, moved, &*last.mSettlement, pool);
    ASSERT_TRUE(made.mSettlement.has_value());
    ASSERT_EQ(KeptOf(made), 1U);
    ASSERT_EQ(HalvesKeptOf(made), 1U);
    const Made scratch = MakeWith(settings, moved, nullptr, pool);
    ASSERT_TRUE(scratch.mSettlement.has_value());
    // Each Phase of the scratch has the same steps; of the second, the edit hears only Lots and
    // Placement, and all of the third.
    const std::size_t ofOnePhase = scratch.mHeard.size() / 3;
    ASSERT_EQ(ofOnePhase * 3, scratch.mHeard.size());
    std::vector<Progress> expected;
    for (std::size_t i = ofOnePhase; i < scratch.mHeard.size(); ++i) {
        const Progress& heard = scratch.mHeard[i];
        const bool firstHalf = heard.mStep == Step::Growth || heard.mStep == Step::Streets ||
                               heard.mStep == Step::Blocks;
        if (i >= 2 * ofOnePhase || !firstHalf) {
            expected.push_back(heard);
        }
    }
    EXPECT_EQ(made.mHeard, expected);
    EXPECT_TRUE(std::ranges::any_of(made.mRecords, [](const auto& record) {
        return record.mMessage.starts_with("Kept 1 of the 3 Phases of the last Settlement whole, "
                                           "and the streets and Blocks of 1 more; comparing took ");
    }));
}

TEST(KeptHalves, OneThreadAndSeveralKeepTheSameLayout) {
    ThreadPool one(1);
    ThreadPool eight(8);
    const Texts texts = ShippedTexts();
    const SettlementSettings settings = ThreeEras();
    const Texts edited = Replaced(texts, kGruenderzeit, "vary = 14", "vary = 12");
    const Made lastOnOne = MakeWith(settings, texts, nullptr, one);
    const Made lastOnEight = MakeWith(settings, texts, nullptr, eight);
    ASSERT_TRUE(lastOnOne.mSettlement.has_value());
    ASSERT_TRUE(lastOnEight.mSettlement.has_value());
    const Made onOne = MakeWith(settings, edited, &*lastOnOne.mSettlement, one);
    const Made onEight = MakeWith(settings, edited, &*lastOnEight.mSettlement, eight);
    ASSERT_TRUE(onOne.mSettlement.has_value());
    ASSERT_TRUE(onEight.mSettlement.has_value());
    EXPECT_EQ(KeptOf(onOne), 1U);
    EXPECT_EQ(KeptOf(onEight), 1U);
    EXPECT_GE(HalvesKeptOf(onOne), 1U);
    EXPECT_EQ(HalvesKeptOf(onOne), HalvesKeptOf(onEight));
    ExpectSame(*onOne.mSettlement, *onEight.mSettlement);
}

// A building of the second Phase, whose streets and Blocks were kept, and one of the first, kept
// whole, find their lines in the edited text, which has lines more at its top.
TEST(KeptHalves, DescribeBuildingFindsTheLineOfABuildingOfAKeptPhaseInTheNewText) {
    constexpr int kAdded = 3;
    ThreadPool pool(8);
    const Texts texts = ShippedTexts();
    const SettlementSettings settings = ThreeEras();
    const Made last = MakeWith(settings, texts, nullptr, pool);
    ASSERT_TRUE(last.mSettlement.has_value());
    Texts edited = Replaced(texts, kGruenderzeit, "vary = 14", "vary = 12");
    edited = Replaced(edited, kGruenderzeit, "", "# One.\n# Two.\n# Three.\n");
    const Made made = MakeWith(settings, edited, &*last.mSettlement, pool);
    ASSERT_TRUE(made.mSettlement.has_value());
    ASSERT_EQ(KeptOf(made), 1U);
    ASSERT_GE(HalvesKeptOf(made), 1U);
    const Made scratch = MakeWith(settings, edited, nullptr, pool);
    ASSERT_TRUE(scratch.mSettlement.has_value());
    const std::vector<std::uint32_t> first =
        FirstMainBuildingOfEachPhase(LayoutOf(*made.mSettlement));
    ASSERT_GE(first.size(), 2U);
    const std::vector<std::string_view> views = ViewsOf(edited);
    const std::vector<std::string_view> oldViews = ViewsOf(texts);
    for (std::size_t p = 0; p < 2; ++p) {
        SCOPED_TRACE(p);
        const auto about = CityGrammar::DescribeBuilding(*made.mSettlement, first[p], views);
        const auto fromScratch =
            CityGrammar::DescribeBuilding(*scratch.mSettlement, first[p], views);
        ASSERT_TRUE(about.has_value());
        ASSERT_TRUE(fromScratch.has_value());
        EXPECT_EQ(about.value(), fromScratch.value());
        ASSERT_TRUE(about->mPlacedBy.has_value());
        if (p == 0) {
            // The first Phase's Rule File has no new lines.
            const auto before =
                CityGrammar::DescribeBuilding(*last.mSettlement, first[p], oldViews);
            ASSERT_TRUE(before.has_value());
            ASSERT_TRUE(before->mPlacedBy.has_value());
            EXPECT_EQ(about->mPlacedBy->mLine, before->mPlacedBy->mLine);
        } else {
            EXPECT_EQ(about->mPlacedBy->mRuleFile, PlaceOf(kGruenderzeit));
            EXPECT_GT(about->mPlacedBy->mLine, static_cast<std::uint32_t>(kAdded));
        }
    }
}

} // namespace
