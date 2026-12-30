#include "Blocks/BlockCorners.hpp"

#include "Geometry/Grid.hpp"
#include "Geometry/Polygon.hpp"
#include "Geometry/Predicates.hpp"
#include "Geometry/Rings.hpp"
#include "Growth/Directions.hpp"
#include "Layout/Layout.hpp"
#include "Layout/LayoutCheck.hpp"
#include "Layout/StreetLand.hpp"
#include "Rules/Facts.hpp"

#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <format>
#include <optional>
#include <span>
#include <string>
#include <vector>

// The corners of Blocks made by hand: which are cut off, how far, and where a small square takes
// the place of a sharp one.

using CityGrammar::Detail::AmenityKind;
using CityGrammar::Detail::CornerLand;
using CityGrammar::Detail::CornerLandKind;
using CityGrammar::Detail::CutBlockCorners;
using CityGrammar::Detail::GridPoint;
using CityGrammar::Detail::GuToMetres;
using CityGrammar::Detail::kMaxCrownRadiusM;
using CityGrammar::Detail::kMinCrownRadiusM;
using CityGrammar::Detail::kSmallSquareTreesAt;
using CityGrammar::Detail::kSmallSquareWidthM;
using CityGrammar::Detail::kStraightSideGu;
using CityGrammar::Detail::Layout;
using CityGrammar::Detail::MetresToGu;
using CityGrammar::Detail::PointM;
using CityGrammar::Detail::Ring;
using CityGrammar::Detail::Rings;
using CityGrammar::Detail::ToGrid;
using CityGrammar::Detail::ToMetres;
using CityGrammar::Detail::Tree;
using CityGrammar::Detail::TwiceAreaToSquareMetres;
using CityGrammar::Detail::TwiceSignedArea;

namespace {

// What rounding the new points to the grid may move a length or a distance by, in metres.
constexpr double kRoundingM = 0.002;

constexpr std::uint64_t kSeed = 7;

// The half width of the streets along the edges of a Block made by hand, in metres.
constexpr double kHalfWidthM = 6.0;

// A Layout of one Phase and one District of `tenements`, whose one Block is `ring`, given
// counter-clockwise in metres, with a street along each edge that `streets` names, or along every
// edge when it is empty: its centre line is the edge, which is all that tells whether an edge lies
// at a street.
Layout HandMade(std::span<const PointM> ring, std::vector<bool> streets = {}) {
    Ring points;
    for (const PointM& point : ring) {
        points.push_back(ToGrid(point));
    }
    Rings area{points};
    CityGrammar::Detail::MakeCanonicalArea(area);
    Layout layout;
    layout.mPhases.push_back({.mEra = "Gründerzeit", .mRank = "big_city"});
    layout.mDistricts.push_back(
        {.mOutline = area, .mEra = "Gründerzeit", .mDistrictKind = "tenements", .mPhase = 0});
    layout.mBlocks.push_back({.mDistrict = 0, .mArea = area});
    for (std::size_t edge = 0; edge < points.size(); ++edge) {
        if (streets.empty() || streets[edge]) {
            layout.mStreets.push_back(
                {.mCentreLine = {points[edge], points[(edge + 1) % points.size()]},
                 .mHalfWidthGu = MetresToGu(kHalfWidthM)});
        }
    }
    layout.mCentre = points.front();
    return layout;
}

double SquareMetresOf(std::span<const Ring> area) {
    return TwiceAreaToSquareMetres(TwiceSignedArea(area));
}

// The Block's area and that of the Corner land together.
double CoveredSquareM(const Layout& layout) {
    double squareM = SquareMetresOf(layout.mBlocks.front().mArea);
    for (const CornerLand& land : layout.mCornerLand) {
        squareM += SquareMetresOf(land.mArea);
    }
    return squareM;
}

// How a corner was cut off: how far the cut lies from the corner, at right angles, how long the new
// edge is, and how far its ends lie from the corner along the sides.
struct Cut {
    CornerLandKind mKind = CornerLandKind::CutOff;
    double mFromCornerM = 0.0;
    double mEdgeM = 0.0;
    double mFirstSideM = 0.0;
    double mSecondSideM = 0.0;
};

// The cut at `corner`: that of the piece of Corner land with a point there; std::nullopt when none
// has one.
std::optional<Cut> CutAt(const Layout& layout, const PointM& corner) {
    const GridPoint at = ToGrid(corner);
    for (const CornerLand& land : layout.mCornerLand) {
        const Ring& ring = land.mArea.front();
        const auto found = std::ranges::find(ring, at);
        if (found == ring.end()) {
            continue;
        }
        const std::size_t size = ring.size();
        // The piece turns sharply only at the corner and at the two ends of the new edge. Any other
        // point of it is one where rounding bends a side.
        const auto turnsSharply = [&](std::size_t i) {
            const GridPoint& before = ring[(i + size - 1) % size];
            const GridPoint& after = ring[(i + 1) % size];
            return CityGrammar::Detail::TurnsSharply({.mEast = ring[i].mEast - before.mEast,
                                                      .mNorth = ring[i].mNorth - before.mNorth},
                                                     {.mEast = after.mEast - ring[i].mEast,
                                                      .mNorth = after.mNorth - ring[i].mNorth}) !=
                   CityGrammar::Detail::SharpTurn::None;
        };
        const auto index = static_cast<std::size_t>(found - ring.begin());
        std::size_t firstAt = (index + size - 1) % size;
        while (firstAt != index && !turnsSharply(firstAt)) {
            firstAt = (firstAt + size - 1) % size;
        }
        std::size_t secondAt = (index + 1) % size;
        while (secondAt != index && !turnsSharply(secondAt)) {
            secondAt = (secondAt + 1) % size;
        }
        if (firstAt == index || secondAt == index) {
            continue;
        }
        const PointM first = ToMetres(ring[firstAt]);
        const PointM second = ToMetres(ring[secondAt]);
        const double edgeM = CityGrammar::Detail::DistanceBetweenM(first, second);
        // Twice the triangle's area over the edge is its height.
        const double twiceSquareM =
            ((first.mEastM - corner.mEastM) * (second.mNorthM - corner.mNorthM)) -
            ((second.mEastM - corner.mEastM) * (first.mNorthM - corner.mNorthM));
        return Cut{.mKind = land.mKind,
                   .mFromCornerM = std::abs(twiceSquareM) / edgeM,
                   .mEdgeM = edgeM,
                   .mFirstSideM = CityGrammar::Detail::DistanceBetweenM(corner, first),
                   .mSecondSideM = CityGrammar::Detail::DistanceBetweenM(corner, second)};
    }
    return std::nullopt;
}

// Whether the Block of `layout` still has its point at `corner`.
bool BlockKeeps(const Layout& layout, const PointM& corner) {
    const Ring& ring = layout.mBlocks.front().mArea.front();
    return std::ranges::find(ring, ToGrid(corner)) != ring.end();
}

// Checks that `corner` was cut off as a CutOff piece, `fromCornerM` from it with an edge of
// `edgeM`, each to `withinM`, and that the Block lost the point.
void ExpectCut(const Layout& layout, const PointM& corner, double fromCornerM, double edgeM,
               double withinM = kRoundingM) {
    SCOPED_TRACE(std::format("corner ({}, {})", corner.mEastM, corner.mNorthM));
    const std::optional<Cut> cut = CutAt(layout, corner);
    ASSERT_TRUE(cut.has_value());
    EXPECT_EQ(cut->mKind, CornerLandKind::CutOff);
    EXPECT_NEAR(cut->mFromCornerM, fromCornerM, withinM);
    EXPECT_NEAR(cut->mEdgeM, edgeM, withinM);
    // At right angles to the line that halves the angle: as far along both sides.
    EXPECT_NEAR(cut->mFirstSideM, cut->mSecondSideM, kRoundingM);
    EXPECT_FALSE(BlockKeeps(layout, corner));
}

// Checks that `corner` is still a point of the Block and lost nothing.
void ExpectKept(const Layout& layout, const PointM& corner) {
    SCOPED_TRACE(std::format("corner ({}, {})", corner.mEastM, corner.mNorthM));
    EXPECT_FALSE(CutAt(layout, corner).has_value());
    EXPECT_TRUE(BlockKeeps(layout, corner));
}

// Runs CutBlockCorners on `layout` and checks what holds for every Block: the Block and its Corner
// land cover what the Block covered, and CheckLayout finds no mistake in the data or the overlaps.
void CutAndCheck(Layout& layout) {
    const double beforeSquareM = CoveredSquareM(layout);
    CutBlockCorners(layout, 0, kSeed);
    EXPECT_NEAR(CoveredSquareM(layout), beforeSquareM, 0.05);
    for (const auto& mistake : CityGrammar::Detail::CheckLayout(layout)) {
        ADD_FAILURE() << CityGrammar::Detail::Describe(mistake);
    }
}

// The point `lengthM` from the origin in the direction whose cosine and sine are `cosine` and
// `sine`.
PointM Along(double lengthM, double cosine, double sine) {
    return {.mEastM = lengthM * cosine, .mNorthM = lengthM * sine};
}

constexpr double kCos40 = 0.766044443118978;
constexpr double kSin40 = 0.6427876096865393;
constexpr double kCos30 = 0.8660254037844387;
constexpr double kTan20 = 0.36397023426620234;
constexpr double kTan30 = 0.5773502691896257;
constexpr double kTan60 = 1.7320508075688772;
constexpr double kTan15 = 0.2679491924311227;
constexpr double kCos15 = 0.9659258262890683;
constexpr double kSin15 = 0.25881904510252074;

} // namespace

TEST(CutBlockCorners, CutsOffTheCornersOfARectangle3MetresFromEachCorner) {
    const std::vector<PointM> ring = {{.mEastM = 0.0, .mNorthM = 0.0},
                                      {.mEastM = 100.0, .mNorthM = 0.0},
                                      {.mEastM = 100.0, .mNorthM = 60.0},
                                      {.mEastM = 0.0, .mNorthM = 60.0}};
    Layout layout = HandMade(ring);
    ASSERT_NO_FATAL_FAILURE(CutAndCheck(layout));
    ASSERT_EQ(layout.mCornerLand.size(), 4U);
    for (const PointM& corner : ring) {
        // A right angle: 3 m, and an edge twice as long.
        ExpectCut(layout, corner, 3.0, 6.0);
    }
    EXPECT_EQ(layout.mBlocks.front().mArea.front().size(), 8U);
    EXPECT_TRUE(layout.mTrees.empty());
}

TEST(CutBlockCorners, CutsOffACornerOf60DegreesSoThatItsNewEdgeIs8Point5Metres) {
    // 60° at the origin, 120° at the last corner.
    const PointM last{.mEastM = 100.0 * kTan30, .mNorthM = 100.0};
    const std::vector<PointM> ring = {{.mEastM = 0.0, .mNorthM = 0.0},
                                      {.mEastM = 200.0, .mNorthM = 0.0},
                                      {.mEastM = 200.0, .mNorthM = 100.0},
                                      last};
    Layout layout = HandMade(ring);
    ASSERT_NO_FATAL_FAILURE(CutAndCheck(layout));
    ASSERT_EQ(layout.mCornerLand.size(), 4U);
    // 7.5 m would make an edge of 8.66 m, so the cut moves towards the corner.
    ExpectCut(layout, ring[0], 8.5 / (2.0 * kTan30), 8.5);
    ExpectCut(layout, ring[1], 3.0, 6.0);
    ExpectCut(layout, ring[2], 3.0, 6.0);
    // A turn of 60°: 3 m would make an edge of 10.4 m.
    ExpectCut(layout, last, 8.5 / (2.0 * kTan60), 8.5);
}

TEST(CutBlockCorners, CutsOffACornerOf40DegreesAndLeavesOneOf150DegreesAlone) {
    // 40° at the origin and 150° at the last corner, whose side to the origin is 30 m long. The
    // Block is too small for a small square.
    const PointM last = Along(30.0, kCos40, kSin40);
    const PointM third{.mEastM = 100.0,
                       .mNorthM = last.mNorthM + ((100.0 - last.mEastM) * 0.17632698070846498)};
    const std::vector<PointM> ring = {
        {.mEastM = 0.0, .mNorthM = 0.0}, {.mEastM = 100.0, .mNorthM = 0.0}, third, last};
    Layout layout = HandMade(ring);
    ASSERT_LT(SquareMetresOf(layout.mBlocks.front().mArea),
              static_cast<double>(CityGrammar::Detail::kSmallSquareLeastRestSquareM));
    ASSERT_NO_FATAL_FAILURE(CutAndCheck(layout));
    ASSERT_EQ(layout.mCornerLand.size(), 3U);
    // 15 m would make an edge of 10.9 m.
    ExpectCut(layout, ring[0], 8.5 / (2.0 * kTan20), 8.5);
    ExpectCut(layout, ring[1], 3.0, 6.0);
    // 80°: an edge of twice 3 m times the tangent of 40°.
    ExpectCut(layout, third, 3.0, 2.0 * 3.0 * 0.8390996311772799);
    ExpectKept(layout, last);
}

TEST(CutBlockCorners, LeavesAnInwardCornerAlone) {
    const std::vector<PointM> ring = {
        {.mEastM = 0.0, .mNorthM = 0.0},    {.mEastM = 100.0, .mNorthM = 0.0},
        {.mEastM = 100.0, .mNorthM = 50.0}, {.mEastM = 50.0, .mNorthM = 50.0},
        {.mEastM = 50.0, .mNorthM = 100.0}, {.mEastM = 0.0, .mNorthM = 100.0}};
    Layout layout = HandMade(ring);
    ASSERT_NO_FATAL_FAILURE(CutAndCheck(layout));
    EXPECT_EQ(layout.mCornerLand.size(), 5U);
    ExpectKept(layout, ring[3]);
    for (const std::size_t corner : {0U, 1U, 2U, 4U, 5U}) {
        ExpectCut(layout, ring[corner], 3.0, 6.0);
    }
}

TEST(CutBlockCorners, LeavesACornerAloneWhereASideWouldBecomeShorterThan10Metres) {
    // The short sides are 18 m: cut at both ends, 4.24 m each, 9.5 m would be left. At 19 m, 10.5.
    for (const double shortM : {18.0, 19.0}) {
        SCOPED_TRACE(shortM);
        const std::vector<PointM> ring = {{.mEastM = 0.0, .mNorthM = 0.0},
                                          {.mEastM = 100.0, .mNorthM = 0.0},
                                          {.mEastM = 100.0, .mNorthM = shortM},
                                          {.mEastM = 0.0, .mNorthM = shortM}};
        Layout layout = HandMade(ring);
        ASSERT_NO_FATAL_FAILURE(CutAndCheck(layout));
        if (shortM < 19.0) {
            EXPECT_TRUE(layout.mCornerLand.empty());
            for (const PointM& corner : ring) {
                ExpectKept(layout, corner);
            }
        } else {
            EXPECT_EQ(layout.mCornerLand.size(), 4U);
        }
    }
}

TEST(CutBlockCorners, CutsOffACornerWhoseSideOnlyRoundingBends) {
    // Points 5 m from the first corner on both of its sides, where the ends of two streets met: up
    // to kStraightSideGu off the straight line they bend no side, and one grid unit more does.
    const std::vector<PointM> corners = {{.mEastM = 0.0, .mNorthM = 0.0},
                                         {.mEastM = 100.0, .mNorthM = 0.0},
                                         {.mEastM = 100.0, .mNorthM = 60.0},
                                         {.mEastM = 0.0, .mNorthM = 60.0}};
    for (const std::int64_t offGu : {kStraightSideGu, -kStraightSideGu, kStraightSideGu + 1}) {
        SCOPED_TRACE(std::format("{} grid units off", offGu));
        const double offM = GuToMetres(offGu);
        const std::vector<PointM> ring = {corners[0], {.mEastM = 5.0, .mNorthM = offM},
                                          corners[1], corners[2],
                                          corners[3], {.mEastM = offM, .mNorthM = 5.0}};
        Layout layout = HandMade(ring);
        ASSERT_NO_FATAL_FAILURE(CutAndCheck(layout));
        for (const std::size_t corner : {1U, 2U, 3U}) {
            ExpectCut(layout, corners[corner], 3.0, 6.0);
        }
        if (offGu > kStraightSideGu) {
            ExpectKept(layout, corners[0]);
        } else {
            // The cut ends on the Block's edges, which lie off the straight sides by up to offM.
            ExpectCut(layout, corners[0], 3.0, 6.0, kRoundingM + (2.0 * std::abs(offM)));
        }
    }
}

TEST(CutBlockCorners, CutsThroughAPointWhereOnlyRoundingBendsTheSide) {
    // The points lie 2 m from the corner, nearer than the cut: they go to the Corner land.
    const std::vector<PointM> ring = {
        {.mEastM = 0.0, .mNorthM = 0.0},   {.mEastM = 2.0, .mNorthM = GuToMetres(1)},
        {.mEastM = 100.0, .mNorthM = 0.0}, {.mEastM = 100.0, .mNorthM = 60.0},
        {.mEastM = 0.0, .mNorthM = 60.0},  {.mEastM = GuToMetres(-1), .mNorthM = 2.0}};
    Layout layout = HandMade(ring);
    ASSERT_NO_FATAL_FAILURE(CutAndCheck(layout));
    ASSERT_EQ(layout.mCornerLand.size(), 4U);
    ExpectCut(layout, ring[0], 3.0, 6.0);
    for (const std::size_t passed : {1U, 5U}) {
        EXPECT_FALSE(BlockKeeps(layout, ring[passed]));
        EXPECT_TRUE(std::ranges::any_of(layout.mCornerLand, [&](const CornerLand& land) {
            const Ring& piece = land.mArea.front();
            return std::ranges::find(piece, ToGrid(ring[passed])) != piece.end();
        }));
    }
}

TEST(CutBlockCorners, EndsAPointedBlockInASmallSquareWhereOnlyRoundingBendsItsSide) {
    // 30° at the origin. The point 16 m from it, one grid unit off the side, lies before the cut,
    // which is 46 m along the side.
    const std::vector<PointM> ring = {{.mEastM = 0.0, .mNorthM = 0.0},
                                      {.mEastM = 16.0, .mNorthM = GuToMetres(1)},
                                      {.mEastM = 200.0, .mNorthM = 0.0},
                                      Along(200.0, kCos30, 0.5)};
    Layout layout = HandMade(ring);
    ASSERT_NO_FATAL_FAILURE(CutAndCheck(layout));
    const std::optional<Cut> square = CutAt(layout, ring[0]);
    ASSERT_TRUE(square.has_value());
    EXPECT_EQ(square->mKind, CornerLandKind::SmallSquare);
    EXPECT_NEAR(square->mEdgeM, kSmallSquareWidthM, kRoundingM);
    EXPECT_EQ(layout.mTrees.size(), kSmallSquareTreesAt.size());
}

TEST(CutBlockCorners, EndsASideWhereItsStreetEnds) {
    // The first side runs on straight 8 m from the corner, but only those 8 m lie at a street. So
    // the side there is 8 m long, too short.
    const std::vector<PointM> ring = {{.mEastM = 0.0, .mNorthM = 0.0},
                                      {.mEastM = 8.0, .mNorthM = GuToMetres(1)},
                                      {.mEastM = 100.0, .mNorthM = 0.0},
                                      {.mEastM = 100.0, .mNorthM = 60.0},
                                      {.mEastM = 0.0, .mNorthM = 60.0}};
    Layout layout = HandMade(ring, {true, false, true, true, true});
    ASSERT_NO_FATAL_FAILURE(CutAndCheck(layout));
    ExpectKept(layout, ring[0]);
    ExpectKept(layout, ring[2]);
    ExpectCut(layout, ring[3], 3.0, 6.0);
    ExpectCut(layout, ring[4], 3.0, 6.0);
}

TEST(CutBlockCorners, LeavesACornerAloneWithoutAStreetOnBothSides) {
    const std::vector<PointM> ring = {{.mEastM = 0.0, .mNorthM = 0.0},
                                      {.mEastM = 100.0, .mNorthM = 0.0},
                                      {.mEastM = 100.0, .mNorthM = 60.0},
                                      {.mEastM = 0.0, .mNorthM = 60.0}};
    // No street along the edge from the second corner to the third.
    Layout layout = HandMade(ring, {true, false, true, true});
    ASSERT_NO_FATAL_FAILURE(CutAndCheck(layout));
    EXPECT_EQ(layout.mCornerLand.size(), 2U);
    ExpectCut(layout, ring[0], 3.0, 6.0);
    ExpectKept(layout, ring[1]);
    ExpectKept(layout, ring[2]);
    ExpectCut(layout, ring[3], 3.0, 6.0);
}

TEST(CutBlockCorners, EndsASharplyPointedBlockInASmallSquareWithTwoTrees) {
    // 30° at the origin, 75° at the other two corners.
    const std::vector<PointM> ring = {{.mEastM = 0.0, .mNorthM = 0.0},
                                      {.mEastM = 200.0, .mNorthM = 0.0},
                                      Along(200.0, kCos30, 0.5)};
    Layout layout = HandMade(ring);
    ASSERT_NO_FATAL_FAILURE(CutAndCheck(layout));
    const std::optional<Cut> square = CutAt(layout, ring[0]);
    ASSERT_TRUE(square.has_value());
    EXPECT_EQ(square->mKind, CornerLandKind::SmallSquare);
    // Where the Block is 24 m wide.
    const double fromCornerM = kSmallSquareWidthM / 2.0 / kTan15;
    EXPECT_NEAR(square->mFromCornerM, fromCornerM, kRoundingM);
    EXPECT_NEAR(square->mEdgeM, kSmallSquareWidthM, kRoundingM);
    EXPECT_NEAR(square->mFirstSideM, square->mSecondSideM, kRoundingM);
    EXPECT_EQ(layout.mCornerLand.front().mKind, CornerLandKind::SmallSquare);
    // The two corners the small square leaves are cut off too, and so are the other two: four
    // pieces besides the square.
    EXPECT_EQ(layout.mCornerLand.size(), 5U);
    EXPECT_EQ(
        std::ranges::count(layout.mCornerLand, CornerLandKind::SmallSquare, &CornerLand::mKind), 1);
    ExpectCut(layout, ring[1], 3.0, 2.0 * 3.0 * 0.7673269879789604);
    ExpectCut(layout, ring[2], 3.0, 2.0 * 3.0 * 0.7673269879789604);
    // The trees, on the line that halves the angle, whose direction is that of 15°.
    ASSERT_EQ(layout.mTrees.size(), kSmallSquareTreesAt.size());
    for (std::size_t i = 0; i < layout.mTrees.size(); ++i) {
        const Tree& tree = layout.mTrees[i];
        const PointM expected = Along(kSmallSquareTreesAt[i] * fromCornerM, kCos15, kSin15);
        const PointM place = ToMetres(tree.mPlace);
        EXPECT_NEAR(place.mEastM, expected.mEastM, kRoundingM);
        EXPECT_NEAR(place.mNorthM, expected.mNorthM, kRoundingM);
        EXPECT_GE(tree.mCrownRadiusGu, MetresToGu(kMinCrownRadiusM));
        EXPECT_LE(tree.mCrownRadiusGu, MetresToGu(kMaxCrownRadiusM));
    }
    // From chance: another seed, other crowns.
    Layout other = HandMade(ring);
    CutBlockCorners(other, 0, kSeed + 1);
    ASSERT_EQ(other.mTrees.size(), layout.mTrees.size());
    EXPECT_NE(other.mTrees[0].mCrownRadiusGu, layout.mTrees[0].mCrownRadiusGu);
    EXPECT_EQ(other.mCornerLand, layout.mCornerLand);
}

TEST(CutBlockCorners, GivesASmallSquareOnlyAtTheSharpestCorner) {
    // 40° at the origin and 35° at the second corner: the square goes to the second.
    const double sin35 = 0.573576436351046;
    const double cos35 = 0.8191520442889918;
    // The third corner, where the sides from the origin at 40° and from (300, 0) at 145° meet.
    const double fromOriginM = 300.0 * sin35 / 0.9659258262890683;
    const std::vector<PointM> ring = {{.mEastM = 0.0, .mNorthM = 0.0},
                                      {.mEastM = 300.0, .mNorthM = 0.0},
                                      Along(fromOriginM, kCos40, kSin40)};
    ASSERT_NEAR(CityGrammar::Detail::DistanceBetweenM(ring[1], ring[2]) * cos35,
                300.0 - ring[2].mEastM, 1e-6);
    Layout layout = HandMade(ring);
    ASSERT_NO_FATAL_FAILURE(CutAndCheck(layout));
    ASSERT_EQ(
        std::ranges::count(layout.mCornerLand, CornerLandKind::SmallSquare, &CornerLand::mKind), 1);
    const std::optional<Cut> square = CutAt(layout, ring[1]);
    ASSERT_TRUE(square.has_value());
    EXPECT_EQ(square->mKind, CornerLandKind::SmallSquare);
    const std::optional<Cut> other = CutAt(layout, ring[0]);
    ASSERT_TRUE(other.has_value());
    EXPECT_EQ(other->mKind, CornerLandKind::CutOff);
}

TEST(CutBlockCorners, GivesNoSmallSquareWhereTheCutWouldLieMoreThan70MetresFromTheCorner) {
    // 15°: the Block is 24 m wide 91 m from the corner. It is cut off 15 m from it instead.
    const std::vector<PointM> ring = {{.mEastM = 0.0, .mNorthM = 0.0},
                                      {.mEastM = 400.0, .mNorthM = 0.0},
                                      Along(400.0, kCos15, kSin15)};
    Layout layout = HandMade(ring);
    ASSERT_NO_FATAL_FAILURE(CutAndCheck(layout));
    EXPECT_EQ(
        std::ranges::count(layout.mCornerLand, CornerLandKind::SmallSquare, &CornerLand::mKind), 0);
    EXPECT_TRUE(layout.mTrees.empty());
    ExpectCut(layout, ring[0], 15.0, 2.0 * 15.0 * 0.13165249758739583);
}

TEST(CutBlockCorners, GivesNoSmallSquareWhereLessThan2500SquareMetresWouldBeLeft) {
    // 40° between sides of 60 m: about 1160 m². The cut would lie 33 m from the corner.
    const std::vector<PointM> ring = {{.mEastM = 0.0, .mNorthM = 0.0},
                                      {.mEastM = 60.0, .mNorthM = 0.0},
                                      Along(60.0, kCos40, kSin40)};
    Layout layout = HandMade(ring);
    ASSERT_NO_FATAL_FAILURE(CutAndCheck(layout));
    EXPECT_EQ(
        std::ranges::count(layout.mCornerLand, CornerLandKind::SmallSquare, &CornerLand::mKind), 0);
    ExpectCut(layout, ring[0], 8.5 / (2.0 * kTan20), 8.5);
    // The same corner on a Block twice as large gets one.
    const std::vector<PointM> larger = {{.mEastM = 0.0, .mNorthM = 0.0},
                                        {.mEastM = 120.0, .mNorthM = 0.0},
                                        Along(120.0, kCos40, kSin40)};
    Layout largerLayout = HandMade(larger);
    ASSERT_NO_FATAL_FAILURE(CutAndCheck(largerLayout));
    EXPECT_EQ(std::ranges::count(largerLayout.mCornerLand, CornerLandKind::SmallSquare,
                                 &CornerLand::mKind),
              1);
}

TEST(CutBlockCorners, LeavesTheCornersOfABlockWithAnAmenity) {
    const std::vector<PointM> ring = {{.mEastM = 0.0, .mNorthM = 0.0},
                                      {.mEastM = 100.0, .mNorthM = 0.0},
                                      Along(100.0, kCos30, 0.5)};
    Layout layout = HandMade(ring);
    layout.mBlocks.front().mAmenity = AmenityKind::Green;
    const Layout before = layout;
    CutBlockCorners(layout, 0, kSeed);
    EXPECT_EQ(layout, before);
}

TEST(CutBlockCorners, LeavesTheCornersOfABlockWithAHole) {
    const std::vector<PointM> ring = {{.mEastM = 0.0, .mNorthM = 0.0},
                                      {.mEastM = 100.0, .mNorthM = 0.0},
                                      {.mEastM = 100.0, .mNorthM = 60.0},
                                      {.mEastM = 0.0, .mNorthM = 60.0}};
    Layout layout = HandMade(ring);
    Rings area = layout.mBlocks.front().mArea;
    area.push_back(
        {ToGrid({.mEastM = 40.0, .mNorthM = 20.0}), ToGrid({.mEastM = 40.0, .mNorthM = 40.0}),
         ToGrid({.mEastM = 60.0, .mNorthM = 40.0}), ToGrid({.mEastM = 60.0, .mNorthM = 20.0})});
    CityGrammar::Detail::MakeCanonicalArea(area);
    ASSERT_EQ(area.size(), 2U);
    layout.mBlocks.front().mArea = area;
    const Layout before = layout;
    CutBlockCorners(layout, 0, kSeed);
    EXPECT_EQ(layout, before);
}

TEST(CutBlockCorners, LeavesTheCornersOfABlockThatALotOpenLandOrAWallLineNames) {
    const std::vector<PointM> ring = {{.mEastM = 0.0, .mNorthM = 0.0},
                                      {.mEastM = 100.0, .mNorthM = 0.0},
                                      {.mEastM = 100.0, .mNorthM = 60.0},
                                      {.mEastM = 0.0, .mNorthM = 60.0}};
    // Without a name, its corners are cut off.
    Layout unnamed = HandMade(ring);
    CutBlockCorners(unnamed, 0, kSeed);
    EXPECT_EQ(unnamed.mCornerLand.size(), 4U);
    for (std::size_t name = 0; name < 3; ++name) {
        SCOPED_TRACE(std::format("name {}", name));
        Layout layout = HandMade(ring);
        if (name == 0) {
            layout.mLots.push_back({.mBlock = 0, .mArea = layout.mBlocks.front().mArea});
        } else if (name == 1) {
            layout.mOpenLand.push_back({.mBlock = 0, .mArea = layout.mBlocks.front().mArea});
        } else {
            layout.mWalls.push_back({.mBlock = 0, .mLine = {ToGrid(ring[0]), ToGrid(ring[1])}});
        }
        const Layout before = layout;
        CutBlockCorners(layout, 0, kSeed);
        EXPECT_EQ(layout, before);
    }
}

TEST(CutBlockCorners, LeavesTheCornersOfABlockWithASideBeyondTheLimit) {
    using CityGrammar::Detail::kLongestCornerSideGu;
    // Just within the limit, the corners are cut off; one grid unit beyond it, they aren't.
    for (const std::int64_t extraGu : {std::int64_t{0}, std::int64_t{1}}) {
        SCOPED_TRACE(std::format("{} grid units beyond", extraGu));
        const double eastM = GuToMetres(kLongestCornerSideGu + extraGu);
        const std::vector<PointM> ring = {{.mEastM = 0.0, .mNorthM = 0.0},
                                          {.mEastM = eastM, .mNorthM = 0.0},
                                          {.mEastM = eastM, .mNorthM = 60.0},
                                          {.mEastM = 0.0, .mNorthM = 60.0}};
        Layout layout = HandMade(ring);
        CutBlockCorners(layout, 0, kSeed);
        EXPECT_EQ(layout.mCornerLand.size(), extraGu == 0 ? 4U : 0U);
    }
}

TEST(CutBlockCorners, LeavesTheCornersOfTheBlocksOfAnOlderPhase) {
    const std::vector<PointM> ring = {{.mEastM = 0.0, .mNorthM = 0.0},
                                      {.mEastM = 100.0, .mNorthM = 0.0},
                                      {.mEastM = 100.0, .mNorthM = 60.0},
                                      {.mEastM = 0.0, .mNorthM = 60.0}};
    Layout layout = HandMade(ring);
    layout.mPhases.push_back({.mEra = "Gründerzeit", .mRank = "big_city"});
    const Layout before = layout;
    CutBlockCorners(layout, 0, kSeed);
    EXPECT_EQ(layout, before);
}

TEST(CutBlockCorners, TreatsCornerLandAsLandOfTheStreets) {
    const std::vector<PointM> ring = {{.mEastM = 0.0, .mNorthM = 0.0},
                                      {.mEastM = 200.0, .mNorthM = 0.0},
                                      Along(200.0, kCos30, 0.5)};
    Layout layout = HandMade(ring);
    CutBlockCorners(layout, 0, kSeed);
    ASSERT_FALSE(layout.mCornerLand.empty());
    const std::optional<Rings> streets = CityGrammar::Detail::StreetLand(layout.mStreets);
    const std::optional<Rings> all = CityGrammar::Detail::StreetLandOf(layout);
    ASSERT_TRUE(streets.has_value());
    ASSERT_TRUE(all.has_value());
    // The small square lies beside the streets, wider than they are.
    const double addedSquareM = SquareMetresOf(*all) - SquareMetresOf(*streets);
    EXPECT_GT(addedSquareM, 100.0);
    // Without Corner land, the land of the streets of a Layout is StreetLand.
    layout.mCornerLand.clear();
    EXPECT_EQ(CityGrammar::Detail::StreetLandOf(layout), streets);
}
