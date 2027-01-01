#include "Growth/BesideOlderRoads.hpp"

#include "Geometry/Grid.hpp"
#include "Geometry/Polygon.hpp"
#include "Growth/ConvexPieces.hpp"
#include "Layout/Layout.hpp"

#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <vector>

// How new land keeps beside an older road, on land made by hand. The road runs east along the
// southern edge of the land, so an edge beside it lies kShortOfOlderM north of it.

using CityGrammar::Detail::FindDefect;
using CityGrammar::Detail::Footprint;
using CityGrammar::Detail::GridPoint;
using CityGrammar::Detail::GuToMetres;
using CityGrammar::Detail::kShortOfOlderM;
using CityGrammar::Detail::LandBeside;
using CityGrammar::Detail::MetresToGu;
using CityGrammar::Detail::NewLand;
using CityGrammar::Detail::OlderRoads;
using CityGrammar::Detail::Path;
using CityGrammar::Detail::Ring;
using CityGrammar::Detail::Street;

namespace {

const std::int64_t kRoadHalfGu = MetresToGu(6.0);
const std::int64_t kBesideHalfGu = MetresToGu(7.0);
const std::int64_t kOtherHalfGu = MetresToGu(4.0);

GridPoint AtM(double eastM, double northM) {
    return {MetresToGu(eastM), MetresToGu(northM)};
}

// Land of `ring`, a street along every edge.
NewLand LandOf(const Ring& ring) {
    NewLand land{.mRing = ring};
    land.mEdges.assign(ring.size(), {.mHalfWidthGu = kOtherHalfGu});
    return land;
}

// `land` moved beside older roads along `lines`, each of which a Main Street takes over whole.
LandBeside BesideRoads(const NewLand& land, const std::vector<Path>& lines) {
    std::vector<Street> streets;
    for (const Path& line : lines) {
        streets.push_back({.mCentreLine = line, .mHalfWidthGu = kRoadHalfGu});
    }
    OlderRoads roads(streets, {});
    for (std::size_t i = 0; i < lines.size(); ++i) {
        roads.Add({.mLine = lines[i], .mOlder = i});
    }
    std::optional<LandBeside> beside = roads.Beside(land, kBesideHalfGu);
    EXPECT_TRUE(beside.has_value());
    return beside.value_or(LandBeside{});
}

bool HasPoint(const LandBeside& beside, const GridPoint& point) {
    return std::ranges::find(beside.mLand.mRing, point) != beside.mLand.mRing.end();
}

} // namespace

TEST(BesideOlderRoads, TheStreetBesideARoadMeetsItAtTheFirstPointBetweenItsEnds) {
    const Path road = {AtM(0, 0), AtM(60, 0), AtM(120, 0), AtM(200, 0)};
    const LandBeside beside = BesideRoads(
        LandOf({road[0], road[1], road[2], road[3], AtM(200, 150), AtM(0, 150)}), {road});
    EXPECT_EQ(beside.mLand.mRing,
              (Ring{AtM(0, kShortOfOlderM), AtM(60, 0), AtM(120, kShortOfOlderM),
                    AtM(200, kShortOfOlderM), AtM(200, 150), AtM(0, 150)}));
    ASSERT_EQ(beside.mStreets.size(), 1U);
    EXPECT_EQ(beside.mStreets[0].mStreet.mCentreLine,
              (Path{AtM(0, kShortOfOlderM), AtM(60, 0), AtM(120, kShortOfOlderM),
                    AtM(200, kShortOfOlderM)}));
    EXPECT_EQ(beside.mStreets[0].mStreet.mHalfWidthGu, kBesideHalfGu);
    EXPECT_EQ(beside.mStreets[0].mLink.mHalfWidthGu, kRoadHalfGu - MetresToGu(kShortOfOlderM));
}

TEST(BesideOlderRoads, TheStreetBesideARoadMeetsItNotNearerAnEndThanHalfItsWidth) {
    // Met 3 m from its start, the street beside the road would turn across it there, onto the
    // houses of the old edge beside the border street (#306). It meets the road at 120 m instead.
    const Path nearStart = {AtM(0, 0), AtM(3, 0), AtM(120, 0), AtM(200, 0)};
    const LandBeside start = BesideRoads(LandOf({nearStart[0], nearStart[1], nearStart[2],
                                                 nearStart[3], AtM(200, 150), AtM(0, 150)}),
                                         {nearStart});
    EXPECT_FALSE(HasPoint(start, AtM(3, 0)));
    EXPECT_TRUE(HasPoint(start, AtM(3, kShortOfOlderM)));
    EXPECT_TRUE(HasPoint(start, AtM(120, 0)));
    // The same at its end: with no other point between, it meets the road nowhere.
    const Path nearEnd = {AtM(0, 0), AtM(197, 0), AtM(200, 0)};
    const LandBeside end = BesideRoads(
        LandOf({nearEnd[0], nearEnd[1], nearEnd[2], AtM(200, 150), AtM(0, 150)}), {nearEnd});
    EXPECT_FALSE(HasPoint(end, AtM(197, 0)));
    EXPECT_TRUE(HasPoint(end, AtM(197, kShortOfOlderM)));
    // At just half the width from the start, it does meet it.
    const Path atHalf = {AtM(0, 0), {kBesideHalfGu, 0}, AtM(120, 0), AtM(200, 0)};
    const LandBeside half = BesideRoads(
        LandOf({atHalf[0], atHalf[1], atHalf[2], atHalf[3], AtM(200, 150), AtM(0, 150)}), {atHalf});
    EXPECT_TRUE(HasPoint(half, atHalf[1]));
}

TEST(BesideOlderRoads, TheStreetIsAsWideAsTheRoadWhereAWiderOneWouldCoverAnOlderBuilding) {
    // The road runs along the old edge: buildings stand on its other side, right at its land. The
    // new street beside it reached across the road onto them before.
    const std::int64_t wideGu = MetresToGu(11.0);
    const std::array<Street, 1> streets = {
        Street{.mCentreLine = {AtM(0, 0), AtM(120, 0), AtM(200, 0)}, .mHalfWidthGu = kRoadHalfGu}};
    const NewLand land = LandOf({AtM(0, 0), AtM(120, 0), AtM(200, 0), AtM(200, 150), AtM(0, 150)});
    const auto besideBuilding = [&](double northM) {
        const std::array<Footprint, 1> buildings = {
            Footprint{.mOutline = {AtM(50, northM - 10.0), AtM(62, northM - 10.0), AtM(62, northM),
                                   AtM(50, northM)}}};
        OlderRoads roads(streets, buildings);
        roads.Add({.mLine = streets[0].mCentreLine, .mOlder = 0});
        return roads.Beside(land, wideGu).value_or(LandBeside{});
    };
    const LandBeside narrow = besideBuilding(-GuToMetres(kRoadHalfGu));
    ASSERT_EQ(narrow.mStreets.size(), 1U);
    EXPECT_EQ(narrow.mStreets[0].mStreet.mHalfWidthGu, kRoadHalfGu);
    // So are the edges of the land along it, and no others.
    EXPECT_EQ(
        std::ranges::count_if(narrow.mLand.mEdges,
                              [](const auto& edge) { return edge.mHalfWidthGu == kRoadHalfGu; }),
        2);
    // A building out of the wider street's reach leaves the street as it is.
    const LandBeside wide = besideBuilding(-10.5);
    ASSERT_EQ(wide.mStreets.size(), 1U);
    EXPECT_EQ(wide.mStreets[0].mStreet.mHalfWidthGu, wideGu);
}

TEST(BesideOlderRoads, APointThatTheEndOfTheStreetPassesGoes) {
    // The western edge rises 1 m for every 2 m east, so the corner there moves 2 m east along it,
    // past the point of the road at 1 m. The street turned back to that point before (#306).
    const Path road = {AtM(0, 0), AtM(1, 0), AtM(120, 0), AtM(200, 0)};
    const LandBeside beside =
        BesideRoads(LandOf({road[0], road[1], road[2], road[3], AtM(200, 100)}), {road});
    EXPECT_FALSE(HasPoint(beside, AtM(1, kShortOfOlderM)));
    EXPECT_FALSE(FindDefect(beside.mLand.mRing).has_value());
    ASSERT_EQ(beside.mStreets.size(), 1U);
    const Path& line = beside.mStreets[0].mStreet.mCentreLine;
    EXPECT_TRUE(std::ranges::is_sorted(line, {}, &GridPoint::mEast));
}

TEST(BesideOlderRoads, TwoCornersThatMoveOntoOnePointBecomeOne) {
    // Two roads end 2 kShortOfOlderM apart, one north of the other, with an edge of the land
    // between their ends: both ends move to its middle. The land held that point twice before, with
    // an edge of no length between (#306).
    const Path first = {AtM(0, 0), AtM(100, 0)};
    const Path second = {AtM(100, 2.0 * kShortOfOlderM), AtM(200, 2.0 * kShortOfOlderM)};
    const LandBeside beside =
        BesideRoads(LandOf({first[0], first[1], second[0], second[1], AtM(200, 100), AtM(0, 100)}),
                    {first, second});
    EXPECT_FALSE(FindDefect(beside.mLand.mRing).has_value());
    ASSERT_EQ(beside.mLand.mRing.size(), 5U);
    ASSERT_EQ(beside.mLand.mEdges.size(), 5U);
    EXPECT_TRUE(HasPoint(beside, AtM(100, kShortOfOlderM)));
    // The edges on both sides of it lie beside a road.
    EXPECT_EQ(
        std::ranges::count_if(beside.mLand.mEdges,
                              [](const auto& edge) { return edge.mHalfWidthGu == kBesideHalfGu; }),
        2);
}

TEST(BesideOlderRoads, AnEndOfAStreetThatMovesOntoItsNextPointIsThatPoint) {
    // The street leaves the road at a right angle and holds the very point beside it where its end
    // moves to. It held that point twice before (#306).
    const std::array<Street, 1> streets = {
        Street{.mCentreLine = {AtM(0, 0), AtM(50, 0), AtM(200, 0)}, .mHalfWidthGu = kRoadHalfGu}};
    OlderRoads roads(streets, {});
    roads.Add({.mLine = streets[0].mCentreLine, .mOlder = 0});
    Path line = {AtM(50, 0), AtM(50, kShortOfOlderM), AtM(50, 100)};
    roads.MoveEndsBeside(line);
    EXPECT_EQ(line, (Path{AtM(50, kShortOfOlderM), AtM(50, 100)}));
}

TEST(BesideOlderRoads, AnEndPassesTheBendWhereItsStreetComesBackToTheRoad) {
    // A street leaves the road, gets further than kShortOfOlderM off it, comes back to 0.7 m, and
    // only then leaves the road's land. Its end stayed before that bend, so the street beside the
    // road crossed it there (#351, seed 33 of the village).
    const Path road = {AtM(-50, 0), AtM(0, 0), AtM(100, 0), AtM(200, 0)};
    const Path leaves = {AtM(0, 0), AtM(2, 2), AtM(5, 0.7), AtM(5, 150)};
    const std::array<Street, 1> streets = {
        Street{.mCentreLine = road, .mHalfWidthGu = kRoadHalfGu}};
    OlderRoads roads(streets, {});
    roads.Add({.mLine = road, .mOlder = 0});
    Path line = leaves;
    roads.MoveEndsBeside(line);
    EXPECT_EQ(line, (Path{AtM(5, kShortOfOlderM), AtM(5, 150)}));
    // The corner of the land moves to the same place, so the two streets meet there.
    const LandBeside beside = BesideRoads(
        LandOf({road[1], road[2], road[3], AtM(200, 150), leaves[3], leaves[2], leaves[1]}),
        {road});
    EXPECT_FALSE(FindDefect(beside.mLand.mRing).has_value());
    ASSERT_EQ(beside.mStreets.size(), 1U);
    EXPECT_EQ(beside.mStreets[0].mStreet.mCentreLine,
              (Path{line.front(), AtM(100, 0), AtM(200, kShortOfOlderM)}));
}

TEST(BesideOlderRoads, AnEndStaysAtTheFirstPlaceOffTheRoadWhereItsStreetComesBackOnlyFurtherOn) {
    const std::array<Street, 1> streets = {
        Street{.mCentreLine = {AtM(0, 0), AtM(100, 0), AtM(200, 0)}, .mHalfWidthGu = kRoadHalfGu}};
    OlderRoads roads(streets, {});
    roads.Add({.mLine = streets[0].mCentreLine, .mOlder = 0});
    // It comes back to the same road from beyond the road's land: each end moves on its own.
    Path round = {AtM(0, 0), AtM(0, 50), AtM(100, 50), AtM(100, 0)};
    roads.MoveEndsBeside(round);
    EXPECT_EQ(round,
              (Path{AtM(0, kShortOfOlderM), AtM(0, 50), AtM(100, 50), AtM(100, kShortOfOlderM)}));
    // It never leaves the road's land, 6 m on each side: the first place counts as well.
    Path within = {AtM(0, 0), AtM(0, 3), AtM(4, 0.5), AtM(4, 5)};
    roads.MoveEndsBeside(within);
    EXPECT_EQ(within, (Path{AtM(0, kShortOfOlderM), AtM(0, 3), AtM(4, 0.5), AtM(4, 5)}));
}
