#include "Geometry/Grid.hpp"
#include "Geometry/Polygon.hpp"
#include "Growth/CentreSquare.hpp"
#include "Growth/Directions.hpp"
#include "Layout/Layout.hpp"
#include "Layout/LayoutHash.hpp"
#include "Placement/Amenities.hpp"
#include "Rules/Facts.hpp"
#include "Rules/RuleFile.hpp"
#include "Settlement/SettlementAccess.hpp"
#include "SettlementList.hpp"

#include <CityGrammar/Executor.hpp>
#include <CityGrammar/Result.hpp>
#include <CityGrammar/Settlement.hpp>
#include <CityGrammar/SettlementSettings.hpp>

#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <format>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

// A Settlement that starts in the Gründerzeit (#275): a first Phase whose District Kinds lay out
// grids, round a square with a church at the Centre, or an ordinary junction in a Borough, grown
// as a later Phase grows. It passes the eight checks of SettlementList.hpp at every size.

using CityGrammar::PhaseSettings;
using CityGrammar::SettlementSettings;
using CityGrammar::ThreadPool;
using CityGrammar::Detail::AmenityKind;
using CityGrammar::Detail::Block;
using CityGrammar::Detail::BuildingPart;
using CityGrammar::Detail::Direction;
using CityGrammar::Detail::DueAmenities;
using CityGrammar::Detail::DueAmenity;
using CityGrammar::Detail::Footprint;
using CityGrammar::Detail::GridPoint;
using CityGrammar::Detail::GuToMetres;
using CityGrammar::Detail::Layout;
using CityGrammar::Detail::LayoutDifferences;
using CityGrammar::Detail::Locate;
using CityGrammar::Detail::Lot;
using CityGrammar::Detail::OpenLandKind;
using CityGrammar::Detail::PointM;
using CityGrammar::Detail::RingSide;
using CityGrammar::Detail::RuleFile;
using CityGrammar::Detail::SketchCentreSquare;
using CityGrammar::Detail::Street;
using CityGrammar::Detail::ToMetres;
using SettlementList::Checked;
using SettlementList::Checker;

namespace {

// One Phase of the Gründerzeit that asks for `mainBuildings`, without a District Kind named.
SettlementSettings Start(std::uint64_t seed, std::int64_t mainBuildings, bool borough = false) {
    return {.mSeed = seed,
            .mBorough = borough,
            .mPhases = {PhaseSettings{.mEra = "Gründerzeit", .mMainBuildings = mainBuildings}}};
}

// Runs the eight checks on `settings`, fails for each of their failures and for Main Buildings
// that stray beyond the limit, and returns the Layout, if it was made.
std::optional<Layout> ExpectEightChecks(const SettlementSettings& settings) {
    Checker checker(SettlementList::BuiltInTexts());
    EXPECT_TRUE(checker.Ready()) << checker.Error();
    if (!checker.Ready()) {
        return std::nullopt;
    }
    const Checked checked = checker.Check(settings);
    for (const std::string& failure : checked.mFailures) {
        ADD_FAILURE() << SettlementList::Describe(settings) << ": " << failure;
    }
    if (checked.mLayout.has_value()) {
        const auto& phase = checked.mLayout->mPhases.front();
        EXPECT_FALSE(
            SettlementList::StraysBeyondLimit(phase.mMainBuildingsAsked, phase.mMainBuildingsMade))
            << std::format("{} of {} Main Buildings", phase.mMainBuildingsMade,
                           phase.mMainBuildingsAsked);
    }
    return checked.mLayout;
}

// The Layout of `settings`, made on `threads` threads, or a failure of the test and none.
std::optional<Layout> Made(const SettlementSettings& settings, std::size_t threads = 8) {
    ThreadPool pool(threads);
    CityGrammar::Result<CityGrammar::Settlement> made =
        CityGrammar::MakeSettlement(settings, SettlementList::BuiltInTexts(), &pool, nullptr);
    EXPECT_TRUE(made.has_value()) << (made.has_value() ? "" : made.error().mMessage);
    if (!made.has_value()) {
        return std::nullopt;
    }
    return CityGrammar::Detail::LayoutOf(*made);
}

// The indices of the Blocks with an Amenity that hold the Centre.
std::vector<std::size_t> AmenityBlocksAtCentre(const Layout& layout) {
    std::vector<std::size_t> blocks;
    for (std::size_t i = 0; i < layout.mBlocks.size(); ++i) {
        const Block& block = layout.mBlocks[i];
        if (block.mAmenity.has_value() && !block.mArea.empty() &&
            Locate(block.mArea.front(), layout.mCentre) == RingSide::Inside) {
            blocks.push_back(i);
        }
    }
    return blocks;
}

// The Main Streets of a finished Layout, by where they start.
struct MainStreetStarts {
    // For each direction that the Centre is sketched with, the Main Streets that leave the border
    // street round the square that way.
    std::vector<int> mInDirection = {};
    // Those that start there in no such direction.
    int mElsewhereAtSquare = 0;
    // Those that start further out, as a fork does.
    int mFurtherOut = 0;
};

// The border street round the square runs 8 m outside it, so it lies within 69 m of the Centre, and
// a fork leaves its Main Street at least 45 m outside the square, 85 m from the Centre.
constexpr double kStartsAtSquareM = 75.0;
// A start may lie this far beside its direction, for the rounding to the grid.
constexpr double kBesideDirectionM = 0.01;

MainStreetStarts StartsOf(const Layout& layout, std::uint64_t seed) {
    const std::vector<Direction> directions = SketchCentreSquare(seed, layout.mCentre).mStreets;
    const PointM centre = ToMetres(layout.mCentre);
    MainStreetStarts starts{.mInDirection = std::vector<int>(directions.size(), 0)};
    for (const Street& street : layout.mStreets) {
        if (!street.mIsMainStreet) {
            continue;
        }
        const PointM start = ToMetres(street.mCentreLine.front());
        const double east = start.mEastM - centre.mEastM;
        const double north = start.mNorthM - centre.mNorthM;
        if (std::hypot(east, north) > kStartsAtSquareM) {
            ++starts.mFurtherOut;
            continue;
        }
        const auto leaves = std::ranges::find_if(directions, [&](const Direction& direction) {
            return (east * direction.mEast) + (north * direction.mNorth) > 0.0 &&
                   std::abs((east * direction.mNorth) - (north * direction.mEast)) <
                       kBesideDirectionM;
        });
        if (leaves == directions.end()) {
            ++starts.mElsewhereAtSquare;
        } else {
            ++starts.mInDirection[static_cast<std::size_t>(leaves - directions.begin())];
        }
    }
    return starts;
}

// How many of `kind` the first Phase of `layout` is due.
std::int64_t DueOfFirstPhase(const Layout& layout, const std::vector<RuleFile>& files,
                             const SettlementSettings& settings, AmenityKind kind) {
    std::int64_t count = 0;
    for (const DueAmenity& due : DueAmenities(layout, files, settings)) {
        if (due.mPhase == 0 && due.mDefinition->mKind == kind) {
            count += due.mCount;
        }
    }
    return count;
}

} // namespace

TEST(GruenderzeitStart, Of20MainBuildingsPassesTheEightChecks) {
    EXPECT_TRUE(ExpectEightChecks(Start(1, 20)).has_value());
}

TEST(GruenderzeitStart, Of150MainBuildingsPassesTheEightChecks) {
    EXPECT_TRUE(ExpectEightChecks(Start(1, 150)).has_value());
}

TEST(GruenderzeitStart, Of900MainBuildingsPassesTheEightChecks) {
    EXPECT_TRUE(ExpectEightChecks(Start(1, 900)).has_value());
}

TEST(GruenderzeitStart, Of5000MainBuildingsPassesTheEightChecks) {
    EXPECT_TRUE(ExpectEightChecks(Start(1, 5000)).has_value());
}

TEST(GruenderzeitStart, ABoroughOf900MainBuildingsPassesTheEightChecks) {
    EXPECT_TRUE(ExpectEightChecks(Start(1, 900, true)).has_value());
}

TEST(GruenderzeitStart, OneThreadAndSeveralMakeTheSameLayout) {
    const std::optional<Layout> one = Made(Start(3, 900), 1);
    const std::optional<Layout> eight = Made(Start(3, 900), 8);
    ASSERT_TRUE(one.has_value() && eight.has_value());
    EXPECT_EQ(LayoutDifferences(*one, *eight), std::vector<std::string>{});
}

TEST(GruenderzeitStart, TheCentreHasASquareWithItsChurch) {
    const std::optional<Layout> layout = Made(Start(1, 150));
    ASSERT_TRUE(layout.has_value());
    const std::vector<std::size_t> atCentre = AmenityBlocksAtCentre(*layout);
    ASSERT_EQ(atCentre.size(), 1U);
    const auto square = static_cast<std::uint32_t>(atCentre.front());
    const Block& block = layout->mBlocks[square];
    EXPECT_EQ(block.mAmenity, AmenityKind::Square);
    // In the first District, of the Phase's first District Kind.
    EXPECT_EQ(block.mDistrict, 0U);
    EXPECT_EQ(layout->mDistricts[0].mPhase, 0U);
    EXPECT_EQ(layout->mDistricts[0].mDistrictKind, "tenements");
    // The church: a Lot with all of the Block, and a Main Building on it.
    std::optional<std::uint32_t> church;
    for (std::size_t i = 0; i < layout->mLots.size(); ++i) {
        const Lot& lot = layout->mLots[i];
        if (lot.mBlock == square) {
            EXPECT_FALSE(church.has_value()) << "a second Lot on the square";
            EXPECT_EQ(lot.mAmenity, AmenityKind::Church);
            EXPECT_EQ(lot.mArea, block.mArea);
            church = static_cast<std::uint32_t>(i);
        }
    }
    ASSERT_TRUE(church.has_value());
    EXPECT_TRUE(std::ranges::any_of(layout->mFootprints, [&](const auto& footprint) {
        return footprint.mLot == *church && footprint.mPart == BuildingPart::MainBuilding;
    }));
    // Built with the Shape Church: 50 by 26 m along the sides of the square, with its tower of
    // 37 m.
    const PointM corner = ToMetres(block.mArea.front()[0]);
    const PointM next = ToMetres(block.mArea.front()[1]);
    const double sideM = std::hypot(next.mEastM - corner.mEastM, next.mNorthM - corner.mNorthM);
    const double alongEast = (next.mEastM - corner.mEastM) / sideM;
    const double alongNorth = (next.mNorthM - corner.mNorthM) / sideM;
    std::vector<double> along;
    std::vector<double> across;
    bool tower = false;
    for (const Footprint& footprint : layout->mFootprints) {
        if (footprint.mLot != *church) {
            continue;
        }
        tower = tower || std::abs(GuToMetres(footprint.mEavesHeightGu) - 37.0) < 0.001;
        for (const GridPoint& point : footprint.mOutline) {
            const PointM metres = ToMetres(point);
            along.push_back((metres.mEastM * alongEast) + (metres.mNorthM * alongNorth));
            across.push_back((metres.mNorthM * alongEast) - (metres.mEastM * alongNorth));
        }
    }
    ASSERT_FALSE(along.empty());
    const auto [alongLeast, alongMost] = std::ranges::minmax(along);
    const auto [acrossLeast, acrossMost] = std::ranges::minmax(across);
    std::vector<double> sides = {alongMost - alongLeast, acrossMost - acrossLeast};
    std::ranges::sort(sides);
    EXPECT_TRUE(tower);
    EXPECT_NEAR(sides[0], 26.0, 0.05);
    EXPECT_NEAR(sides[1], 50.0, 0.05);
    // Open land of the kind square, and trees along its edges.
    EXPECT_TRUE(std::ranges::any_of(layout->mOpenLand, [&](const auto& land) {
        return land.mBlock == square && land.mKind == OpenLandKind::Square;
    }));
    const auto trees = std::ranges::count_if(layout->mTrees, [&](const auto& tree) {
        return Locate(block.mArea.front(), tree.mPlace) == RingSide::Inside;
    });
    EXPECT_GT(trees, 10);
    // The Main Streets start at the street round the square: none reaches the Centre.
    EXPECT_FALSE(std::ranges::any_of(layout->mStreets, [&](const Street& street) {
        return std::ranges::find(street.mCentreLine, layout->mCentre) != street.mCentreLine.end();
    }));
}

TEST(GruenderzeitStart, FourOrFiveMainStreetsLeaveTheCentreAndALargePhaseAddsMoreFurtherOut) {
    // Seed 1 sketches five, seed 2 four.
    for (const auto& [seed, count] : {std::pair<std::uint64_t, std::size_t>{1, 5}, {2, 4}}) {
        for (const std::int64_t mainBuildings : {900, 1500}) {
            const std::optional<Layout> layout = Made(Start(seed, mainBuildings));
            ASSERT_TRUE(layout.has_value());
            const MainStreetStarts starts = StartsOf(*layout, seed);
            EXPECT_EQ(starts.mInDirection, std::vector<int>(count, 1))
                << seed << " " << mainBuildings;
            EXPECT_EQ(starts.mElsewhereAtSquare, 0) << seed << " " << mainBuildings;
            if (mainBuildings == 1500) {
                EXPECT_GT(starts.mFurtherOut, 0) << seed;
            } else {
                EXPECT_EQ(starts.mFurtherOut, 0) << seed;
            }
        }
    }
}

TEST(GruenderzeitStart, TooSmallForAFullRingItKeepsOnlyTheMainStreetsBesideItsSides) {
    const std::optional<Layout> layout = Made(Start(1, 20));
    ASSERT_TRUE(layout.has_value());
    const MainStreetStarts starts = StartsOf(*layout, 1);
    // One side of the square, between two neighbours of its five Main Streets.
    ASSERT_EQ(starts.mInDirection.size(), 5U);
    std::vector<std::size_t> kept;
    for (std::size_t i = 0; i < starts.mInDirection.size(); ++i) {
        EXPECT_LE(starts.mInDirection[i], 1) << i;
        if (starts.mInDirection[i] > 0) {
            kept.push_back(i);
        }
    }
    ASSERT_EQ(kept.size(), 2U);
    EXPECT_TRUE(kept[1] - kept[0] == 1 || kept[1] - kept[0] == 4) << kept[0] << " " << kept[1];
    EXPECT_EQ(starts.mElsewhereAtSquare, 0);
    EXPECT_EQ(starts.mFurtherOut, 0);
}

TEST(GruenderzeitStart, InABoroughTheCentreIsAnOrdinaryJunction) {
    const std::optional<Layout> layout = Made(Start(1, 900, true));
    ASSERT_TRUE(layout.has_value());
    EXPECT_EQ(AmenityBlocksAtCentre(*layout), std::vector<std::size_t>{});
    // Four or five Main Streets meet at the Centre.
    const auto meeting = std::ranges::count_if(layout->mStreets, [&](const Street& street) {
        return street.mIsMainStreet && street.mCentreLine.front() == layout->mCentre;
    });
    EXPECT_GE(meeting, 4);
    EXPECT_LE(meeting, 5);
    // They cut the land round the Centre into Blocks of the first District Kind, with Lots.
    std::size_t blocks = 0;
    for (std::size_t i = 0; i < layout->mBlocks.size(); ++i) {
        const Block& block = layout->mBlocks[i];
        if (block.mDistrict != 0) {
            continue;
        }
        ++blocks;
        EXPECT_FALSE(block.mAmenity.has_value()) << "Block " << i;
    }
    EXPECT_GE(blocks, 4U);
    EXPECT_TRUE(std::ranges::any_of(
        layout->mLots, [&](const Lot& lot) { return layout->mBlocks[lot.mBlock].mDistrict == 0; }));
}

TEST(GruenderzeitStart, CountsTheSquareAndTheChurchOfTheCentreAsAlreadyThere) {
    const SettlementSettings settings = Start(1, 900);
    const std::optional<Layout> layout = Made(settings);
    ASSERT_TRUE(layout.has_value());
    std::vector<RuleFile> files;
    for (const std::string_view text : SettlementList::BuiltInTexts()) {
        CityGrammar::Result<RuleFile> file = CityGrammar::Detail::ReadRuleFile(text);
        ASSERT_TRUE(file.has_value());
        files.push_back(std::move(file).value());
    }
    const std::vector<std::size_t> atCentre = AmenityBlocksAtCentre(*layout);
    ASSERT_EQ(atCentre.size(), 1U);
    const std::size_t square = atCentre.front();
    // Without the church of the Centre, one more church is due.
    Layout withoutChurch = *layout;
    for (Lot& lot : withoutChurch.mLots) {
        if (lot.mBlock == square) {
            lot.mAmenity = std::nullopt;
        }
    }
    EXPECT_EQ(DueOfFirstPhase(withoutChurch, files, settings, AmenityKind::Church),
              DueOfFirstPhase(*layout, files, settings, AmenityKind::Church) + 1);
    // Without the square of the Centre, and so without its church, one more square is due.
    Layout withoutSquare = withoutChurch;
    withoutSquare.mBlocks[square].mAmenity = std::nullopt;
    EXPECT_EQ(DueOfFirstPhase(withoutSquare, files, settings, AmenityKind::Square),
              DueOfFirstPhase(*layout, files, settings, AmenityKind::Square) + 1);
}
