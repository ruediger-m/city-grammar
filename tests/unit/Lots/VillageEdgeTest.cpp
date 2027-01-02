#include "Basics/Hash.hpp"
#include "Blocks/Blocks.hpp"
#include "Geometry/Clipper.hpp"
#include "Geometry/Grid.hpp"
#include "Geometry/Polygon.hpp"
#include "Layout/Layout.hpp"
#include "Layout/LayoutHash.hpp"
#include "Layout/LotFrame.hpp"
#include "Layout/StreetLand.hpp"
#include "Lots/Lots.hpp"
#include "Placement/DistrictPlacement.hpp"
#include "Placement/Placement.hpp"
#include "Rules/RuleFile.hpp"
#include "fakes/FakeExecutors.hpp"
#include "unit/Blocks/BentNet.hpp"
#include "unit/Lots/LotChecks.hpp"
#include "unit/Rules/RuleFileChecks.hpp"

#include <CityGrammar/Executor.hpp>
#include <CityGrammar/Result.hpp>
#include <CityGrammar/RuleFiles.hpp>

#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <format>
#include <iostream>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

// The Lots of the village edge, of the shipped rules/contemporary.toml: `strips` by draws, with
// semi-detached houses and small apartment buildings, and `leftover = "join"`.

using CityGrammar::ErrorCode;
using CityGrammar::Result;
using CityGrammar::ThreadPool;
using CityGrammar::Detail::AddBlocks;
using CityGrammar::Detail::AddLots;
using CityGrammar::Detail::BooleanAreas;
using CityGrammar::Detail::BooleanOperation;
using CityGrammar::Detail::BuildingPart;
using CityGrammar::Detail::DepthAtM;
using CityGrammar::Detail::DivideSide;
using CityGrammar::Detail::DrawKind;
using CityGrammar::Detail::DrawValues;
using CityGrammar::Detail::DropNarrowSingleHouses;
using CityGrammar::Detail::FindDefect;
using CityGrammar::Detail::Footprint;
using CityGrammar::Detail::FrontOfLot;
using CityGrammar::Detail::GridPoint;
using CityGrammar::Detail::GuToMetres;
using CityGrammar::Detail::HashLayout;
using CityGrammar::Detail::HashPrefix;
using CityGrammar::Detail::JoinLeftover;
using CityGrammar::Detail::Layout;
using CityGrammar::Detail::Lot;
using CityGrammar::Detail::LotDraw;
using CityGrammar::Detail::LotFront;
using CityGrammar::Detail::MetresToGu;
using CityGrammar::Detail::OpenLand;
using CityGrammar::Detail::Path;
using CityGrammar::Detail::PhaseFacts;
using CityGrammar::Detail::PlaceDistrict;
using CityGrammar::Detail::PlacementSettings;
using CityGrammar::Detail::ReadRuleFile;
using CityGrammar::Detail::Ring;
using CityGrammar::Detail::Rings;
using CityGrammar::Detail::RollDraws;
using CityGrammar::Detail::RuleFile;
using CityGrammar::Detail::RulesAcrossM;
using CityGrammar::Detail::ScaleDraws;
using CityGrammar::Detail::ShortenDraws;
using CityGrammar::Detail::SideDraw;
using CityGrammar::Detail::StreamId;
using CityGrammar::Detail::Street;
using CityGrammar::Detail::StreetReach;
using CityGrammar::Testing::StoppingExecutor;
using LotChecks::AreaSquareM;
using LotChecks::EdgesAtStreet;
using LotChecks::ExpectNoMistake;
using LotChecks::LengthM;
using LotChecks::LotsTileTheirBlocks;
using LotChecks::WritePlan;

namespace {

constexpr std::string_view kContemporary = "Contemporary";
constexpr std::string_view kVillageEdge = "village_edge";
constexpr std::uint64_t kSeed = 11;

// The streets between the rows of Blocks made by hand are 8 m wide.
constexpr double kHalfWidthM = 4.0;
constexpr double kBlockLengthM = 125.0;
constexpr double kBlockDepthM = 56.0;

// How much a measured length may differ from the cut, in metres, by rounding to the grid.
constexpr double kSlackM = 0.05;

// The values of the village edge in the shipped file.
const DrawValues kValues{
    .mWidthM = 18.0, .mVary = 13.0, .mSemiDetachedM = 10.0, .mSemiDetachedShare = 22.0};

// The `lots` of the village edge in the shipped file.
constexpr std::string_view kVillageEdgeLots =
    "[village_edge.lots]\ntechnique = \"strips\"\nwidth = 18   # a single house\ndepth = 28\n"
    "vary = 13   # percent, for single houses only\n"
    "semi_detached = 10   # each of the two Lots of a pair of semi-detached houses\n"
    "semi_detached_share = 22   # the percentage of draws that give a pair of semi-detached "
    "houses\nsmall_apartment_building = 27\n"
    "# The shallowest house that the choices and rules below give: 3.5 m of setback, 9 m of house "
    "and 3 m\n# of garden. A shallower Lot goes to its neighbours.\nleast_depth = 15.5\n"
    "short_side_depth = 0   # short sides get no Lots\nleftover = \"join\"\n";

GridPoint AtM(double eastM, double northM) {
    return {.mEast = MetresToGu(eastM), .mNorth = MetresToGu(northM)};
}

Ring RectangleM(double westM, double southM, double eastM, double northM) {
    return {AtM(westM, southM), AtM(eastM, southM), AtM(eastM, northM), AtM(westM, northM)};
}

PhaseFacts Facts() {
    return PhaseFacts{.mRank = "small_town", .mRegion = "north", .mMainBuildings = 200.0};
}

// The shipped rules/contemporary.toml, with the `lots` of the village edge replaced by `lots`,
// when given.
std::optional<RuleFile> Contemporary(std::string_view lots = {}) {
    const CityGrammar::BuiltInRuleFile* builtIn = RuleFileChecks::BuiltInOfEra(kContemporary);
    std::string text = builtIn == nullptr ? std::string{} : std::string(builtIn->mText);
    if (!lots.empty()) {
        RuleFileChecks::ReplaceOnce(text, kVillageEdgeLots,
                                    std::format("[village_edge.lots]\n{}\n", lots));
    }
    const Result<RuleFile> read = ReadRuleFile(text);
    if (!read.has_value()) {
        ADD_FAILURE() << read.error().mMessage;
        return std::nullopt;
    }
    return read.value();
}

// A Layout whose last District is of the village edge inside `outline`, with `streets` and its
// Blocks found. With `older`, a District of an older Phase lies there first.
Layout VillageEdge(Ring outline, std::vector<Street> streets,
                   std::optional<Ring> older = std::nullopt) {
    Layout layout;
    layout.mPhases.push_back({.mEra = std::string(kContemporary)});
    if (older.has_value()) {
        layout.mDistricts.push_back({.mOutline = {std::move(*older)},
                                     .mEra = std::string(kContemporary),
                                     .mDistrictKind = "inner_city"});
        layout.mPhases.push_back({.mEra = std::string(kContemporary)});
    }
    layout.mDistricts.push_back({.mOutline = {std::move(outline)},
                                 .mEra = std::string(kContemporary),
                                 .mDistrictKind = std::string(kVillageEdge),
                                 .mPhase = static_cast<std::uint32_t>(layout.mPhases.size() - 1)});
    layout.mStreets = std::move(streets);
    AddBlocks(layout, static_cast<std::uint32_t>(layout.mDistricts.size() - 1));
    layout.mCentre = AtM(-1000.0, -1000.0);
    return layout;
}

// `columns` x `rows` Blocks of 125 x `depthM` m, from AtM(kHalfWidthM, kHalfWidthM), with streets
// 8 m wide all round each, and the District of an older Phase `older`, if there is one.
Layout Rows(std::size_t columns, std::size_t rows, std::optional<Ring> older = std::nullopt,
            double depthM = kBlockDepthM) {
    const double stepEastM = kBlockLengthM + (2.0 * kHalfWidthM);
    const double stepNorthM = depthM + (2.0 * kHalfWidthM);
    std::vector<Street> streets;
    const auto add = [&streets](GridPoint from, GridPoint to) {
        streets.push_back(
            Street{.mCentreLine = {from, to}, .mHalfWidthGu = MetresToGu(kHalfWidthM)});
    };
    for (std::size_t row = 0; row <= rows; ++row) {
        for (std::size_t column = 0; column < columns; ++column) {
            const double northM = static_cast<double>(row) * stepNorthM;
            add(AtM(static_cast<double>(column) * stepEastM, northM),
                AtM(static_cast<double>(column + 1) * stepEastM, northM));
        }
    }
    for (std::size_t column = 0; column <= columns; ++column) {
        for (std::size_t row = 0; row < rows; ++row) {
            const double eastM = static_cast<double>(column) * stepEastM;
            add(AtM(eastM, static_cast<double>(row) * stepNorthM),
                AtM(eastM, static_cast<double>(row + 1) * stepNorthM));
        }
    }
    return VillageEdge(RectangleM(0.0, 0.0, static_cast<double>(columns) * stepEastM,
                                  static_cast<double>(rows) * stepNorthM),
                       std::move(streets), std::move(older));
}

// One Block `lengthM` long and `depthM` deep from AtM(0, kHalfWidthM), with a street only along
// its south side.
Layout StreetOnOneSide(double lengthM, double depthM) {
    return VillageEdge(RectangleM(0.0, 0.0, lengthM, depthM + kHalfWidthM),
                       {Street{.mCentreLine = {AtM(-20.0, 0.0), AtM(lengthM + 20.0, 0.0)},
                               .mHalfWidthGu = MetresToGu(kHalfWidthM)}});
}

// The bent net of BentNet for `net` as a District of the village edge.
Layout Bent(std::uint64_t net) {
    return BentNet::District(kContemporary, kVillageEdge, net);
}

// Cuts the last District of `layout` into Lots, failing the test on a mistake.
bool Cut(Layout& layout, const RuleFile& file, CityGrammar::Executor* executor = nullptr,
         std::uint64_t seed = kSeed) {
    const auto district = static_cast<std::uint32_t>(layout.mDistricts.size() - 1);
    const Result<void> added = AddLots(layout, district, file, seed, Facts(), executor);
    if (!added.has_value()) {
        ADD_FAILURE() << added.error().mMessage;
        return false;
    }
    return true;
}

// The south and north edge of the Block of a Rows or StreetOnOneSide Layout, in grid units.
struct LongSides {
    std::int64_t mSouthGu = 0;
    std::int64_t mNorthGu = 0;
};

LongSides LongSidesOf(const Layout& layout, std::uint32_t block) {
    const Ring& ring = layout.mBlocks[block].mArea.front();
    const auto [south, north] = std::ranges::minmax(ring, {}, &GridPoint::mNorth);
    return {.mSouthGu = south.mNorth, .mNorthGu = north.mNorth};
}

// How long the street edges of `lot` along the line north = `northGu` are together, in metres.
double FrontAlongM(const Lot& lot, const Rings& reach, std::int64_t northGu) {
    double frontM = 0.0;
    for (const auto& [from, to] : EdgesAtStreet(lot.mArea.front(), reach)) {
        if (std::abs(from.mNorth - northGu) <= 2 && std::abs(to.mNorth - northGu) <= 2) {
            frontM += LengthM(from, to);
        }
    }
    return frontM;
}

// A Lot's front along the south or north side of its Block, the longer of them, in metres.
double FrontM(const Layout& layout, const Lot& lot, const Rings& reach) {
    const LongSides sides = LongSidesOf(layout, lot.mBlock);
    return std::max(FrontAlongM(lot, reach, sides.mSouthGu),
                    FrontAlongM(lot, reach, sides.mNorthGu));
}

std::size_t Pairs(std::span<const SideDraw> draws) {
    return static_cast<std::size_t>(
        std::ranges::count(draws, DrawKind::SemiDetached, &SideDraw::mKind));
}

double SumM(std::span<const SideDraw> draws) {
    double sum = 0.0;
    for (const SideDraw& draw : draws) {
        sum += draw.mWidthM;
    }
    return sum;
}

} // namespace

// ---- How a side is divided

// Step 1: draws until they reach the side less 7 m, each a pair by its roll, else a single house
// within `vary`, and the first a small apartment building where the side has one.
TEST(VillageEdge, DrawsUntilTheSideLessSevenMetresIsReached) {
    for (std::uint64_t side = 0; side < 200; ++side) {
        SCOPED_TRACE(side);
        const HashPrefix prefix(kSeed, StreamId::LotRun, 0U, 0U, side);
        DrawValues values = kValues;
        if (side % 2 == 1) {
            values.mSmallApartmentBuildingM = 27.0;
        }
        const std::vector<SideDraw> draws = RollDraws(prefix, 125.0, values);
        ASSERT_FALSE(draws.empty());
        EXPECT_GE(SumM(draws), 125.0 - 7.0);
        EXPECT_LT(SumM(std::span(draws).first(draws.size() - 1)), 125.0 - 7.0);
        for (std::size_t d = 0; d < draws.size(); ++d) {
            const SideDraw& draw = draws[d];
            if (d == 0 && values.mSmallApartmentBuildingM.has_value()) {
                EXPECT_EQ(draw, (SideDraw{DrawKind::SmallApartmentBuilding, 27.0}));
                continue;
            }
            const bool pair =
                CityGrammar::Detail::ToUnitDouble(prefix.Hash(
                    d, static_cast<std::uint8_t>(CityGrammar::Detail::StripRoll::IsPair))) < 0.22;
            EXPECT_EQ(draw.mKind, pair ? DrawKind::SemiDetached : DrawKind::SingleHouse);
            if (pair) {
                EXPECT_EQ(draw.mWidthM, 20.0);
            } else {
                EXPECT_GE(draw.mWidthM, 18.0 * 0.87);
                EXPECT_LE(draw.mWidthM, 18.0 * 1.13);
            }
        }
    }
}

// A single house keeps its width when `semi_detached_share` changes.
TEST(VillageEdge, RollsTheSameWidthsOfSingleHousesWithAnotherShare) {
    const HashPrefix prefix(kSeed, StreamId::LotRun, 0U, 3U, 1U);
    DrawValues none = kValues;
    none.mSemiDetachedShare = 0.0;
    DrawValues half = kValues;
    half.mSemiDetachedShare = 50.0;
    const std::vector<SideDraw> singles = RollDraws(prefix, 400.0, none);
    const std::vector<SideDraw> mixed = RollDraws(prefix, 400.0, half);
    std::size_t compared = 0;
    for (std::size_t d = 0; d < std::min(singles.size(), mixed.size()); ++d) {
        if (mixed[d].mKind == DrawKind::SingleHouse) {
            EXPECT_EQ(mixed[d].mWidthM, singles[d].mWidthM) << d;
            ++compared;
        }
    }
    EXPECT_GT(compared, 5U);
    EXPECT_GT(Pairs(mixed), 3U);
}

// Step 2: while the draws are too long, the last becomes a single house of `width` if it is
// none, else it is taken away; one draw always stays.
TEST(VillageEdge, MakesTheLastDrawASingleHouseOrTakesItAwayWhileTheyAreTooLong) {
    using Draws = std::vector<SideDraw>;
    const SideDraw single{DrawKind::SingleHouse, 20.0};
    const SideDraw pair{DrawKind::SemiDetached, 20.0};
    // 50 / 60 is below 0.9; 50 / 58 too, after the pair became a house of 18 m; 50 / 40 isn't.
    Draws draws = {single, single, pair};
    ShortenDraws(draws, 50.0, kValues);
    EXPECT_EQ(draws, (Draws{single, single}));
    // 50 / 56 is below 0.9, 50 / 54 isn't.
    draws = {{DrawKind::SingleHouse, 18.0}, {DrawKind::SingleHouse, 18.0}, pair};
    ShortenDraws(draws, 50.0, kValues);
    EXPECT_EQ(draws, (Draws{{DrawKind::SingleHouse, 18.0},
                            {DrawKind::SingleHouse, 18.0},
                            {DrawKind::SingleHouse, 18.0}}));
    // 50 / 55 is 0.909: nothing changes.
    draws = {{DrawKind::SingleHouse, 17.5}, {DrawKind::SingleHouse, 17.5}, pair};
    const Draws kept = draws;
    ShortenDraws(draws, 50.0, kValues);
    EXPECT_EQ(draws, kept);
    // One draw stays, however long.
    draws = {pair};
    ShortenDraws(draws, 10.0, kValues);
    EXPECT_EQ(draws, (Draws{pair}));
}

// Step 3: the draws are scaled to fill the side exactly.
TEST(VillageEdge, ScalesTheDrawsToFillTheSide) {
    std::vector<SideDraw> draws = {{DrawKind::SmallApartmentBuilding, 27.0},
                                   {DrawKind::SingleHouse, 18.0},
                                   {DrawKind::SemiDetached, 20.0}};
    ScaleDraws(draws, 130.0);
    EXPECT_EQ(draws, (std::vector<SideDraw>{{DrawKind::SmallApartmentBuilding, 54.0},
                                            {DrawKind::SingleHouse, 36.0},
                                            {DrawKind::SemiDetached, 40.0}}));
}

// Step 4: a single house narrower than `vary` allows, 15.66 m, is taken away, the narrowest and
// first of them, and the rest scaled again, as long as more than one draw is left.
TEST(VillageEdge, TakesAwayTheNarrowestSingleHouseWhileOneIsTooNarrow) {
    using Draws = std::vector<SideDraw>;
    Draws draws = {{DrawKind::SemiDetached, 20.0},
                   {DrawKind::SingleHouse, 16.0},
                   {DrawKind::SingleHouse, 12.0}};
    DropNarrowSingleHouses(draws, 48.0, kValues);
    ASSERT_EQ(draws.size(), 2U);
    EXPECT_EQ(draws[0].mKind, DrawKind::SemiDetached);
    EXPECT_DOUBLE_EQ(draws[0].mWidthM, 48.0 * 20.0 / 36.0);
    EXPECT_DOUBLE_EQ(draws[1].mWidthM, 48.0 * 16.0 / 36.0);
    // Two as narrow: the first goes, and the one left stays, however narrow.
    draws = {{DrawKind::SingleHouse, 12.0}, {DrawKind::SingleHouse, 12.0}};
    DropNarrowSingleHouses(draws, 12.0, kValues);
    EXPECT_EQ(draws, (Draws{{DrawKind::SingleHouse, 12.0}}));
    // 15.66 m is wide enough.
    draws = {{DrawKind::SingleHouse, 18.0 * 0.87}, {DrawKind::SingleHouse, 18.0 * 0.87}};
    const Draws kept = draws;
    DropNarrowSingleHouses(draws, 2.0 * 18.0 * 0.87, kValues);
    EXPECT_EQ(draws, kept);
}

// Step 6: a side shorter than the narrowest single house gets no draws, and one as long gets one.
TEST(VillageEdge, GivesASideShorterThanTheNarrowestSingleHouseNoDraws) {
    const HashPrefix prefix(kSeed, StreamId::LotRun, 0U, 0U, 0U);
    EXPECT_TRUE(DivideSide(prefix, (18.0 * 0.87) - 0.01, kValues).empty());
    const std::vector<SideDraw> draws = DivideSide(prefix, 18.0 * 0.87, kValues);
    ASSERT_EQ(draws.size(), 1U);
    EXPECT_DOUBLE_EQ(draws[0].mWidthM, 18.0 * 0.87);
}

// Over 2,000 sides of 125 m, 22 % of the draws are pairs, before step 2.
TEST(VillageEdge, DrawsPairsForTwentyTwoPercentOfTheDraws) {
    std::size_t draws = 0;
    std::size_t pairs = 0;
    std::size_t lots = 0;
    std::size_t lotsOfPairs = 0;
    for (std::uint64_t seed = 0; seed < 1000; ++seed) {
        for (std::uint64_t side = 0; side < 2; ++side) {
            const HashPrefix prefix(seed, StreamId::LotRun, 0U, seed % 7, side);
            const std::vector<SideDraw> rolled = RollDraws(prefix, 125.0, kValues);
            draws += rolled.size();
            pairs += Pairs(rolled);
            const std::vector<SideDraw> divided = DivideSide(prefix, 125.0, kValues);
            lots += divided.size() + Pairs(divided);
            lotsOfPairs += 2 * Pairs(divided);
        }
    }
    const double share = static_cast<double>(pairs) / static_cast<double>(draws);
    EXPECT_NEAR(share, 0.22, 0.03);
    const double ofLots = static_cast<double>(lotsOfPairs) / static_cast<double>(lots);
    std::cout << std::format("{} draws, {:.1f} % pairs; in the end {} Lots, {:.1f} % of them in a "
                             "pair\n",
                             draws, 100.0 * share, lots, 100.0 * ofLots);
}

// No single house is narrower than 15.6 m, unless it is the only draw of its side.
TEST(VillageEdge, GivesNoSingleHouseLessThanItsNarrowestUnlessItIsAlone) {
    std::size_t sides = 0;
    for (std::uint64_t seed = 0; seed < 50; ++seed) {
        for (std::size_t step = 0; step < 50; ++step) {
            const double lengthM = 15.0 + (3.7 * static_cast<double>(step));
            const HashPrefix prefix(seed, StreamId::LotRun, 0U, 0U, 0U);
            const std::vector<SideDraw> draws = DivideSide(prefix, lengthM, kValues);
            if (draws.size() < 2) {
                continue;
            }
            ++sides;
            EXPECT_NEAR(SumM(draws), lengthM, 1e-9);
            for (const SideDraw& draw : draws) {
                if (draw.mKind == DrawKind::SingleHouse) {
                    EXPECT_GE(draw.mWidthM, 15.6) << seed << " " << lengthM;
                }
            }
        }
    }
    EXPECT_GT(sides, 2000U);
}

// Step 5: a pair needs 42 m of Block where the side opposite has Lots too, and 21 m where it has
// none; else it becomes one Lot for a single house.
TEST(VillageEdge, MakesAPairOnLandThatIsntDeepEnoughOneLot) {
    const std::optional<RuleFile> file = Contemporary();
    ASSERT_TRUE(file.has_value());
    const auto partnered = [&](Layout layout, std::uint64_t seed) {
        EXPECT_TRUE(Cut(layout, *file, nullptr, seed));
        ExpectNoMistake(layout);
        return static_cast<std::size_t>(std::ranges::count_if(
            layout.mLots, [](const Lot& lot) { return lot.mPartner.has_value(); }));
    };
    std::size_t deep = 0;
    std::size_t oneSide = 0;
    for (std::uint64_t seed = 1; seed <= 10; ++seed) {
        SCOPED_TRACE(seed);
        EXPECT_EQ(partnered(Rows(1, 1, std::nullopt, 41.5), seed), 0U);
        deep += partnered(Rows(1, 1, std::nullopt, 42.5), seed);
        EXPECT_EQ(partnered(StreetOnOneSide(kBlockLengthM, 20.5), seed), 0U);
        oneSide += partnered(StreetOnOneSide(kBlockLengthM, 21.5), seed);
    }
    // The same draws give pairs where the land is deep enough.
    EXPECT_GT(deep, 10U);
    EXPECT_GT(oneSide, 5U);
}

namespace {

// The `lots` of a side cut into pairs only, 20 m each, without small apartment buildings.
constexpr std::string_view kOnlyPairs =
    "technique = \"strips\"\nwidth = 18\ndepth = 28\nvary = 13\nsemi_detached = 10\n"
    "semi_detached_share = 100\nshort_side_depth = 0\nleftover = \"green\"";

// How many Lots with a partner lie at the street along the south of the only Block of `layout`,
// once cut by `file`.
std::size_t PartneredInTheSouth(Layout layout, const RuleFile& file) {
    EXPECT_EQ(layout.mBlocks.size(), 1U);
    EXPECT_TRUE(Cut(layout, file));
    const std::optional<Rings> reach = StreetReach(layout);
    EXPECT_TRUE(reach.has_value());
    const std::int64_t southGu = LongSidesOf(layout, 0).mSouthGu;
    return static_cast<std::size_t>(std::ranges::count_if(layout.mLots, [&](const Lot& lot) {
        return lot.mPartner.has_value() && FrontAlongM(lot, *reach, southGu) > 1.0;
    }));
}

} // namespace

// The Block is 34 m deep, enough for a pair unless the side opposite has Lots. That side starts
// `beyondM` beyond the point opposite the end of the first pair, 19.7 m along: within 1 m
// (kOppositeWithinM) it counts as opposite. The second pair always faces it.
TEST(VillageEdge, CountsASideWithinAMetreAsOpposite) {
    const std::optional<RuleFile> file = Contemporary(kOnlyPairs);
    ASSERT_TRUE(file.has_value());
    const auto partnered = [&file](double beyondM) {
        const Street south{.mCentreLine = {AtM(-20.0, 0.0), AtM(60.0, 0.0)},
                           .mHalfWidthGu = MetresToGu(kHalfWidthM)};
        const Street north{.mCentreLine = {AtM(19.7 + beyondM, 38.0), AtM(60.0, 38.0)},
                           .mHalfWidthGu = MetresToGu(kHalfWidthM)};
        return PartneredInTheSouth(VillageEdge(RectangleM(0.0, 0.0, 40.0, 38.0), {south, north}),
                                   *file);
    };
    EXPECT_EQ(partnered(0.9), 0U);
    EXPECT_EQ(partnered(1.1), 2U);
}

// A slit in the Block, over the first end of the first pair, ends `depthM` behind the front: only
// from more than 1 m on (kLeastDepthM) does the Block end there. The second pair is beside it.
TEST(VillageEdge, IgnoresWhereTheBlockEndsWithinAMetreOfTheFront) {
    const std::optional<RuleFile> file = Contemporary(kOnlyPairs);
    ASSERT_TRUE(file.has_value());
    const auto partnered = [&file](double depthM) {
        const double slitM = kHalfWidthM + depthM;
        const Ring outline = {AtM(0.0, 0.0),
                              AtM(40.0, 0.0),
                              AtM(40.0, 38.0),
                              AtM(0.0, 38.0),
                              AtM(0.0, slitM),
                              AtM(0.5, slitM),
                              AtM(0.5, kHalfWidthM + 0.5),
                              AtM(0.0, kHalfWidthM + 0.5)};
        return PartneredInTheSouth(
            VillageEdge(outline, {Street{.mCentreLine = {AtM(-20.0, 0.0), AtM(60.0, 0.0)},
                                         .mHalfWidthGu = MetresToGu(kHalfWidthM)}}),
            *file);
    };
    EXPECT_EQ(partnered(0.9), 4U);
    EXPECT_EQ(partnered(1.1), 2U);
}

namespace {

// A Block with a slanted end, the District of Rows made by hand: streets 8 m wide along its south
// and across both its ends, and one along its north that slants down to the west, so that the Block
// is 42 m deep at its east end and 10 m at its west end. Its west end is a short side and gets no
// Lots. Towards it, the Lots of both long sides grow too shallow for a house.
Layout SlantedEnd() {
    std::vector<Street> streets;
    for (const auto& [from, to] : std::array<std::pair<GridPoint, GridPoint>, 4>{{
             {AtM(0.0, 0.0), AtM(140.0, 0.0)},
             {AtM(0.0, 18.0), AtM(140.0, 50.0)},
             {AtM(140.0, 0.0), AtM(140.0, 50.0)},
             {AtM(0.0, 0.0), AtM(0.0, 18.0)},
         }}) {
        streets.push_back(
            Street{.mCentreLine = {from, to}, .mHalfWidthGu = MetresToGu(kHalfWidthM)});
    }
    return VillageEdge({AtM(0.0, 0.0), AtM(140.0, 0.0), AtM(140.0, 50.0), AtM(0.0, 18.0)},
                       std::move(streets));
}

// How deep `lot` is at the middle of its street front, where Placement puts its house, in metres:
// along `back` of the frame that Placement finds for it.
double DepthAtFrontMiddleM(const Layout& layout, const Lot& lot, const Rings& reach) {
    const LotFront front = FrontOfLot(lot, layout.mBlocks[lot.mBlock], reach);
    if (!front.mFrame.has_value()) {
        ADD_FAILURE() << "a Lot without a frame";
        return 0.0;
    }
    return DepthAtM(*front.mFrame, lot.mArea.front(), RulesAcrossM(lot, front).MiddleM());
}

// The shallowest house of the village edge, its `least_depth`: 3.5 m behind the street, 9 m deep,
// and 3 m behind it.
constexpr double kShallowestHouseM = 3.5 + 9.0 + 3.0;

} // namespace

// At the slanted end of a Block, the draws cut Lots too shallow for a house where it would stand.
// Before #299 they stayed Lots without a house. Now the land of each goes to a neighbour, and with
// `leftover = "green"` it stays green, which shows that there were such Lots.
TEST(VillageEdge, LeavesNoLotTooShallowForAHouseAtTheSlantedEndOfABlock) {
    const std::optional<RuleFile> join = Contemporary();
    const std::optional<RuleFile> green = Contemporary(
        "technique = \"strips\"\nwidth = 18\ndepth = 28\nvary = 13\nsemi_detached = 10\n"
        "semi_detached_share = 22\nsmall_apartment_building = 27\nleast_depth = 15.5\n"
        "short_side_depth = 0\nleftover = \"green\"");
    ASSERT_TRUE(join.has_value());
    ASSERT_TRUE(green.has_value());
    std::size_t lots = 0;
    double greenSquareM = 0.0;
    for (std::uint64_t seed = 1; seed <= 10; ++seed) {
        SCOPED_TRACE(seed);
        for (const RuleFile* file : {&*join, &*green}) {
            Layout layout = SlantedEnd();
            ASSERT_EQ(layout.mBlocks.size(), 1U);
            ASSERT_TRUE(Cut(layout, *file, nullptr, seed));
            ExpectNoMistake(layout);
            EXPECT_EQ(LotsTileTheirBlocks(layout), 1U);
            const std::optional<Rings> reach = StreetReach(layout);
            ASSERT_TRUE(reach.has_value());
            for (const Lot& lot : layout.mLots) {
                EXPECT_GE(DepthAtFrontMiddleM(layout, lot, *reach), kShallowestHouseM);
                ++lots;
            }
            if (file == &*green) {
                for (const OpenLand& open : layout.mOpenLand) {
                    greenSquareM += AreaSquareM(open.mArea);
                }
            }
        }
    }
    EXPECT_GE(lots, 2U * 10U * 3U);
    EXPECT_GT(greenSquareM, 100.0);
}

// A Block with its street on one side, as deep all along as the Lots of its draws: less deep than
// `least_depth`, every Lot is too shallow for a house, and with `leftover = "green"` none stays. A
// little deeper, they stay, and so does every Lot without `least_depth`.
TEST(VillageEdge, TakesOutTheLotsOfABlockLessDeepThanTheLeastDepth) {
    const auto lots = [](std::string_view leastDepth, double depthM) {
        const std::optional<RuleFile> file = Contemporary(std::format(
            "technique = \"strips\"\nwidth = 18\ndepth = 28\nvary = 13\nsemi_detached = 10\n"
            "semi_detached_share = 22\n{}short_side_depth = 0\nleftover = \"green\"",
            leastDepth));
        Layout layout = StreetOnOneSide(kBlockLengthM, depthM);
        if (!file.has_value() || !Cut(layout, *file)) {
            ADD_FAILURE() << "the Block isn't cut";
            return std::size_t{0};
        }
        ExpectNoMistake(layout);
        return layout.mLots.size();
    };
    EXPECT_EQ(lots("least_depth = 15.5\n", 15.4), 0U);
    EXPECT_GE(lots("least_depth = 15.5\n", 15.6), 5U);
    EXPECT_EQ(lots("least_depth = 12\n", 11.9), 0U);
    EXPECT_GE(lots("least_depth = 12\n", 12.1), 5U);
    EXPECT_GE(lots("", 11.9), 5U);
}

// A Block 28 m deep with streets all round is too thin for Lots on both long sides: each would be
// 14 m deep, less than `least_depth`, so before #360 all of them went and the Block stayed green.
// Now the Lots of one side take it all, each deep enough for a house. 40 m deep, both sides keep
// theirs.
TEST(VillageEdge, CutsLotsOnOneSideOfABlockTooThinForTwo) {
    const std::optional<RuleFile> file = Contemporary();
    ASSERT_TRUE(file.has_value());
    // How many Lots face east, along the south side, and west, along the north side.
    const auto facing = [&](double depthM, std::uint64_t seed) {
        Layout layout = Rows(1, 1, std::nullopt, depthM);
        EXPECT_EQ(layout.mBlocks.size(), 1U);
        EXPECT_TRUE(Cut(layout, *file, nullptr, seed));
        ExpectNoMistake(layout);
        EXPECT_EQ(LotsTileTheirBlocks(layout), 1U);
        EXPECT_TRUE(layout.mOpenLand.empty());
        const std::optional<Rings> reach = StreetReach(layout);
        EXPECT_TRUE(reach.has_value());
        std::pair<std::size_t, std::size_t> count;
        for (const Lot& lot : layout.mLots) {
            if (reach.has_value()) {
                EXPECT_GE(DepthAtFrontMiddleM(layout, lot, *reach), kShallowestHouseM);
            }
            EXPECT_TRUE(lot.mDraw.has_value());
            if (lot.mDraw.has_value()) {
                ++(lot.mDraw->mFacing.mEast > 0 ? count.first : count.second);
            }
        }
        return count;
    };
    for (std::uint64_t seed = 1; seed <= 10; ++seed) {
        SCOPED_TRACE(seed);
        const auto [east, west] = facing(28.0, seed);
        EXPECT_GE(east + west, 5U);
        EXPECT_TRUE(east == 0 || west == 0);
        const auto [eastOfDeeper, westOfDeeper] = facing(40.0, seed);
        EXPECT_GE(eastOfDeeper, 5U);
        EXPECT_GE(westOfDeeper, 5U);
    }
}

// A Block 40 m deep with its street on one side, as a field row beside the fields may be: its
// Lots reach to its back, twice their `depth` at most, and leave no land over, not even with
// `leftover = "green"`. Before #360 they stopped at 28 m, and the strip behind them went whole to
// one of them. 60 m deep, they stop at 56 m.
TEST(VillageEdge, CutsLotsThatReachTheBackOfABlockWithItsStreetOnOneSide) {
    const std::optional<RuleFile> green = Contemporary(
        "technique = \"strips\"\nwidth = 18\ndepth = 28\nvary = 13\nsemi_detached = 10\n"
        "semi_detached_share = 22\nsmall_apartment_building = 27\nleast_depth = 15.5\n"
        "short_side_depth = 0\nleftover = \"green\"");
    ASSERT_TRUE(green.has_value());
    const auto deepestM = [](const Layout& layout) {
        double northM = 0.0;
        for (const Lot& lot : layout.mLots) {
            for (const GridPoint& point : lot.mArea.front()) {
                northM = std::max(northM, GuToMetres(point.mNorth));
            }
        }
        return northM - kHalfWidthM;
    };
    Layout field = StreetOnOneSide(kBlockLengthM, 40.0);
    ASSERT_TRUE(Cut(field, *green));
    ExpectNoMistake(field);
    EXPECT_GE(field.mLots.size(), 5U);
    EXPECT_TRUE(field.mOpenLand.empty());
    EXPECT_NEAR(deepestM(field), 40.0, kSlackM);
    Layout deeper = StreetOnOneSide(kBlockLengthM, 60.0);
    ASSERT_TRUE(Cut(deeper, *green));
    ExpectNoMistake(deeper);
    EXPECT_FALSE(deeper.mOpenLand.empty());
    EXPECT_NEAR(deepestM(deeper), CityGrammar::Detail::kDrawDepthFactor * 28.0, kSlackM);
}

// The Lots at the ends of a row reach round to the streets across the ends of the Block, but a Lot
// cut by a draw has no `lot.corner`: it keeps to the street of its side. The same Lot without its
// draw is a corner Lot.
TEST(VillageEdge, CutsLotsThatAreNoCornerLotsAtTheEndsOfARow) {
    const std::optional<RuleFile> file = Contemporary();
    ASSERT_TRUE(file.has_value());
    Layout layout = Rows(1, 1);
    ASSERT_TRUE(Cut(layout, *file));
    const std::optional<Rings> reach = StreetReach(layout);
    ASSERT_TRUE(reach.has_value());
    std::size_t atEnds = 0;
    for (const Lot& lot : layout.mLots) {
        const LotFront front = FrontOfLot(lot, layout.mBlocks[lot.mBlock], *reach);
        EXPECT_FALSE(front.mCorner.has_value());
        EXPECT_EQ(front.mFront, front.mStreets);
        Lot undrawn = lot;
        undrawn.mDraw.reset();
        if (FrontOfLot(undrawn, layout.mBlocks[lot.mBlock], *reach).mCorner.has_value()) {
            ++atEnds;
        }
    }
    // The first and last Lot of each long side.
    EXPECT_EQ(atEnds, 4U);
}

// A Block 40 m long, 24 m deep at its west end and 32 m at its east end, cut into two pairs. The
// westernmost Lot, the first, is 25 m deep in its middle, less than its `least_depth`: its land
// goes to its partner, which is then cut for a single house and a Pair by itself, 20 m wide and
// 26 m deep in its middle. The other pair stays, though its Lots have other numbers now.
TEST(VillageEdge, CutsTheLotForASingleHouseWhosePartnerIsTooShallow) {
    const auto cut = [](std::string_view leastDepth) {
        const std::optional<RuleFile> file =
            Contemporary(std::format("{}\n{}", kOnlyPairs, leastDepth));
        Layout layout = VillageEdge({AtM(0.0, 0.0), AtM(40.0, 0.0), AtM(40.0, kHalfWidthM + 32.0),
                                     AtM(0.0, kHalfWidthM + 24.0)},
                                    {Street{.mCentreLine = {AtM(-20.0, 0.0), AtM(60.0, 0.0)},
                                            .mHalfWidthGu = MetresToGu(kHalfWidthM)}});
        if (!file.has_value() || !Cut(layout, *file)) {
            ADD_FAILURE() << "the Block isn't cut";
        }
        ExpectNoMistake(layout);
        return layout;
    };
    const auto widthM = [](const Lot& lot) {
        const auto [west, east] = std::ranges::minmax(lot.mArea.front(), {}, &GridPoint::mEast);
        return GuToMetres(east.mEast - west.mEast);
    };
    const Layout pairs = cut("");
    ASSERT_EQ(pairs.mLots.size(), 4U);
    for (const Lot& lot : pairs.mLots) {
        EXPECT_TRUE(lot.mPartner.has_value());
        ASSERT_TRUE(lot.mDraw.has_value());
        EXPECT_EQ(lot.mDraw->mCutFor, DrawKind::SemiDetached);
        EXPECT_NEAR(widthM(lot), 10.0, kSlackM);
    }
    const Layout split = cut("least_depth = 25.5");
    ASSERT_EQ(split.mLots.size(), 3U);
    const Lot& single = split.mLots[0];
    EXPECT_FALSE(single.mPartner.has_value());
    ASSERT_TRUE(single.mDraw.has_value());
    EXPECT_EQ(single.mDraw->mCutFor, DrawKind::SingleHouse);
    EXPECT_NEAR(widthM(single), 20.0, kSlackM);
    for (const std::uint32_t lot : {1U, 2U}) {
        SCOPED_TRACE(lot);
        EXPECT_EQ(split.mLots[lot].mPartner, 3U - lot);
        ASSERT_TRUE(split.mLots[lot].mDraw.has_value());
        EXPECT_EQ(split.mLots[lot].mDraw->mCutFor, DrawKind::SemiDetached);
        EXPECT_EQ(split.mLots[lot].mArea, pairs.mLots[lot + 1].mArea);
    }
}

// ---- Blocks and Districts

// Blocks of 125 x 56 m with streets all round: Lots only on the long sides, which they fill, and
// the whole Block covered without leftover.
TEST(VillageEdge, FillsTheLongSidesOfRectangularBlocksAndLeavesNoLeftover) {
    const std::optional<RuleFile> file = Contemporary();
    ASSERT_TRUE(file.has_value());
    std::size_t sides = 0;
    for (std::uint64_t seed = 1; seed <= 25; ++seed) {
        SCOPED_TRACE(seed);
        Layout layout = Rows(2, 2);
        ASSERT_EQ(layout.mBlocks.size(), 4U);
        ASSERT_TRUE(Cut(layout, *file, nullptr, seed));
        ExpectNoMistake(layout);
        EXPECT_EQ(LotsTileTheirBlocks(layout), 4U);
        EXPECT_TRUE(layout.mOpenLand.empty());
        const std::optional<Rings> reach = StreetReach(layout);
        ASSERT_TRUE(reach.has_value());
        for (std::uint32_t block = 0; block < 4; ++block) {
            const LongSides sidesOfBlock = LongSidesOf(layout, block);
            for (const std::int64_t northGu : {sidesOfBlock.mSouthGu, sidesOfBlock.mNorthGu}) {
                double frontM = 0.0;
                std::size_t lots = 0;
                for (const Lot& lot : layout.mLots) {
                    const double alongM =
                        lot.mBlock == block ? FrontAlongM(lot, *reach, northGu) : 0.0;
                    if (alongM > kSlackM) {
                        frontM += alongM;
                        ++lots;
                    }
                }
                EXPECT_GT(lots, 0U);
                EXPECT_NEAR(frontM, kBlockLengthM, GuToMetres(static_cast<std::int64_t>(lots)));
                ++sides;
            }
        }
        // Every Lot lies on a long side.
        for (const Lot& lot : layout.mLots) {
            EXPECT_GT(FrontM(layout, lot, *reach), 9.0);
        }
    }
    EXPECT_EQ(sides, 25U * 8U);
}

// A pair has two Lots of equal width that are each other's partner, no other Lot has one, and no
// single house is narrower than 15.6 m.
TEST(VillageEdge, GivesPairsTwoEqualLotsAndSingleHousesTheirWidth) {
    const std::optional<RuleFile> file = Contemporary();
    ASSERT_TRUE(file.has_value());
    std::size_t pairs = 0;
    std::size_t singles = 0;
    std::size_t wide = 0;
    for (std::uint64_t seed = 1; seed <= 20; ++seed) {
        SCOPED_TRACE(seed);
        Layout layout = Rows(2, 2);
        ASSERT_TRUE(Cut(layout, *file, nullptr, seed));
        const std::optional<Rings> reach = StreetReach(layout);
        ASSERT_TRUE(reach.has_value());
        for (std::size_t index = 0; index < layout.mLots.size(); ++index) {
            const Lot& lot = layout.mLots[index];
            const double frontM = FrontM(layout, lot, *reach);
            if (lot.mPartner.has_value()) {
                const Lot& partner = layout.mLots.at(*lot.mPartner);
                ASSERT_TRUE(partner.mPartner.has_value());
                EXPECT_EQ(*partner.mPartner, index);
                EXPECT_NEAR(frontM, FrontM(layout, partner, *reach), 2.0 * kSlackM);
                EXPECT_LT(frontM, 13.0);
                ++pairs;
            } else if (frontM > 24.0) {
                ++wide;
            } else {
                EXPECT_GE(frontM, 15.6);
                ++singles;
            }
        }
    }
    EXPECT_GT(pairs, 50U);
    EXPECT_GT(singles, 200U);
    // Two small apartment buildings in each District.
    EXPECT_EQ(wide, 20U * 2U);
}

// Each Lot keeps what its draw gave it: the two Lots of a pair were cut for semi-detached houses,
// the Lots more than 24 m along a long side for small apartment buildings, and the others for
// single houses. Its front faces along the long side it was cut from, east on the south side and
// west on the north side, also at the end of a row, where it reaches to the side street (#233).
TEST(VillageEdge, KeepsWhatEachLotWasCutForAndTheWayItsFrontFaces) {
    const std::optional<RuleFile> file = Contemporary();
    ASSERT_TRUE(file.has_value());
    std::array<std::size_t, 3> cutFor = {};
    std::size_t atEnds = 0;
    for (std::uint64_t seed = 1; seed <= 20; ++seed) {
        SCOPED_TRACE(seed);
        Layout layout = Rows(2, 2);
        ASSERT_TRUE(Cut(layout, *file, nullptr, seed));
        const std::optional<Rings> reach = StreetReach(layout);
        ASSERT_TRUE(reach.has_value());
        for (const Lot& lot : layout.mLots) {
            ASSERT_TRUE(lot.mDraw.has_value());
            const DrawKind kind = lot.mDraw->mCutFor;
            ++cutFor.at(static_cast<std::size_t>(kind));
            if (lot.mPartner.has_value()) {
                EXPECT_EQ(kind, DrawKind::SemiDetached);
            } else if (FrontM(layout, lot, *reach) > 24.0) {
                EXPECT_EQ(kind, DrawKind::SmallApartmentBuilding);
            } else {
                EXPECT_EQ(kind, DrawKind::SingleHouse);
            }
            const GridPoint front = lot.mDraw->mFacing;
            EXPECT_EQ(front.mNorth, 0);
            const LongSides sides = LongSidesOf(layout, lot.mBlock);
            const GridPoint middle = *CityGrammar::Detail::Centroid(lot.mArea);
            const bool south = 2 * middle.mNorth < sides.mSouthGu + sides.mNorthGu;
            EXPECT_EQ(front.mEast > 0, south);
            EXPECT_NE(front.mEast, 0);
            // A Lot at the end of a row has an edge at the side street too.
            atEnds += EdgesAtStreet(lot.mArea.front(), *reach).size() > 1 ? 1U : 0U;
        }
    }
    EXPECT_GT(cutFor[static_cast<std::size_t>(DrawKind::SingleHouse)], 200U);
    EXPECT_GT(cutFor[static_cast<std::size_t>(DrawKind::SemiDetached)], 100U);
    EXPECT_EQ(cutFor[static_cast<std::size_t>(DrawKind::SmallApartmentBuilding)], 20U * 2U);
    EXPECT_GE(atEnds, 20U * 4U * 4U);
}

// No other technique keeps a draw.
TEST(VillageEdge, GivesALotCutOtherwiseNoDraw) {
    const std::optional<RuleFile> file = Contemporary();
    ASSERT_TRUE(file.has_value());
    std::size_t lots = 0;
    for (const std::string_view kind : {"apartments", "inner_city"}) {
        SCOPED_TRACE(kind);
        Layout layout = BentNet::District(kContemporary, kind, 5);
        ASSERT_TRUE(Cut(layout, *file));
        for (const Lot& lot : layout.mLots) {
            EXPECT_FALSE(lot.mDraw.has_value());
            ++lots;
        }
    }
    EXPECT_GT(lots, 20U);
}

// The two small apartment buildings stand on the sides nearest an older District, else nearest
// the Centre, on Lots more than 24 m wide.
TEST(VillageEdge, PutsSmallApartmentBuildingsNearestTheOlderDistrictOrTheCentre) {
    const std::optional<RuleFile> file = Contemporary();
    ASSERT_TRUE(file.has_value());
    const double stepNorthM = kBlockDepthM + (2.0 * kHalfWidthM);
    // Beside the bottom row on its west, and the Centre north-east of the top right Block.
    const Ring older = RectangleM(-150.0, 0.0, 0.0, stepNorthM);
    for (const bool withOlder : {true, false}) {
        for (std::uint64_t seed = 1; seed <= 10; ++seed) {
            SCOPED_TRACE(std::format("{} {}", withOlder, seed));
            Layout layout = Rows(2, 3, withOlder ? std::optional<Ring>(older) : std::nullopt);
            layout.mCentre = AtM(600.0, 600.0);
            ASSERT_TRUE(Cut(layout, *file, nullptr, seed));
            ExpectNoMistake(layout);
            const std::optional<Rings> reach = StreetReach(layout);
            ASSERT_TRUE(reach.has_value());
            std::vector<GridPoint> wide;
            std::size_t onSouthSide = 0;
            for (const Lot& lot : layout.mLots) {
                if (FrontM(layout, lot, *reach) > 24.0) {
                    wide.push_back(*CityGrammar::Detail::Centroid(lot.mArea));
                    const LongSides sides = LongSidesOf(layout, lot.mBlock);
                    onSouthSide +=
                        2 * wide.back().mNorth < sides.mSouthGu + sides.mNorthGu ? 1U : 0U;
                }
            }
            ASSERT_EQ(wide.size(), 2U);
            // Both long sides of the nearest Block are nearer than any side of another.
            EXPECT_EQ(onSouthSide, 1U);
            for (const GridPoint& middle : wide) {
                // On the Block at the bottom left, or the one at the top right. The south side runs
                // east and the north side west, so each starts at another end.
                const double eastM = GuToMetres(middle.mEast);
                const double northM = GuToMetres(middle.mNorth);
                if (withOlder) {
                    EXPECT_LT(eastM, kBlockLengthM + kHalfWidthM);
                    EXPECT_LT(northM, stepNorthM);
                } else {
                    EXPECT_GT(eastM, kBlockLengthM + kHalfWidthM);
                    EXPECT_GT(northM, 2.0 * stepNorthM);
                }
            }
        }
    }
}

// Of two sides as near, the first in Block order gets the small apartment building: three Blocks
// in a row, the Centre far south of the middle one, whose south side is nearest, and the south
// sides of the two others as near as each other.
TEST(VillageEdge, PutsASmallApartmentBuildingOnTheFirstOfTwoSidesAsNear) {
    const std::optional<RuleFile> file = Contemporary();
    ASSERT_TRUE(file.has_value());
    const double stepEastM = kBlockLengthM + (2.0 * kHalfWidthM);
    for (std::uint64_t seed = 1; seed <= 5; ++seed) {
        SCOPED_TRACE(seed);
        Layout layout = Rows(3, 1);
        ASSERT_EQ(layout.mBlocks.size(), 3U);
        layout.mCentre = AtM(1.5 * stepEastM, -1000.0);
        // The Blocks by their place from west to east.
        std::array<std::uint32_t, 3> fromWest = {0, 1, 2};
        std::ranges::sort(fromWest, {}, [&layout](std::uint32_t block) {
            return std::ranges::min(layout.mBlocks[block].mArea.front(), {}, &GridPoint::mEast)
                .mEast;
        });
        const std::uint32_t firstOfTwo = std::min(fromWest[0], fromWest[2]);
        ASSERT_TRUE(Cut(layout, *file, nullptr, seed));
        const std::optional<Rings> reach = StreetReach(layout);
        ASSERT_TRUE(reach.has_value());
        std::vector<std::uint32_t> blocks;
        for (const Lot& lot : layout.mLots) {
            if (FrontM(layout, lot, *reach) > 24.0) {
                blocks.push_back(lot.mBlock);
                const LongSides sides = LongSidesOf(layout, lot.mBlock);
                // On the south side.
                EXPECT_GT(FrontAlongM(lot, *reach, sides.mSouthGu), 24.0);
            }
        }
        std::ranges::sort(blocks);
        EXPECT_EQ(blocks, (std::vector<std::uint32_t>{std::min(fromWest[1], firstOfTwo),
                                                      std::max(fromWest[1], firstOfTwo)}));
    }
}

TEST(VillageEdge, CutsNetsOneToTenWithoutAMistake) {
    const std::optional<RuleFile> file = Contemporary();
    ASSERT_TRUE(file.has_value());
    std::size_t lots = 0;
    for (std::uint64_t net = 1; net <= 10; ++net) {
        SCOPED_TRACE(net);
        Layout layout = Bent(net);
        ASSERT_TRUE(Cut(layout, *file));
        ExpectNoMistake(layout);
        EXPECT_EQ(LotsTileTheirBlocks(layout), layout.mBlocks.size());
        lots += layout.mLots.size();
    }
    EXPECT_GT(lots, 500U);
}

// #234: on net 166, a Lot of a pair lost a strip across its middle to the Lot round the corner, and
// kept the back, away from the street, with 6 of these 20 seeds. LotsTest.cpp has the same made by
// hand.
TEST(VillageEdge, CutsNet166WithSeeds170To189WithoutAMistake) {
    const std::optional<RuleFile> file = Contemporary();
    ASSERT_TRUE(file.has_value());
    ThreadPool pool(8);
    std::size_t lots = 0;
    for (std::uint64_t seed = 170; seed < 190; ++seed) {
        SCOPED_TRACE(seed);
        Layout layout = Bent(166);
        ASSERT_TRUE(Cut(layout, *file, &pool, seed));
        ExpectNoMistake(layout);
        lots += layout.mLots.size();
    }
    EXPECT_GT(lots, 20U * 50U);
}

TEST(VillageEdge, GivesTheSameLayoutWithOneAndEightThreads) {
    const std::optional<RuleFile> file = Contemporary();
    ASSERT_TRUE(file.has_value());
    ThreadPool one(1);
    ThreadPool eight(8);
    for (std::uint64_t net : {3U, 5U, 8U}) {
        SCOPED_TRACE(net);
        Layout expected = Bent(net);
        ASSERT_TRUE(Cut(expected, *file, &one));
        Layout layout = Bent(net);
        ASSERT_TRUE(Cut(layout, *file, &eight));
        EXPECT_EQ(layout, expected);
        EXPECT_EQ(HashLayout(layout), HashLayout(expected));
        EXPECT_FALSE(layout.mLots.empty());
    }
    Layout expected = Rows(3, 3);
    ASSERT_TRUE(Cut(expected, *file, &one));
    Layout layout = Rows(3, 3);
    ASSERT_TRUE(Cut(layout, *file, &eight));
    EXPECT_EQ(layout, expected);
}

// With small apartment buildings there are two rounds of tasks, one for each of the 4 Blocks. When
// the host stops the work in either, nothing changes, and after the first no second one starts.
TEST(VillageEdge, StopsInBothRoundsOfTasksAndChangesNothing) {
    const std::optional<RuleFile> file = Contemporary();
    ASSERT_TRUE(file.has_value());
    const Layout before = Rows(2, 2);
    ASSERT_EQ(before.mBlocks.size(), 4U);
    for (std::size_t stopAt = 0; stopAt <= 8; ++stopAt) {
        SCOPED_TRACE(stopAt);
        std::atomic<bool> stop = false;
        StoppingExecutor executor(stop, stopAt);
        Layout layout = before;
        const Result<void> added =
            AddLots(layout, 0, *file, kSeed, Facts(), &executor, nullptr, &stop);
        EXPECT_EQ(executor.Tasks(), stopAt < 4 ? 4U : 8U);
        if (stopAt == 8) {
            // Past the last task, nothing stops it.
            EXPECT_TRUE(added.has_value());
            EXPECT_FALSE(layout.mLots.empty());
            continue;
        }
        ASSERT_FALSE(added.has_value());
        EXPECT_EQ(added.error().mCode, ErrorCode::Stopped);
        EXPECT_EQ(layout, before);
    }
}

// The Layouts of `whole_block` stay those from before the village edge was built. The Layouts of
// `nearest_front` and of `strips` for the Gründerzeit are pinned in LotsTest.cpp and
// StripsTest.cpp.
TEST(VillageEdge, LeavesTheLayoutsOfWholeBlockAsTheyWere) {
    const std::optional<RuleFile> file = Contemporary();
    ASSERT_TRUE(file.has_value());
    const std::array<std::uint64_t, 2> hashes = {0x1aaf4486874522b7U, 0x1303b32c26643b00U};
    const std::array<std::string_view, 2> kinds = {"apartments", "inner_city"};
    for (std::size_t kind = 0; kind < kinds.size(); ++kind) {
        SCOPED_TRACE(kinds[kind]);
        Layout layout = BentNet::District(kContemporary, kinds[kind], 5);
        ASSERT_TRUE(Cut(layout, *file));
        EXPECT_EQ(HashLayout(layout), hashes[kind]) << std::format("{:#018x}", HashLayout(layout));
    }
}

TEST(VillageEdge, ReturnsAMistakeForValuesThatDontGoTogether) {
    const std::string common = "technique = \"strips\"\nwidth = 18\ndepth = 28\n";
    const std::array<std::pair<std::string, std::string_view>, 11> cases = {{
        {common + "semi_detached = 10\nleftover = \"join\"",
         "have one of semi_detached and semi_detached_share, but each needs the other"},
        {common + "semi_detached_share = 22\nleftover = \"join\"",
         "have one of semi_detached and semi_detached_share, but each needs the other"},
        {common + "semi_detached = 10\nsemi_detached_share = 22\nrun = 2\nleftover = \"join\"",
         "have run, which can't go with semi_detached"},
        {common +
             "semi_detached = 10\nsemi_detached_share = 22\ncorner_width = 20\nleftover = \"join\"",
         "have corner_width, which can't go with semi_detached"},
        {common + "small_apartment_building = 27\nleftover = \"join\"",
         "have small_apartment_building, which needs semi_detached"},
        {common + "least_depth = 15.5\nleftover = \"join\"",
         "have least_depth, which needs semi_detached"},
        {common + "semi_detached = 10\nsemi_detached_share = 22\nleast_depth = 0\n"
                  "leftover = \"join\"",
         "The least_depth of the lots of the District Kind village_edge gives no length above 0"},
        {common + "semi_detached = 10\nsemi_detached_share = 101\nleftover = \"join\"",
         "The semi_detached_share of the lots of the District Kind village_edge gives no "
         "percentage from 0 to 100"},
        {common + "semi_detached = 0\nsemi_detached_share = 22\nleftover = \"join\"",
         "The semi_detached of the lots of the District Kind village_edge gives no length above "
         "0"},
        {common + "semi_detached = 10\nsemi_detached_share = [ { chance = 50, do = 22 }, "
                  "{ do = 30 } ]\nleftover = \"join\"",
         "The semi_detached_share of the lots of the District Kind village_edge has a chance"},
        {common + "semi_detached = 10\nsemi_detached_share = 22\nleftover = \"cut\"",
         "leftover = \"cut\", which isn't built"},
    }};
    for (const auto& [lots, words] : cases) {
        SCOPED_TRACE(lots);
        const std::optional<RuleFile> file = Contemporary(lots);
        ASSERT_TRUE(file.has_value());
        Layout layout = Rows(1, 1);
        const Layout before = layout;
        const Result<void> added = AddLots(layout, 0, *file, kSeed, Facts(), nullptr);
        ASSERT_FALSE(added.has_value());
        EXPECT_EQ(added.error().mCode, ErrorCode::OutOfRange);
        EXPECT_NE(added.error().mMessage.find(words), std::string::npos) << added.error().mMessage;
        EXPECT_EQ(layout, before);
    }
}

// ---- leftover = "join"

namespace {

// Whether `area` is one connected area whose rings don't meet themselves.
bool IsOneSimpleArea(const Rings& area) {
    const std::optional<std::vector<Rings>> pieces =
        BooleanAreas(BooleanOperation::Union, area, Rings{});
    return pieces.has_value() && pieces->size() == 1 &&
           std::ranges::none_of(area, [](const Ring& ring) {
               return ring.size() < 3 || FindDefect(ring).has_value();
           });
}

// A rectangle whose west edge lies kRoundingGu east of `westM`, as the leftover keeps that gap
// from the Lots.
Ring Apart(double westM, double southM, double eastM, double northM) {
    Ring ring = RectangleM(westM, southM, eastM, northM);
    ring[0].mEast += CityGrammar::Detail::kRoundingGu;
    ring[3].mEast += CityGrammar::Detail::kRoundingGu;
    return ring;
}

} // namespace

TEST(VillageEdge, JoinsAPieceToItsOneNeighbour) {
    const Rings block = {RectangleM(0.0, 0.0, 30.0, 10.0)};
    std::vector<Rings> lots = {{RectangleM(0.0, 0.0, 20.0, 10.0)}};
    std::vector<Rings> leftover = {{Apart(20.0, 0.0, 30.0, 10.0)}};
    ASSERT_TRUE(JoinLeftover(lots, leftover, block));
    EXPECT_TRUE(leftover.empty());
    EXPECT_EQ(lots[0], block);
}

TEST(VillageEdge, JoinsAPieceToTheNeighbourWithTheLongestEdgeOrTheFirst) {
    const Rings block = {RectangleM(0.0, 0.0, 30.0, 20.0)};
    // The piece shares 10 m with the Lot west of it and 20 m with the one south of it.
    std::vector<Rings> lots = {{RectangleM(0.0, 0.0, 10.0, 20.0)},
                               {RectangleM(10.0, 0.0, 30.0, 10.0)}};
    std::vector<Rings> leftover = {{Apart(10.0, 10.0, 30.0, 20.0)}};
    // The gap to the Lot south of it.
    for (GridPoint& point : leftover[0][0]) {
        point.mNorth += point.mNorth == MetresToGu(10.0) ? CityGrammar::Detail::kRoundingGu : 0;
    }
    ASSERT_TRUE(JoinLeftover(lots, leftover, block));
    EXPECT_TRUE(leftover.empty());
    EXPECT_EQ(lots[0], (Rings{RectangleM(0.0, 0.0, 10.0, 20.0)}));
    EXPECT_EQ(lots[1], (Rings{RectangleM(10.0, 0.0, 30.0, 20.0)}));
    // As long an edge with each: the first Lot takes it.
    lots = {{RectangleM(0.0, 0.0, 10.0, 20.0)}, {RectangleM(10.0, 0.0, 20.0, 10.0)}};
    leftover = {{Apart(10.0, 10.0, 20.0, 20.0)}};
    for (GridPoint& point : leftover[0][0]) {
        point.mNorth += point.mNorth == MetresToGu(10.0) ? CityGrammar::Detail::kRoundingGu : 0;
    }
    const Rings block2 = {RectangleM(0.0, 0.0, 20.0, 20.0)};
    ASSERT_TRUE(JoinLeftover(lots, leftover, block2));
    EXPECT_TRUE(leftover.empty());
    EXPECT_TRUE(IsOneSimpleArea(lots[0]));
    EXPECT_NEAR(AreaSquareM(lots[0]), 300.0, 0.1);
    EXPECT_EQ(lots[1], (Rings{RectangleM(10.0, 0.0, 20.0, 10.0)}));
}

// With `takes`, a Lot that it turns down is passed over for the one with the next longest edge,
// and a piece that every Lot turns down stays green.
TEST(VillageEdge, JoinsAPieceOnlyToALotThatTakesIt) {
    const Rings block = {RectangleM(0.0, 0.0, 30.0, 20.0)};
    const auto setUp = [](std::vector<Rings>& lots, std::vector<Rings>& leftover) {
        // As above: 10 m with the Lot west of the piece, 20 m with the one south of it.
        lots = {{RectangleM(0.0, 0.0, 10.0, 20.0)}, {RectangleM(10.0, 0.0, 30.0, 10.0)}};
        leftover = {{Apart(10.0, 10.0, 30.0, 20.0)}};
        for (GridPoint& point : leftover[0][0]) {
            point.mNorth += point.mNorth == MetresToGu(10.0) ? CityGrammar::Detail::kRoundingGu : 0;
        }
    };
    std::vector<Rings> lots;
    std::vector<Rings> leftover;
    setUp(lots, leftover);
    std::vector<std::size_t> asked;
    ASSERT_TRUE(JoinLeftover(lots, leftover, block, [&asked](std::size_t lot, const Rings& area) {
        asked.push_back(lot);
        EXPECT_NEAR(AreaSquareM(area), 400.0, 0.1);
        return lot == 0;
    }));
    EXPECT_EQ(asked, (std::vector<std::size_t>{1, 0}));
    EXPECT_TRUE(leftover.empty());
    EXPECT_NEAR(AreaSquareM(lots[0]), 400.0, 0.1);
    EXPECT_EQ(lots[1], (Rings{RectangleM(10.0, 0.0, 30.0, 10.0)}));
    setUp(lots, leftover);
    ASSERT_TRUE(
        JoinLeftover(lots, leftover, block, [](std::size_t, const Rings&) { return false; }));
    EXPECT_EQ(leftover.size(), 1U);
    EXPECT_EQ(lots[0], (Rings{RectangleM(0.0, 0.0, 10.0, 20.0)}));
    EXPECT_EQ(lots[1], (Rings{RectangleM(10.0, 0.0, 30.0, 10.0)}));
}

// A piece that touches no Lot, or one only at a point, stays green.
TEST(VillageEdge, LeavesAPieceThatTouchesNoLotGreen) {
    const Rings block = {RectangleM(0.0, 0.0, 50.0, 20.0)};
    const std::vector<Rings> lotsBefore = {{RectangleM(0.0, 0.0, 10.0, 10.0)}};
    for (const Ring& piece :
         {RectangleM(30.0, 0.0, 50.0, 10.0), RectangleM(10.0, 10.0, 20.0, 20.0)}) {
        std::vector<Rings> lots = lotsBefore;
        std::vector<Rings> leftover = {{piece}};
        ASSERT_TRUE(JoinLeftover(lots, leftover, block));
        EXPECT_EQ(leftover, (std::vector<Rings>{{piece}}));
        EXPECT_EQ(lots, lotsBefore);
    }
}

// A piece joins a Lot from an edge of kLeastSharedEdgeM, 0.5 m, and stays green below it.
TEST(VillageEdge, JoinsAPieceFromAnEdgeOfHalfAMetre) {
    ASSERT_EQ(CityGrammar::Detail::kLeastSharedEdgeM, 0.5);
    const Rings block = {RectangleM(0.0, 0.0, 20.0, 20.0)};
    for (const double sharedM : {0.45, 0.55}) {
        SCOPED_TRACE(sharedM);
        std::vector<Rings> lots = {{RectangleM(0.0, 0.0, 10.0, 10.0)}};
        // East of the Lot and north of its middle, sharing `sharedM` of its east edge.
        const Ring piece = Apart(10.0, 10.0 - sharedM, 20.0, 20.0);
        std::vector<Rings> leftover = {{piece}};
        ASSERT_TRUE(JoinLeftover(lots, leftover, block));
        if (sharedM < 0.5) {
            EXPECT_EQ(leftover, (std::vector<Rings>{{piece}}));
            EXPECT_EQ(lots, (std::vector<Rings>{{RectangleM(0.0, 0.0, 10.0, 10.0)}}));
        } else {
            EXPECT_TRUE(leftover.empty());
            EXPECT_TRUE(IsOneSimpleArea(lots[0]));
            // The Lot takes the piece grown by kJoinReachGu, 8 mm, into land that no Lot holds.
            EXPECT_NEAR(AreaSquareM(lots[0]), 100.0 + (10.0 * (10.0 + sharedM)), 0.2);
        }
    }
}

// A piece that shares an edge with an L-shaped Lot and touches it at its other end: the plain
// union would meet itself there, around the land between them. The Lot stays one area whose
// rings don't meet themselves, and holds both the L of 500 m² and the piece of 300 m².
TEST(VillageEdge, JoinsAPieceWithoutARingThatMeetsItself) {
    const Rings block = {RectangleM(0.0, 0.0, 40.0, 40.0)};
    const Ring lShape = {AtM(0.0, 0.0),   AtM(30.0, 0.0),  AtM(30.0, 10.0),
                         AtM(10.0, 10.0), AtM(10.0, 30.0), AtM(0.0, 30.0)};
    std::vector<Rings> lots = {{lShape}};
    const std::int64_t gapGu = CityGrammar::Detail::kRoundingGu;
    const Ring piece = {{.mEast = MetresToGu(10.0) + gapGu, .mNorth = MetresToGu(20.0)},
                        {.mEast = MetresToGu(30.0), .mNorth = MetresToGu(10.0) + gapGu},
                        AtM(30.0, 30.0),
                        {.mEast = MetresToGu(10.0) + gapGu, .mNorth = MetresToGu(30.0)}};
    std::vector<Rings> leftover = {{piece}};
    ASSERT_TRUE(JoinLeftover(lots, leftover, block));
    EXPECT_TRUE(leftover.empty());
    EXPECT_TRUE(IsOneSimpleArea(lots[0]));
    EXPECT_GE(AreaSquareM(lots[0]), 500.0 + 300.0 - 0.5);
}

// Rounding can part a piece from one Lot by a grid unit more than from another. The Lot with the
// longer edge still takes it: 11 m at a gap of 3 grid units, not 10 m at a gap of 1.
TEST(VillageEdge, JoinsAPieceToTheLongestEdgeWhateverTheGap) {
    const Rings block = {RectangleM(0.0, 0.0, 21.0, 20.0)};
    std::vector<Rings> lots = {{RectangleM(0.0, 0.0, 10.0, 10.0)},
                               {RectangleM(10.0, 0.0, 21.0, 10.0)}};
    const std::vector<Rings> before = lots;
    const std::int64_t northGu = MetresToGu(10.0);
    std::vector<Rings> leftover = {{{{.mEast = 0, .mNorth = northGu + 1},
                                     {.mEast = MetresToGu(10.0), .mNorth = northGu + 1},
                                     {.mEast = MetresToGu(10.0), .mNorth = northGu + 3},
                                     {.mEast = MetresToGu(21.0), .mNorth = northGu + 3},
                                     AtM(21.0, 20.0),
                                     AtM(0.0, 20.0)}}};
    ASSERT_TRUE(JoinLeftover(lots, leftover, block));
    EXPECT_TRUE(leftover.empty());
    EXPECT_EQ(lots[0], before[0]);
    EXPECT_TRUE(IsOneSimpleArea(lots[1]));
    EXPECT_NEAR(AreaSquareM(lots[1]), 110.0 + 210.0, 0.2);
}

// Between two other Lots, a hair 2 grid units wide starts a little south of the piece. The piece,
// grown, reaches into it, which leaves a speck of land apart from the Lot with the longest edge.
// That is only rounding, so this Lot still takes the piece.
TEST(VillageEdge, JoinsAPieceWhereRoundingLeavesASpeckBetweenOtherLots) {
    const Rings block = {RectangleM(0.0, 0.0, 30.0, 20.0)};
    const std::int64_t eastGu = MetresToGu(22.0);
    const std::int64_t northGu = MetresToGu(10.0);
    const Ring besideTheHair = {{.mEast = eastGu + 2, .mNorth = 0},
                                AtM(30.0, 0.0),
                                AtM(30.0, 10.0),
                                {.mEast = eastGu, .mNorth = northGu},
                                {.mEast = eastGu, .mNorth = northGu - 4},
                                {.mEast = eastGu + 2, .mNorth = northGu - 4}};
    std::vector<Rings> lots = {
        {RectangleM(0.0, 0.0, 14.0, 10.0)}, {RectangleM(14.0, 0.0, 22.0, 10.0)}, {besideTheHair}};
    const std::vector<Rings> before = lots;
    std::vector<Rings> leftover = {
        {{{.mEast = 0, .mNorth = northGu + CityGrammar::Detail::kRoundingGu},
          {.mEast = MetresToGu(30.0), .mNorth = northGu + CityGrammar::Detail::kRoundingGu},
          AtM(30.0, 20.0),
          AtM(0.0, 20.0)}}};
    ASSERT_TRUE(JoinLeftover(lots, leftover, block));
    EXPECT_TRUE(leftover.empty());
    EXPECT_TRUE(IsOneSimpleArea(lots[0]));
    EXPECT_NEAR(AreaSquareM(lots[0]), 140.0 + 300.0, 0.2);
    EXPECT_EQ(lots[1], before[1]);
    EXPECT_EQ(lots[2], before[2]);
}

// The piece would close the second Lot round a part of the first, whose neck there is only about a
// grid unit wide, and swallow that part. The first can't take the piece in one area either, so it
// stays green, and both Lots stay as they were.
TEST(VillageEdge, LeavesAPieceGreenThatWouldCloseALotRoundAnother) {
    const Rings block = {RectangleM(-1.0, -1.0, 40.0, 40.0)};
    std::vector<Rings> lots = {{{{21504, 2048}, {19258, 24458}, {24347, 25930}, {11923, 22338}}},
                               {{{20480, 0},
                                 {35840, 20480},
                                 {19258, 24457},
                                 {21504, 2048},
                                 {11923, 22338},
                                 {19248, 24464},
                                 {7168, 25600}}}};
    const std::vector<Rings> lotsBefore = lots;
    std::vector<Rings> leftover = {
        {{{19257, 24460}, {24320, 25984}, {7040, 25856}, {19257, 24461}}}};
    const std::vector<Rings> leftoverBefore = leftover;
    ASSERT_TRUE(JoinLeftover(lots, leftover, block));
    EXPECT_EQ(lots, lotsBefore);
    EXPECT_EQ(leftover, leftoverBefore);
}

// ---- Placement and Plans

namespace {

PlacementSettings Settings(const Layout& layout) {
    return PlacementSettings{.mSeed = kSeed,
                             .mPhase = static_cast<std::size_t>(layout.mPhases.size() - 1),
                             .mPhaseFacts = Facts(),
                             .mCentre = layout.mCentre};
}

// What PlaceDistrict built on the Lots of the village edge.
struct Built {
    std::size_t mLots = 0;
    std::size_t mLotsWithout = 0;
    std::size_t mHouses = 0;
    std::size_t mSemiDetached = 0;
    std::size_t mGarages = 0;
    std::size_t mSmallApartmentBuildings = 0;
    // Of the Lots with a small apartment building, those that AddLots cut for one.
    std::size_t mSmallApartmentBuildingsOnTheirLots = 0;
    // The Lots that AddLots cut for a small apartment building.
    std::size_t mLotsForSmallApartmentBuildings = 0;
};

// Whether AddLots cut `lot` for a small apartment building.
bool CutForSmallApartmentBuilding(const Lot& lot) {
    return lot.mDraw.has_value() && lot.mDraw->mCutFor == DrawKind::SmallApartmentBuilding;
}

// What PlaceDistrict built on `layout`.
Built Count(const Layout& layout) {
    Built built{.mLots = layout.mLots.size()};
    built.mLotsForSmallApartmentBuildings =
        static_cast<std::size_t>(std::ranges::count_if(layout.mLots, CutForSmallApartmentBuilding));
    std::vector<std::size_t> mainOf(layout.mLots.size(), 0);
    for (const Footprint& footprint : layout.mFootprints) {
        if (footprint.mPart == BuildingPart::Garage) {
            ++built.mGarages;
        }
        if (footprint.mPart != BuildingPart::MainBuilding) {
            continue;
        }
        ++mainOf[footprint.mLot];
        const Lot& lot = layout.mLots[footprint.mLot];
        if (lot.mPartner.has_value()) {
            // Wall to wall with its partner's.
            if (std::ranges::any_of(footprint.mSharedWalls, [](bool shared) { return shared; })) {
                ++built.mSemiDetached;
            }
        } else if (CutForSmallApartmentBuilding(lot) ||
                   AreaSquareM(Rings{footprint.mOutline}) > 200.0) {
            // A small apartment building is 21 x 13 m, or down to 68 % of that where it doesn't fit
            // its Lot, and the largest house 14 x 12 m.
            ++built.mSmallApartmentBuildings;
            if (CutForSmallApartmentBuilding(lot)) {
                ++built.mSmallApartmentBuildingsOnTheirLots;
            }
        } else {
            ++built.mHouses;
        }
    }
    built.mLotsWithout = static_cast<std::size_t>(std::ranges::count(mainOf, 0U));
    return built;
}

// Cuts and places `layout`, draws Plans of it before and after, and says what was built.
Built CutPlaceAndDraw(Layout layout, const RuleFile& file, const std::string& name) {
    WritePlan(layout, std::format("lots-{}-before.png", name));
    EXPECT_TRUE(Cut(layout, file));
    const auto district = static_cast<std::uint32_t>(layout.mDistricts.size() - 1);
    EXPECT_TRUE(PlaceDistrict(layout, district, std::span(&file, 1), Settings(layout), nullptr)
                    .has_value());
    ExpectNoMistake(layout);
    WritePlan(layout, std::format("lots-{}-after.png", name));
    const Built built = Count(layout);
    std::cout << std::format("{}: {} Lots, {} without a house; {} houses, {} semi-detached houses, "
                             "{} garages, {} small apartment buildings\n",
                             name, built.mLots, built.mLotsWithout, built.mHouses,
                             built.mSemiDetached, built.mGarages, built.mSmallApartmentBuildings);
    return built;
}

} // namespace

// PlaceDistrict places houses, semi-detached houses wall to wall, garages and small apartment
// buildings on the Lots of rows of straight Blocks and of net 5, drawn as Plans. Only the Lots cut
// for a small apartment building get one, also at the end of a row, whose edge along the side
// street is longer than its front (#233).
TEST(VillageEdge, LetsPlaceDistrictPlaceEveryKindOfHouseAndDrawsPlans) {
    const std::optional<RuleFile> file = Contemporary();
    ASSERT_TRUE(file.has_value());
    const Built rows = CutPlaceAndDraw(Rows(2, 3), *file, "village-edge-rows");
    const Built net = CutPlaceAndDraw(Bent(5), *file, "village-edge-net");
    for (const Built& built : {rows, net}) {
        EXPECT_GT(built.mHouses, 10U);
        EXPECT_GT(built.mSemiDetached, 2U);
        EXPECT_GT(built.mGarages, 10U);
        EXPECT_EQ(built.mLotsForSmallApartmentBuildings, 2U);
        EXPECT_EQ(built.mSmallApartmentBuildings, 2U);
        EXPECT_EQ(built.mSmallApartmentBuildingsOnTheirLots, 2U);
    }
}

// Over many seeds, on rows of straight Blocks, only the Lots cut for a small apartment building get
// one, and every such Lot does. Each Lot faces the street of its row, also at its end, where its
// edge along the side street is longer.
TEST(VillageEdge, PutsSmallApartmentBuildingsOnlyOnTheLotsCutForThem) {
    const std::optional<RuleFile> file = Contemporary();
    ASSERT_TRUE(file.has_value());
    std::size_t lotsForThem = 0;
    std::size_t turned = 0;
    std::size_t without = 0;
    for (std::uint64_t seed = 1; seed <= 20; ++seed) {
        SCOPED_TRACE(seed);
        Layout layout = Rows(2, 3);
        ASSERT_TRUE(Cut(layout, *file, nullptr, seed));
        const auto district = static_cast<std::uint32_t>(layout.mDistricts.size() - 1);
        PlacementSettings settings = Settings(layout);
        settings.mSeed = seed;
        ASSERT_TRUE(
            PlaceDistrict(layout, district, std::span(&*file, 1), settings, nullptr).has_value());
        ExpectNoMistake(layout);
        const std::optional<Rings> reach = StreetReach(layout);
        ASSERT_TRUE(reach.has_value());
        without += Count(layout).mLotsWithout;
        std::vector<std::size_t> largeOn(layout.mLots.size(), 0);
        for (const Footprint& footprint : layout.mFootprints) {
            if (footprint.mPart == BuildingPart::MainBuilding &&
                AreaSquareM(Rings{footprint.mOutline}) > 200.0) {
                ++largeOn[footprint.mLot];
            }
        }
        for (std::size_t index = 0; index < layout.mLots.size(); ++index) {
            const Lot& lot = layout.mLots[index];
            const bool forOne = CutForSmallApartmentBuilding(lot);
            EXPECT_EQ(largeOn[index], forOne ? 1U : 0U);
            lotsForThem += forOne ? 1U : 0U;
            const LotFront front = FrontOfLot(lot, layout.mBlocks[lot.mBlock], *reach);
            ASSERT_TRUE(front.mFrame.has_value());
            // Along the street of its row, east or west.
            EXPECT_EQ(front.mFrame->mAcrossNorth, 0.0);
            // At the end of a row, where its edge along the side street is the longer one, which
            // Placement took before.
            double longestM = 0.0;
            for (const auto& [from, to] : EdgesAtStreet(lot.mArea.front(), *reach)) {
                longestM = std::max(longestM, LengthM(from, to));
            }
            turned += longestM > front.mFrame->WidthM() + kSlackM ? 1U : 0U;
        }
    }
    EXPECT_EQ(lotsForThem, 20U * 2U);
    // At most the two Lots for small apartment buildings of each Layout are wider than deep.
    EXPECT_GE(turned, (20U * 6U * 4U) - (20U * 2U));
    std::cout << std::format("{} Lots at the end of a row, {} without a house\n", turned, without);
}

// A side of 28 m, too short for a small apartment building, gets one Lot for a single house. It is
// more than 24 m wide, and gets a house.
TEST(VillageEdge, PutsAHouseOnAWideLotForASingleHouse) {
    const std::optional<RuleFile> file = Contemporary();
    ASSERT_TRUE(file.has_value());
    Layout layout = StreetOnOneSide(28.0, 30.0);
    ASSERT_TRUE(Cut(layout, *file));
    ASSERT_EQ(layout.mLots.size(), 1U);
    const Lot& lot = layout.mLots[0];
    ASSERT_TRUE(lot.mDraw.has_value());
    EXPECT_EQ(lot.mDraw->mCutFor, DrawKind::SingleHouse);
    const std::optional<Rings> reach = StreetReach(layout);
    ASSERT_TRUE(reach.has_value());
    EXPECT_NEAR(FrontM(layout, lot, *reach), 28.0, kSlackM);
    ASSERT_TRUE(
        PlaceDistrict(layout, 0, std::span(&*file, 1), Settings(layout), nullptr).has_value());
    std::size_t houses = 0;
    for (const Footprint& footprint : layout.mFootprints) {
        if (footprint.mPart == BuildingPart::MainBuilding) {
            EXPECT_LE(AreaSquareM(Rings{footprint.mOutline}), 14.0 * 12.0);
            ++houses;
        }
    }
    EXPECT_EQ(houses, 1U);
}

// A Lot cut for a small apartment building at the slanted end of a Block: 27 m along its street,
// but its far side leans out to 100 m behind, 28 m back. In the middle of its whole width, 50 m
// along, the building of 21 x 13 m, 4 m back, doesn't fit, nor does a smaller one further back:
// there the Lot reaches only 37 to 51 m along. Before #299 it stayed without. Now the building
// stands in the middle of the front, 13.5 m along, and `lot.width` is the front's 27 m.
TEST(VillageEdge, PutsTheBuildingInTheMiddleOfTheFrontOfALotMuchWiderBehind) {
    const std::optional<RuleFile> file = Contemporary();
    ASSERT_TRUE(file.has_value());
    Layout layout = StreetOnOneSide(100.0, 28.0);
    ASSERT_EQ(layout.mBlocks.size(), 1U);
    const double frontM = kHalfWidthM;
    layout.mLots = {Lot{
        .mBlock = 0,
        .mArea = {{AtM(0.0, frontM), AtM(27.0, frontM), AtM(100.0, frontM + 28.0),
                   AtM(0.0, frontM + 28.0)}},
        .mDraw = LotDraw{.mCutFor = DrawKind::SmallApartmentBuilding, .mFacing = AtM(1.0, 0.0)}}};
    ASSERT_TRUE(
        PlaceDistrict(layout, 0, std::span(&*file, 1), Settings(layout), nullptr).has_value());
    ExpectNoMistake(layout);
    std::size_t buildings = 0;
    for (const Footprint& footprint : layout.mFootprints) {
        if (footprint.mPart != BuildingPart::MainBuilding) {
            continue;
        }
        ++buildings;
        EXPECT_NEAR(AreaSquareM(Rings{footprint.mOutline}), 21.0 * 13.0, 0.1);
        const auto [west, east] = std::ranges::minmax(footprint.mOutline, {}, &GridPoint::mEast);
        EXPECT_NEAR(GuToMetres(west.mEast + east.mEast) / 2.0, 13.5, kSlackM);
    }
    EXPECT_EQ(buildings, 1U);
}

// On bent nets 1 to 10, cut and placed, CheckLayout finds no mistake, and only the Lots cut for a
// small apartment building get one. Each net cuts two such Lots, but two of these 20 are too
// shallow for a house where their buildings would stand, and are joined to a neighbour (#299). One
// of the 18 left stays without its building, and no more may.
TEST(VillageEdge, CutsAndPlacesNetsOneToTenWithoutAMistake) {
    const std::optional<RuleFile> file = Contemporary();
    ASSERT_TRUE(file.has_value());
    ThreadPool pool(8);
    std::size_t lots = 0;
    std::size_t without = 0;
    std::size_t lotsForThem = 0;
    std::size_t lost = 0;
    for (std::uint64_t net = 1; net <= 10; ++net) {
        SCOPED_TRACE(net);
        Layout layout = Bent(net);
        ASSERT_TRUE(Cut(layout, *file, &pool));
        const auto district = static_cast<std::uint32_t>(layout.mDistricts.size() - 1);
        ASSERT_TRUE(PlaceDistrict(layout, district, std::span(&*file, 1), Settings(layout), &pool)
                        .has_value());
        ExpectNoMistake(layout);
        const Built built = Count(layout);
        EXPECT_EQ(built.mSmallApartmentBuildings, built.mSmallApartmentBuildingsOnTheirLots);
        EXPECT_LE(built.mLotsForSmallApartmentBuildings, 2U);
        lots += built.mLots;
        without += built.mLotsWithout;
        lotsForThem += built.mLotsForSmallApartmentBuildings;
        lost += built.mLotsForSmallApartmentBuildings - built.mSmallApartmentBuildingsOnTheirLots;
    }
    EXPECT_GT(lots, 500U);
    EXPECT_GE(lotsForThem, 18U);
    EXPECT_LE(lost, 1U);
    std::cout << std::format("Nets 1 to 10: {} Lots, {} without a house, {} of them cut for a "
                             "small apartment building\n",
                             lots, without, lost);
}
