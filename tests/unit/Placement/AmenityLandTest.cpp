#include "Placement/AmenityLand.hpp"

#include "Geometry/Grid.hpp"
#include "Geometry/Polygon.hpp"
#include "Layout/Layout.hpp"
#include "Layout/LayoutCheck.hpp"
#include "Placement/PlantTrees.hpp"
#include "Placement/SharedCourtyards.hpp"
#include "Rules/Facts.hpp"
#include "unit/Placement/HandMadeLots.hpp"
#include "unit/Placement/PlacementChecks.hpp"

#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <iterator>
#include <optional>
#include <vector>

// The trees, footpaths and walls of squares, parks and cemeteries of the Gründerzeit, on Layouts
// made by hand.

using CityGrammar::Detail::AmenityKind;
using CityGrammar::Detail::CheckLayout;
using CityGrammar::Detail::Describe;
using CityGrammar::Detail::Footpath;
using CityGrammar::Detail::Footprint;
using CityGrammar::Detail::FurnishAmenityLand;
using CityGrammar::Detail::GridPoint;
using CityGrammar::Detail::GuToMetres;
using CityGrammar::Detail::kFootpathWidthM;
using CityGrammar::Detail::kMaxCrownRadiusM;
using CityGrammar::Detail::kMinCrownRadiusM;
using CityGrammar::Detail::LayoutMistake;
using CityGrammar::Detail::Locate;
using CityGrammar::Detail::MetresToGu;
using CityGrammar::Detail::Path;
using CityGrammar::Detail::PointNearerSegment;
using CityGrammar::Detail::Ring;
using CityGrammar::Detail::RingSide;
using CityGrammar::Detail::Tree;
using CityGrammar::Detail::WallFace;
using CityGrammar::Detail::WallLine;
using HandMadeLots::AtM;
using HandMadeLots::Block;
using HandMadeLots::District;
using HandMadeLots::Layout;
using HandMadeLots::Lot;
using HandMadeLots::RectangleM;
using HandMadeLots::Street;

namespace {

constexpr std::uint64_t kSeed = 7;

// The Blocks of AmenityBlocks, in the order of Layout::mBlocks.
constexpr std::uint32_t kSquare = 0;
constexpr std::uint32_t kPark = 1;
constexpr std::uint32_t kCemetery = 2;

// A District with a street along the south of three Blocks: a square of 60 x 50 m from east 0 with
// a church of 18 x 18 m in its south-west corner, a park of 120 x 80 m from east 100 and a
// cemetery of 80 x 60 m from east 260, each with its south edge at the street's land.
Layout AmenityBlocks() {
    Layout layout;
    layout.mPhases.push_back(CityGrammar::Detail::Phase{.mEra = "Gründerzeit"});
    layout.mStreets.push_back(
        Street{.mCentreLine = {AtM(-20, -8), AtM(380, -8)}, .mHalfWidthGu = MetresToGu(8.0)});
    layout.mDistricts.push_back(District{.mOutline = {RectangleM(-20, -8, 380, 120)},
                                         .mEra = "Gründerzeit",
                                         .mDistrictKind = "rows"});
    layout.mBlocks.push_back(Block{
        .mDistrict = 0, .mArea = {RectangleM(0, 0, 60, 50)}, .mAmenity = AmenityKind::Square});
    layout.mBlocks.push_back(Block{
        .mDistrict = 0, .mArea = {RectangleM(100, 0, 220, 80)}, .mAmenity = AmenityKind::Park});
    layout.mBlocks.push_back(Block{
        .mDistrict = 0, .mArea = {RectangleM(260, 0, 340, 60)}, .mAmenity = AmenityKind::Cemetery});
    layout.mLots.push_back(Lot{.mBlock = kSquare,
                               .mArea = layout.mBlocks[kSquare].mArea,
                               .mAmenity = AmenityKind::Church});
    layout.mFootprints.push_back(
        Footprint{.mLot = 0,
                  .mOutline = RectangleM(2, 2, 20, 20),
                  .mSharedWalls = std::vector<bool>(4, false),
                  .mFaces = std::vector<WallFace>(4, WallFace::Street),
                  .mNeighbourEavesGu = std::vector<std::optional<std::int64_t>>(4)});
    return layout;
}

// The trees of `layout` whose trunks lie inside `area`.
std::vector<Tree> TreesIn(const Layout& layout, const Ring& area) {
    std::vector<Tree> found;
    std::ranges::copy_if(layout.mTrees, std::back_inserter(found), [&](const Tree& tree) {
        return Locate(area, tree.mPlace) == RingSide::Inside;
    });
    return found;
}

// The footpaths of `layout` whose centre lines start inside or on `area`.
std::vector<Footpath> FootpathsIn(const Layout& layout, const Ring& area) {
    std::vector<Footpath> found;
    std::ranges::copy_if(layout.mFootpaths, std::back_inserter(found), [&](const Footpath& path) {
        return Locate(area, path.mCentreLine.front()) != RingSide::Outside;
    });
    return found;
}

// The distance from `point` to the nearest edge of the rectangle from (`westM`, `southM`) to
// (`eastM`, `northM`), in metres, for a point inside it.
double FromEdgesM(const GridPoint& point, double westM, double southM, double eastM,
                  double northM) {
    const double east = GuToMetres(point.mEast);
    const double north = GuToMetres(point.mNorth);
    return std::min({east - westM, eastM - east, north - southM, northM - north});
}

// Checks that no tree of `layout` stands on a Footprint or within 3 m of it, on the land of a
// street, or on a footpath, and that each has its crown radius in range.
void ExpectTreesWhereTheyMayStand(const Layout& layout) {
    for (const Tree& tree : layout.mTrees) {
        EXPECT_GE(tree.mCrownRadiusGu, MetresToGu(kMinCrownRadiusM));
        EXPECT_LE(tree.mCrownRadiusGu, MetresToGu(kMaxCrownRadiusM));
        for (const Footprint& footprint : layout.mFootprints) {
            const Ring& outline = footprint.mOutline;
            EXPECT_EQ(Locate(outline, tree.mPlace), RingSide::Outside);
            for (std::size_t i = 0; i < outline.size(); ++i) {
                EXPECT_FALSE(PointNearerSegment(
                    tree.mPlace, outline[i], outline[(i + 1) % outline.size()], MetresToGu(3.0)));
            }
        }
        for (const auto& street : layout.mStreets) {
            for (std::size_t i = 1; i < street.mCentreLine.size(); ++i) {
                EXPECT_FALSE(PointNearerSegment(tree.mPlace, street.mCentreLine[i - 1],
                                                street.mCentreLine[i], street.mHalfWidthGu + 1));
            }
        }
        for (const Footpath& footpath : layout.mFootpaths) {
            const Path& line = footpath.mCentreLine;
            for (std::size_t i = 1; i < line.size(); ++i) {
                EXPECT_FALSE(PointNearerSegment(tree.mPlace, line[i - 1], line[i],
                                                footpath.mHalfWidthGu + MetresToGu(1.0)));
            }
        }
    }
}

// Checks that the trees `trees` stand in rows `insetM` inside the rectangle from (`westM`,
// `southM`) to (`eastM`, `northM`), along each side every 9 m from its corner, the last at least
// 4 m before the next corner, and that at least `least` of them do.
void ExpectRows(const std::vector<Tree>& trees, double westM, double southM, double eastM,
                double northM, double insetM, std::size_t least) {
    EXPECT_GE(trees.size(), least);
    const double innerWestM = westM + insetM;
    const double innerSouthM = southM + insetM;
    const double innerEastM = eastM - insetM;
    const double innerNorthM = northM - insetM;
    for (const Tree& tree : trees) {
        const double east = GuToMetres(tree.mPlace.mEast);
        const double north = GuToMetres(tree.mPlace.mNorth);
        EXPECT_NEAR(FromEdgesM(tree.mPlace, westM, southM, eastM, northM), insetM, 0.001);
        // The ring runs counter-clockwise from its south-west corner: east along the south side,
        // north along the east side, west along the north side and south along the west side.
        double fromCornerM = 0.0;
        double sideM = 0.0;
        if (std::abs(north - innerSouthM) < 0.001 && east < innerEastM - 0.001) {
            fromCornerM = east - innerWestM;
            sideM = innerEastM - innerWestM;
        } else if (std::abs(east - innerEastM) < 0.001 && north < innerNorthM - 0.001) {
            fromCornerM = north - innerSouthM;
            sideM = innerNorthM - innerSouthM;
        } else if (std::abs(north - innerNorthM) < 0.001 && east > innerWestM + 0.001) {
            fromCornerM = innerEastM - east;
            sideM = innerEastM - innerWestM;
        } else {
            fromCornerM = innerNorthM - north;
            sideM = innerNorthM - innerSouthM;
        }
        const double steps = fromCornerM / 9.0;
        EXPECT_NEAR(steps, std::floor(steps + 0.5), 0.001) << east << " " << north;
        EXPECT_LE(fromCornerM, sideM - 4.0 + 0.001) << east << " " << north;
    }
}

// Checks that CheckLayout finds no mistake in `layout`.
void ExpectNoMistakes(const Layout& layout) {
    for (const LayoutMistake& mistake : CheckLayout(layout)) {
        ADD_FAILURE() << Describe(mistake);
    }
}

} // namespace

TEST(AmenityLand, PlantsRowsOfTreesFiveMetresInsideASquareEveryNineMetres) {
    Layout layout = AmenityBlocks();
    FurnishAmenityLand(layout, 0, kSeed);
    const std::vector<Tree> trees = TreesIn(layout, RectangleM(0, 0, 60, 50));
    // Sides of 50 and 40 m inset: 6 and 5 trees, 22 in all, but those near the church are missing.
    ASSERT_NO_FATAL_FAILURE(ExpectRows(trees, 0, 0, 60, 50, 5.0, 15));
    EXPECT_LT(trees.size(), 22U);
    EXPECT_TRUE(FootpathsIn(layout, RectangleM(0, 0, 60, 50)).empty());
    // Without the church, all 22 stand.
    Layout without = AmenityBlocks();
    without.mFootprints.clear();
    FurnishAmenityLand(without, 0, kSeed);
    EXPECT_EQ(TreesIn(without, RectangleM(0, 0, 60, 50)).size(), 22U);
}

TEST(AmenityLand, LaysOneFootpathThroughAParkAndScattersTreesInsideItsInset) {
    Layout layout = AmenityBlocks();
    FurnishAmenityLand(layout, 0, kSeed);
    const Ring park = RectangleM(100, 0, 220, 80);
    // Along its longest edge, east, through its centroid, from edge to edge.
    const std::vector<Footpath> footpaths = FootpathsIn(layout, park);
    ASSERT_EQ(footpaths.size(), 1U);
    EXPECT_EQ(footpaths[0].mCentreLine, (Path{AtM(100, 40), AtM(220, 40)}));
    EXPECT_EQ(footpaths[0].mHalfWidthGu, MetresToGu(kFootpathWidthM / 2.0));
    // round(9,600 / 110) = 87 are tried; those within 3 m of the edge or 2.2 m of the footpath's
    // centre line are not kept.
    const std::vector<Tree> trees = TreesIn(layout, park);
    EXPECT_GE(trees.size(), 50U);
    EXPECT_LE(trees.size(), 87U);
    for (const Tree& tree : trees) {
        EXPECT_GE(FromEdgesM(tree.mPlace, 100, 0, 220, 80), 3.0);
        EXPECT_GE(std::abs(GuToMetres(tree.mPlace.mNorth) - 40.0), 2.2);
    }
}

TEST(AmenityLand, GivesACemeteryTwoCrossingFootpathsRowsOfTreesAndAClosedWall) {
    Layout layout = AmenityBlocks();
    FurnishAmenityLand(layout, 0, kSeed);
    const Ring cemetery = RectangleM(260, 0, 340, 60);
    // Along its longest edge and at right angles to it, through its centroid (300, 30), each 2 m
    // inside the Block.
    const std::vector<Footpath> footpaths = FootpathsIn(layout, cemetery);
    ASSERT_EQ(footpaths.size(), 2U);
    EXPECT_EQ(footpaths[0].mCentreLine, (Path{AtM(262, 30), AtM(338, 30)}));
    EXPECT_EQ(footpaths[1].mCentreLine, (Path{AtM(300, 2), AtM(300, 58)}));
    // Rows 4 m inside: sides of 72 and 52 m, 8 and 6 trees, but none on the footpaths.
    const std::vector<Tree> trees = TreesIn(layout, cemetery);
    ASSERT_NO_FATAL_FAILURE(ExpectRows(trees, 260, 0, 340, 60, 4.0, 20));
    EXPECT_LT(trees.size(), 28U);
    // One wall, 0.5 m inside its edge, of the Block and no Lot, its first point again at its end.
    ASSERT_EQ(layout.mWalls.size(), 1U);
    const WallLine& wall = layout.mWalls[0];
    EXPECT_EQ(wall.mBlock, kCemetery);
    EXPECT_FALSE(wall.mLot.has_value());
    Ring inset = RectangleM(260.5, 0.5, 339.5, 59.5);
    inset.push_back(inset.front());
    EXPECT_EQ(wall.mLine, inset);
}

TEST(AmenityLand, PlantsNoTreeOnAFootprintTheLandOfTheStreetsOrAFootpath) {
    Layout layout = AmenityBlocks();
    // A street that runs north through the park, and a footpath of another Block through the
    // square, that were there before.
    layout.mStreets.push_back(
        Street{.mCentreLine = {AtM(160, -8), AtM(160, 120)}, .mHalfWidthGu = MetresToGu(6.0)});
    layout.mFootpaths.push_back(Footpath{.mCentreLine = {AtM(30, 0), AtM(30, 50)},
                                         .mHalfWidthGu = MetresToGu(kFootpathWidthM / 2.0)});
    FurnishAmenityLand(layout, 0, kSeed);
    ASSERT_GE(layout.mTrees.size(), 50U);
    ExpectTreesWhereTheyMayStand(layout);
    // Each Block has trees on both sides of what crosses it.
    for (const double eastM : {30.0, 160.0}) {
        EXPECT_TRUE(std::ranges::any_of(layout.mTrees, [&](const Tree& tree) {
            return GuToMetres(tree.mPlace.mEast) < eastM - 6.0 &&
                   GuToMetres(tree.mPlace.mEast) > eastM - 60.0;
        }));
        EXPECT_TRUE(std::ranges::any_of(layout.mTrees, [&](const Tree& tree) {
            return GuToMetres(tree.mPlace.mEast) > eastM + 6.0 &&
                   GuToMetres(tree.mPlace.mEast) < eastM + 60.0;
        }));
    }
}

TEST(AmenityLand, PlantsNoTreeInTheWaterOrWithinThreeMetresOfIt) {
    // The ticket doesn't name the water. These trees keep as far from it as those of PlantTrees.
    const Ring pond = RectangleM(120, 10, 150, 30);
    const auto nearPond = [&](const Tree& tree) {
        if (Locate(pond, tree.mPlace) != RingSide::Outside) {
            return true;
        }
        for (std::size_t i = 0; i < pond.size(); ++i) {
            if (PointNearerSegment(tree.mPlace, pond[i], pond[(i + 1) % pond.size()],
                                   MetresToGu(3.0))) {
                return true;
            }
        }
        return false;
    };
    Layout without = AmenityBlocks();
    FurnishAmenityLand(without, 0, kSeed);
    // Without the pond, trees of the park stand there.
    ASSERT_TRUE(std::ranges::any_of(without.mTrees, nearPond));
    Layout layout = AmenityBlocks();
    layout.mWater.push_back({pond});
    FurnishAmenityLand(layout, 0, kSeed);
    // Those trees are missing, and every other stands as before.
    std::vector<Tree> expected = without.mTrees;
    std::erase_if(expected, nearPond);
    EXPECT_FALSE(expected.empty());
    EXPECT_EQ(layout.mTrees, expected);
}

TEST(AmenityLand, PlantsNoTreeOnCornerLandWhichBelongsToTheStreets) {
    const Ring corner = RectangleM(120, 10, 150, 30);
    const auto onCorner = [&](const Tree& tree) {
        return Locate(corner, tree.mPlace) != RingSide::Outside;
    };
    Layout without = AmenityBlocks();
    FurnishAmenityLand(without, 0, kSeed);
    ASSERT_TRUE(std::ranges::any_of(without.mTrees, onCorner));
    Layout layout = AmenityBlocks();
    layout.mCornerLand.push_back(
        {.mKind = CityGrammar::Detail::CornerLandKind::CutOff, .mArea = {corner}});
    FurnishAmenityLand(layout, 0, kSeed);
    std::vector<Tree> expected = without.mTrees;
    std::erase_if(expected, onCorner);
    EXPECT_FALSE(expected.empty());
    EXPECT_EQ(layout.mTrees, expected);
}

TEST(AmenityLand, LeavesALayoutWithoutMistakes) {
    Layout layout = AmenityBlocks();
    PlacementChecks::WritePlan(layout, CITY_GRAMMAR_TEST_OUTPUT "/amenity-land-before.png");
    FurnishAmenityLand(layout, 0, kSeed);
    PlacementChecks::WritePlan(layout, CITY_GRAMMAR_TEST_OUTPUT "/amenity-land.png");
    ASSERT_FALSE(layout.mTrees.empty());
    ASSERT_FALSE(layout.mFootpaths.empty());
    ASSERT_FALSE(layout.mWalls.empty());
    ExpectTreesWhereTheyMayStand(layout);
    ExpectNoMistakes(layout);
    // A turned Layout too, whose Blocks are rectangles only up to rounding.
    Layout turned = HandMadeLots::Turned(AmenityBlocks(), 4.0, 3.0, 5.0);
    turned.mFootprints.clear();
    FurnishAmenityLand(turned, 0, kSeed);
    EXPECT_GE(turned.mTrees.size(), 100U);
    EXPECT_EQ(turned.mFootpaths.size(), 3U);
    EXPECT_EQ(turned.mWalls.size(), 1U);
    ExpectTreesWhereTheyMayStand(turned);
    ExpectNoMistakes(turned);
}

TEST(AmenityLand, RunsTheFootpathOfAParkToTheCornersOnItsLine) {
    // A park of six corners, whose line through the centroid (50, 20) along its longest edge runs
    // through its corners (-20, 20) and (120, 20): each is one crossing, decided exactly.
    Layout layout = AmenityBlocks();
    layout.mBlocks.resize(kPark + 1);
    layout.mBlocks[kPark].mArea = {
        Ring{AtM(0, 0), AtM(100, 0), AtM(120, 20), AtM(100, 40), AtM(0, 40), AtM(-20, 20)}};
    layout.mBlocks[kSquare].mAmenity.reset();
    FurnishAmenityLand(layout, 0, kSeed);
    ASSERT_EQ(layout.mFootpaths.size(), 1U);
    Path line = layout.mFootpaths[0].mCentreLine;
    std::ranges::sort(line, {}, &GridPoint::mEast);
    EXPECT_EQ(line, (Path{AtM(-20, 20), AtM(120, 20)}));
}

TEST(AmenityLand, RunsTheFootpathOfATurnedParkAlongItsLongestEdge) {
    Layout layout = HandMadeLots::Turned(AmenityBlocks(), 4.0, 3.0, 5.0);
    layout.mFootprints.clear();
    FurnishAmenityLand(layout, 0, kSeed);
    // The park's footpath is the first: its Block comes before the cemetery's.
    ASSERT_EQ(layout.mFootpaths.size(), 3U);
    const Path& line = layout.mFootpaths[0].mCentreLine;
    ASSERT_EQ(line.size(), 2U);
    // 120 m long, along (4, 3), through the centroid of the park, (160, 40) turned: (104, 128).
    EXPECT_NEAR(CityGrammar::Detail::DistanceM(line[0], line[1]), 120.0, 0.01);
    const double eastM = GuToMetres(line[1].mEast - line[0].mEast);
    const double northM = GuToMetres(line[1].mNorth - line[0].mNorth);
    EXPECT_NEAR(eastM * 3.0, northM * 4.0, 0.01);
    EXPECT_NEAR(GuToMetres(line[0].mEast + line[1].mEast) / 2.0, 104.0, 0.01);
    EXPECT_NEAR(GuToMetres(line[0].mNorth + line[1].mNorth) / 2.0, 128.0, 0.01);
}

TEST(AmenityLand, PlantsTheSameTreesForTheSameSeedAndKeepsThoseOfOneBlockWhenAnotherIsAdded) {
    Layout layout = AmenityBlocks();
    FurnishAmenityLand(layout, 0, kSeed);
    const Layout first = layout;
    // The same seed adds the same again, after what is there (ADR 0005), and changes none of it.
    Layout again = AmenityBlocks();
    FurnishAmenityLand(again, 0, kSeed);
    EXPECT_EQ(again, first);
    // Another seed scatters other trees in the park.
    Layout other = AmenityBlocks();
    FurnishAmenityLand(other, 0, kSeed + 1);
    EXPECT_NE(TreesIn(other, RectangleM(100, 0, 220, 80)),
              TreesIn(first, RectangleM(100, 0, 220, 80)));
    // A second park north of the others leaves the trees of each Block as they were.
    Layout more = AmenityBlocks();
    more.mBlocks.push_back(Block{
        .mDistrict = 0, .mArea = {RectangleM(0, 90, 120, 118)}, .mAmenity = AmenityKind::Park});
    FurnishAmenityLand(more, 0, kSeed);
    for (const Ring& area :
         {RectangleM(0, 0, 60, 50), RectangleM(100, 0, 220, 80), RectangleM(260, 0, 340, 60)}) {
        EXPECT_EQ(TreesIn(more, area), TreesIn(first, area));
    }
    EXPECT_FALSE(TreesIn(more, RectangleM(0, 90, 120, 118)).empty());
    // Calling it again keeps what is there and adds the same after it.
    FurnishAmenityLand(layout, 0, kSeed);
    ASSERT_EQ(layout.mTrees.size(), 2 * first.mTrees.size());
    EXPECT_TRUE(std::equal(first.mTrees.begin(), first.mTrees.end(), layout.mTrees.begin()));
    EXPECT_TRUE(
        std::equal(first.mTrees.begin(), first.mTrees.end(),
                   layout.mTrees.begin() + static_cast<std::ptrdiff_t>(first.mTrees.size())));
}

TEST(AmenityLand, LeavesOtherAmenitiesAndOtherDistrictsAlone) {
    Layout layout = AmenityBlocks();
    layout.mBlocks[kSquare].mAmenity = AmenityKind::Church;
    layout.mBlocks[kPark].mAmenity = AmenityKind::Green;
    layout.mDistricts.push_back(layout.mDistricts[0]);
    layout.mBlocks[kCemetery].mDistrict = 1;
    FurnishAmenityLand(layout, 0, kSeed);
    EXPECT_TRUE(layout.mTrees.empty());
    EXPECT_TRUE(layout.mFootpaths.empty());
    EXPECT_TRUE(layout.mWalls.empty());
    FurnishAmenityLand(layout, 1, kSeed);
    EXPECT_FALSE(layout.mTrees.empty());
    EXPECT_EQ(layout.mWalls.size(), 1U);
}
