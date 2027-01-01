#include "Growth/WaysAtLines.hpp"

#include "Basics/Hash.hpp"
#include "Geometry/Clipper.hpp"
#include "Geometry/Grid.hpp"
#include "Geometry/Polygon.hpp"
#include "Geometry/Predicates.hpp"
#include "Geometry/Rings.hpp"
#include "Growth/Directions.hpp"
#include "Growth/MainStreets.hpp"
#include "Growth/RiverAndRailway.hpp"
#include "Layout/Layout.hpp"
#include "unit/Growth/LinesVillages.hpp"

#include <CityGrammar/Plan.hpp>
#include <CityGrammar/Result.hpp>
#include <CityGrammar/SettlementSettings.hpp>

#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <format>
#include <fstream>
#include <ios>
#include <optional>
#include <span>
#include <string>
#include <utility>
#include <vector>

// The way a Main Street takes where it meets the river or the railway: across, along, or into
// another Main Street.

using CityGrammar::CompassSide;
using CityGrammar::RailwaySettings;
using CityGrammar::Result;
using CityGrammar::RiverSettings;
using CityGrammar::Detail::AlongLine;
using CityGrammar::Detail::Direction;
using CityGrammar::Detail::FixedWay;
using CityGrammar::Detail::FollowAtOnce;
using CityGrammar::Detail::Following;
using CityGrammar::Detail::GridPoint;
using CityGrammar::Detail::GuToMetres;
using CityGrammar::Detail::Hash;
using CityGrammar::Detail::JoinedWay;
using CityGrammar::Detail::KeepFree;
using CityGrammar::Detail::LaidWay;
using CityGrammar::Detail::LayRiverAndRailway;
using CityGrammar::Detail::LayWaysAtLines;
using CityGrammar::Detail::Line;
using CityGrammar::Detail::LineKind;
using CityGrammar::Detail::LinesInput;
using CityGrammar::Detail::MetresToGu;
using CityGrammar::Detail::Normalised;
using CityGrammar::Detail::Path;
using CityGrammar::Detail::PointM;
using CityGrammar::Detail::Ring;
using CityGrammar::Detail::Rings;
using CityGrammar::Detail::RingSide;
using CityGrammar::Detail::RiverAndRailway;
using CityGrammar::Detail::SegmentContact;
using CityGrammar::Detail::StreamId;
using CityGrammar::Detail::WayPassage;
using CityGrammar::Detail::WaysRequest;
using CityGrammar::Detail::WayToLay;
using LinesVillages::SquareAround;

namespace {

// The width of a Main Street with its pavements, in metres, in most tests.
constexpr double kMainStreetWidthM = 16.0;

// What rounding to the grid may leave between a point and a line it was worked out on, in metres.
constexpr double kRoundingM = 0.01;

// The points of a way are checked this far apart, in metres, against the land of the lines.
constexpr double kSampleM = 1.0;

// How far the straight river of the tests lies north of the Centre, in metres.
constexpr double kStraightNorthM = 300.0;

// How many seeds the test over many seeds tries.
constexpr std::uint64_t kSeeds = 200;

GridPoint At(double eastM, double northM) {
    return {.mEast = MetresToGu(eastM), .mNorth = MetresToGu(northM)};
}

// A straight river kStraightNorthM north of the Centre, 45 m wide, whose land line runs west so
// that the Centre lies on its left.
RiverAndRailway StraightRiver() {
    Line river{.mKind = LineKind::River,
               .mSide = {.mEast = 0.0, .mNorth = 1.0},
               .mDistanceM = kStraightNorthM,
               .mCentreLine = {At(5000.0, kStraightNorthM), At(-5000.0, kStraightNorthM)},
               .mWidthM = 45.0,
               .mValues = CityGrammar::Detail::RiverValues(false, 45.0)};
    river.mLandLine = river.mCentreLine;
    const double halfM = river.mValues.mHalfLandM;
    river.mLand = {{At(-5000.0, kStraightNorthM - halfM), At(5000.0, kStraightNorthM - halfM),
                    At(5000.0, kStraightNorthM + halfM), At(-5000.0, kStraightNorthM + halfM)}};
    CityGrammar::Detail::MakeCanonical(river.mLand);
    return {.mRiver = std::move(river)};
}

// A straight railway from `from` to `to`, which runs so that the Centre lies on its left.
Line StraightRailway(const GridPoint& from, const GridPoint& to) {
    Line railway{.mKind = LineKind::Railway,
                 .mCentreLine = {from, to},
                 .mValues = CityGrammar::Detail::RailwayValues(false)};
    railway.mLandLine = railway.mCentreLine;
    railway.mWidthM = 2.0 * railway.mValues.mHalfLandM;
    const PointM a = CityGrammar::Detail::ToMetres(from);
    const PointM b = CityGrammar::Detail::ToMetres(to);
    const Direction left = CityGrammar::Detail::LeftOf(CityGrammar::Detail::DirectionFrom(a, b));
    const double halfM = railway.mValues.mHalfLandM;
    railway.mLand = {{CityGrammar::Detail::ToGrid(CityGrammar::Detail::Moved(a, left, -halfM)),
                      CityGrammar::Detail::ToGrid(CityGrammar::Detail::Moved(b, left, -halfM)),
                      CityGrammar::Detail::ToGrid(CityGrammar::Detail::Moved(b, left, halfM)),
                      CityGrammar::Detail::ToGrid(CityGrammar::Detail::Moved(a, left, halfM))}};
    CityGrammar::Detail::MakeCanonical(railway.mLand);
    return railway;
}

// A river to the north, bent by chance, and nothing to keep out of.
RiverAndRailway BentRiver() {
    const Result<RiverAndRailway> lines = LayRiverAndRailway(
        {.mSeed = 7,
         .mRiver = RiverSettings{.mSide = CompassSide::North, .mDistanceM = kStraightNorthM}});
    EXPECT_TRUE(lines.has_value());
    return lines.has_value() ? *lines : RiverAndRailway{};
}

WayToLay Way(std::vector<GridPoint> points, double east, double north) {
    return {.mPoints = std::move(points), .mDirection = Normalised(east, north)};
}

// ---- Checks on the grid

double DistanceToSegmentM(const GridPoint& point, const GridPoint& a, const GridPoint& b) {
    const PointM p = CityGrammar::Detail::ToMetres(point);
    return CityGrammar::Detail::DistanceBetweenM(
        p, CityGrammar::Detail::NearestOnSegment(p, CityGrammar::Detail::ToMetres(a),
                                                 CityGrammar::Detail::ToMetres(b)));
}

// The segment of `line` nearest `point`: its index and its distance.
std::pair<std::size_t, double> NearestSegment(const GridPoint& point, const Path& line) {
    std::pair<std::size_t, double> best{0, 1e18};
    for (std::size_t i = 0; i + 1 < line.size(); ++i) {
        const double distanceM = DistanceToSegmentM(point, line[i], line[i + 1]);
        if (distanceM < best.second) {
            best = {i, distanceM};
        }
    }
    return best;
}

bool InsideLand(const Rings& land, const GridPoint& point) {
    std::size_t around = 0;
    for (const Ring& ring : land) {
        around += CityGrammar::Detail::Locate(ring, point) == RingSide::Inside ? 1U : 0U;
    }
    return around % 2U == 1U;
}

// Whether the segment from `a` to `b` meets an edge of `land` or starts inside it, exactly.
bool ReachesLand(const Rings& land, const GridPoint& a, const GridPoint& b) {
    if (InsideLand(land, a)) {
        return true;
    }
    for (const Ring& ring : land) {
        for (std::size_t k = 0; k < ring.size(); ++k) {
            if (CityGrammar::Detail::IntersectSegments(a, b, ring[k], ring[(k + 1) % ring.size()])
                    .mContact != SegmentContact::None) {
                return true;
            }
        }
    }
    return false;
}

std::vector<const Line*> LinesOf(const RiverAndRailway& lines) {
    std::vector<const Line*> all;
    for (const std::optional<Line>* line : {&lines.mRiver, &lines.mRailway}) {
        if (line->has_value()) {
            all.push_back(&**line);
        }
    }
    return all;
}

const Line* LineOfKind(const RiverAndRailway& lines, LineKind kind) {
    for (const Line* line : LinesOf(lines)) {
        if (line->mKind == kind) {
            return line;
        }
    }
    return nullptr;
}

// Whether `point` is a point of `path`.
bool Holds(const Path& path, const GridPoint& point) {
    return std::ranges::find(path, point) != path.end();
}

// Whether `line` crosses or touches itself, exactly: neighbouring segments share only their common
// point, and others none.
bool CrossesItself(const Path& line) {
    for (std::size_t i = 0; i + 1 < line.size(); ++i) {
        for (std::size_t j = i + 1; j + 1 < line.size(); ++j) {
            const auto meet =
                CityGrammar::Detail::IntersectSegments(line[i], line[i + 1], line[j], line[j + 1]);
            if (j == i + 1) {
                if (meet.mContact != SegmentContact::Touching || meet.mPoint != line[j]) {
                    return true;
                }
            } else if (meet.mContact != SegmentContact::None) {
                return true;
            }
        }
    }
    return false;
}

// Whether `a` and `b` cross, or meet anywhere but at a point that both hold.
bool Cross(const Path& a, const Path& b) {
    for (std::size_t i = 0; i + 1 < a.size(); ++i) {
        for (std::size_t j = 0; j + 1 < b.size(); ++j) {
            const auto meet =
                CityGrammar::Detail::IntersectSegments(a[i], a[i + 1], b[j], b[j + 1]);
            if (meet.mContact == SegmentContact::None) {
                continue;
            }
            if (meet.mContact != SegmentContact::Touching || !Holds(a, meet.mPoint) ||
                !Holds(b, meet.mPoint)) {
                return true;
            }
        }
    }
    return false;
}

// Whether the segment from `a` to `b` meets `ring`: crosses it, touches it or lies inside it, not
// counting its point `start` and kLeavesEdgeM round it.
bool MeetsRing(const Ring& ring, const GridPoint& a, const GridPoint& b,
               const std::optional<GridPoint>& start) {
    for (std::size_t k = 0; k < ring.size(); ++k) {
        const auto meet =
            CityGrammar::Detail::IntersectSegments(a, b, ring[k], ring[(k + 1) % ring.size()]);
        if (meet.mContact == SegmentContact::None) {
            continue;
        }
        if (start.has_value() && CityGrammar::Detail::DistanceM(meet.mPoint, *start) <=
                                     CityGrammar::Detail::kLeavesEdgeM) {
            continue;
        }
        return true;
    }
    return CityGrammar::Detail::LocateMiddle(ring, a, b) == RingSide::Inside;
}

// What the checks counted.
struct Counts {
    std::size_t mWays = 0;
    std::size_t mNoWay = 0;
    std::size_t mPassages = 0;
    std::size_t mFollows = 0;
    std::size_t mJoins = 0;
    std::size_t mComesBack = 0;
    std::size_t mSamplesOnLand = 0;
    std::size_t mBothLines = 0;
};

// The ways of `result` that were found, with the fixed ways of `request`.
std::vector<const Path*> AllWays(const WaysRequest& request,
                                 const std::vector<std::optional<LaidWay>>& result) {
    std::vector<const Path*> ways;
    for (const FixedWay& fixed : request.mFixed) {
        ways.push_back(&fixed.mWay);
    }
    for (const std::optional<LaidWay>& way : result) {
        if (way.has_value()) {
            ways.push_back(&way->mWay);
        }
    }
    return ways;
}

// Checks one way: it runs over the land of a Line only at one of its Passages or on the street of
// the Bank, crosses a Line at right angles, doesn't cross itself, and doesn't meet the old edge
// again before it follows a Line.
void CheckWay(const RiverAndRailway& lines, const WaysRequest& request, const WayToLay& toLay,
              const LaidWay& way, Counts& counts) {
    ++counts.mWays;
    ASSERT_GE(way.mWay.size(), toLay.mPoints.size());
    EXPECT_TRUE(std::equal(toLay.mPoints.begin(), toLay.mPoints.end(), way.mWay.begin()))
        << "the points it had already changed";
    EXPECT_FALSE(CrossesItself(way.mWay));
    counts.mPassages += way.mPassages.size();
    counts.mJoins += way.mJoins.has_value() ? 1U : 0U;
    const auto crosses = [&](LineKind kind) {
        return std::ranges::any_of(way.mPassages,
                                   [&](const WayPassage& p) { return p.mLine == kind; });
    };
    counts.mBothLines += crosses(LineKind::River) && crosses(LineKind::Railway) ? 1U : 0U;
    // Over the land only at a Passage or on the street of the Bank.
    for (std::size_t i = toLay.mPoints.size() - 1; i + 1 < way.mWay.size(); ++i) {
        const GridPoint& a = way.mWay[i];
        const GridPoint& b = way.mWay[i + 1];
        const PointM from = CityGrammar::Detail::ToMetres(a);
        const double lengthM = CityGrammar::Detail::DistanceM(a, b);
        const Direction along =
            CityGrammar::Detail::DirectionFrom(from, CityGrammar::Detail::ToMetres(b));
        for (const Line* line : LinesOf(lines)) {
            const bool passage = std::ranges::any_of(way.mPassages, [&](const WayPassage& p) {
                return p.mLine == line->mKind && DistanceToSegmentM(p.mMiddle, a, b) <= kRoundingM;
            });
            if (passage || !ReachesLand(line->mLand, a, b)) {
                continue;
            }
            for (std::size_t step = 0; static_cast<double>(step) * kSampleM <= lengthM; ++step) {
                const GridPoint sample = CityGrammar::Detail::ToGrid(
                    CityGrammar::Detail::Moved(from, along, static_cast<double>(step) * kSampleM));
                if (!InsideLand(line->mLand, sample)) {
                    continue;
                }
                ++counts.mSamplesOnLand;
                const double fromLineM = NearestSegment(sample, line->mLandLine).second;
                EXPECT_GE(fromLineM,
                          line->mValues.mHalfLandM - line->mValues.mBankStreetM - kRoundingM)
                    << "on the land of a Line at " << GuToMetres(sample.mEast) << ", "
                    << GuToMetres(sample.mNorth);
            }
        }
    }
    // At right angles across.
    for (const WayPassage& passage : way.mPassages) {
        const Line* line = LineOfKind(lines, passage.mLine);
        ASSERT_NE(line, nullptr);
        bool found = false;
        for (std::size_t i = 0; i + 1 < way.mWay.size(); ++i) {
            const GridPoint& a = way.mWay[i];
            const GridPoint& b = way.mWay[i + 1];
            if (DistanceToSegmentM(passage.mMiddle, a, b) > kRoundingM) {
                continue;
            }
            found = true;
            const double lengthM = CityGrammar::Detail::DistanceM(a, b);
            EXPECT_GE(lengthM, 2.0 * line->mValues.mHalfLandM);
            const Direction segment = CityGrammar::Detail::DirectionFrom(
                CityGrammar::Detail::ToMetres(a), CityGrammar::Detail::ToMetres(b));
            const std::size_t nearest = NearestSegment(passage.mMiddle, line->mLandLine).first;
            const Direction lineAlong = CityGrammar::Detail::DirectionFrom(
                CityGrammar::Detail::ToMetres(line->mLandLine[nearest]),
                CityGrammar::Detail::ToMetres(line->mLandLine[nearest + 1]));
            // Each end is rounded by up to half a grid unit on each axis.
            const double roundingAngle = 2.0 * GuToMetres(1) / lengthM;
            EXPECT_LE(std::abs(CityGrammar::Detail::Dot(segment, lineAlong)), roundingAngle);
            EXPECT_GT(CityGrammar::Detail::Dot(segment, passage.mAcross), 1.0 - roundingAngle);
            break;
        }
        EXPECT_TRUE(found) << "no segment holds the middle of a Passage";
    }
    // The old edge not again before it follows a Line.
    const Ring& edge = request.mOldEdge;
    const std::size_t start = toLay.mPoints.size() - 1;
    const std::size_t follows =
        way.mFollows.has_value() ? way.mFollows->mFromPoint : way.mWay.size() - 1;
    if (edge.size() >= 3) {
        for (std::size_t i = start; i < follows; ++i) {
            EXPECT_FALSE(
                MeetsRing(edge, way.mWay[i], way.mWay[i + 1],
                          i == start ? std::optional<GridPoint>(way.mWay[start]) : std::nullopt))
                << "it enters the old edge again, segment " << i;
        }
    }
    if (way.mFollows.has_value()) {
        ++counts.mFollows;
        EXPECT_GE(way.mFollows->mFromPoint, start);
        EXPECT_LT(way.mFollows->mFromPoint, way.mWay.size());
        // Whether its street comes back to the old edge: it lies less than half its width away.
        bool back = false;
        const std::int64_t halfStreetGu = MetresToGu(request.mMainStreetWidthM / 2.0);
        for (std::size_t i = follows; i + 1 < way.mWay.size() && edge.size() >= 3; ++i) {
            for (std::size_t k = 0; k < edge.size(); ++k) {
                back = back || CityGrammar::Detail::SegmentsNearer(
                                   way.mWay[i], way.mWay[i + 1], edge[k],
                                   edge[(k + 1) % edge.size()], halfStreetGu);
            }
        }
        counts.mComesBack += back ? 1U : 0U;
    }
}

// Checks the ways of `result`, laid out for `request` at `lines`: each way, that two Passages of a
// Line lie at least LineValues::mLeastBetweenCrossingsM apart, that no two ways cross, and that a
// way that joins another ends on a point of it.
void CheckWays(const RiverAndRailway& lines, const WaysRequest& request,
               const std::vector<std::optional<LaidWay>>& result, Counts& counts) {
    ASSERT_EQ(result.size(), request.mWays.size());
    std::vector<WayPassage> passages;
    for (const FixedWay& fixed : request.mFixed) {
        passages.insert(passages.end(), fixed.mPassages.begin(), fixed.mPassages.end());
    }
    for (std::size_t i = 0; i < result.size(); ++i) {
        SCOPED_TRACE(std::format("way {}", i));
        if (!result[i].has_value()) {
            ++counts.mNoWay;
            continue;
        }
        ASSERT_NO_FATAL_FAILURE(CheckWay(lines, request, request.mWays[i], *result[i], counts));
        passages.insert(passages.end(), result[i]->mPassages.begin(), result[i]->mPassages.end());
        if (result[i]->mJoins.has_value()) {
            const JoinedWay& joined = *result[i]->mJoins;
            const Path* other = nullptr;
            if (joined.mFixed) {
                ASSERT_LT(joined.mIndex, request.mFixed.size());
                other = &request.mFixed[joined.mIndex].mWay;
            } else {
                ASSERT_LT(joined.mIndex, result.size());
                ASSERT_TRUE(result[joined.mIndex].has_value());
                other = &result[joined.mIndex]->mWay;
            }
            EXPECT_TRUE(Holds(*other, result[i]->mWay.back())) << "it joins off a point";
        }
    }
    for (std::size_t i = 0; i < passages.size(); ++i) {
        for (std::size_t j = i + 1; j < passages.size(); ++j) {
            if (passages[i].mLine != passages[j].mLine) {
                continue;
            }
            const Line* line = LineOfKind(lines, passages[i].mLine);
            ASSERT_NE(line, nullptr);
            EXPECT_GT(CityGrammar::Detail::DistanceM(passages[i].mMiddle, passages[j].mMiddle),
                      line->mValues.mLeastBetweenCrossingsM)
                << "two Passages too near";
        }
    }
    const std::vector<const Path*> ways = AllWays(request, result);
    for (std::size_t i = 0; i < ways.size(); ++i) {
        for (std::size_t j = i + 1; j < ways.size(); ++j) {
            EXPECT_FALSE(Cross(*ways[i], *ways[j])) << "two ways cross: " << i << ", " << j;
        }
    }
}

std::vector<std::optional<LaidWay>> LayAndCheck(const RiverAndRailway& lines,
                                                const WaysRequest& request, Counts& counts) {
    std::vector<std::optional<LaidWay>> result = LayWaysAtLines(lines, request);
    CheckWays(lines, request, result, counts);
    return result;
}

// The point of `way` from which it follows a Line, in metres north of the Centre.
double NorthM(const GridPoint& point) {
    return GuToMetres(point.mNorth);
}
double EastM(const GridPoint& point) {
    return GuToMetres(point.mEast);
}

} // namespace

// ---- A straight river

TEST(WaysAtLines, AWayNearlyAtRightAnglesGoesStraightAcrossAndOnTurnedTowardsAcross) {
    const RiverAndRailway lines = StraightRiver();
    const double halfM = lines.mRiver->mValues.mHalfLandM;
    // 0.6 of the way east for each metre north: about 31 degrees from straight across.
    const WaysRequest request{.mMainStreetWidthM = kMainStreetWidthM,
                              .mWays = {Way({At(0.0, 0.0)}, 0.6, 1.0)}};
    Counts counts;
    const std::vector<std::optional<LaidWay>> result = LayAndCheck(lines, request, counts);
    ASSERT_TRUE(result[0].has_value());
    const LaidWay& way = *result[0];
    ASSERT_EQ(way.mPassages.size(), 1U);
    EXPECT_EQ(way.mPassages[0].mLine, LineKind::River);
    EXPECT_NEAR(NorthM(way.mPassages[0].mMiddle), kStraightNorthM, kRoundingM);
    EXPECT_NEAR(way.mPassages[0].mAcross.mNorth, 1.0, 1e-12);
    EXPECT_FALSE(way.mFollows.has_value());
    EXPECT_FALSE(way.mJoins.has_value());
    // From the Centre to the land, over it at right angles and 14 m beyond, then on.
    ASSERT_EQ(way.mWay.size(), 4U);
    EXPECT_NEAR(NorthM(way.mWay[1]), kStraightNorthM - halfM, kRoundingM);
    EXPECT_EQ(way.mWay[1].mEast, way.mWay[2].mEast);
    EXPECT_NEAR(NorthM(way.mWay[2]), kStraightNorthM + halfM + 14.0, kRoundingM);
    // On in the old direction with 0.8 of straight across added.
    const Direction turned = Normalised(0.6, 1.0 + (0.8 * std::sqrt(1.36)));
    const double eastM = EastM(way.mWay[3]) - EastM(way.mWay[2]);
    const double northM = NorthM(way.mWay[3]) - NorthM(way.mWay[2]);
    EXPECT_NEAR(eastM / northM, turned.mEast / turned.mNorth, 1e-6);
}

// A crossing that would reach beyond kWayReachM isn't begun. Before, the way ended on the land of
// the river, cut short, without a Passage.
TEST(WaysAtLines, AWayWhoseReachEndsOnTheLandOfALineEndsOnItsEdgeWithoutCrossing) {
    const RiverAndRailway lines = StraightRiver();
    const double edgeM = kStraightNorthM - lines.mRiver->mValues.mHalfLandM;
    Counts counts;
    for (const double shortM : {10.0, 100.0}) {
        SCOPED_TRACE(std::format("{} m short", shortM));
        const WaysRequest request{
            .mMainStreetWidthM = kMainStreetWidthM,
            .mWays = {Way({At(0.0, edgeM - CityGrammar::Detail::kWayReachM + shortM)}, 0.0, 1.0)}};
        const std::vector<std::optional<LaidWay>> result = LayAndCheck(lines, request, counts);
        ASSERT_TRUE(result[0].has_value());
        const LaidWay& way = *result[0];
        const bool fits =
            shortM > 2.0 * lines.mRiver->mValues.mHalfLandM + CityGrammar::Detail::kBeyondPassageM;
        EXPECT_EQ(way.mPassages.size(), fits ? 1U : 0U);
        if (!fits) {
            ASSERT_EQ(way.mWay.size(), 2U);
            EXPECT_NEAR(NorthM(way.mWay[1]), edgeM, kRoundingM);
        }
    }
    EXPECT_EQ(counts.mNoWay, 0U);
}

TEST(WaysAtLines, AWayThatMeetsTheLineAtALowAngleFollowsItOnItsSideTheWayItPoints) {
    const RiverAndRailway lines = StraightRiver();
    const Line& river = *lines.mRiver;
    // About 60 degrees from straight across, heading east.
    const WaysRequest request{.mMainStreetWidthM = kMainStreetWidthM,
                              .mWays = {Way({At(0.0, 0.0)}, 1.0, 0.58)}};
    Counts counts;
    const std::vector<std::optional<LaidWay>> result = LayAndCheck(lines, request, counts);
    ASSERT_TRUE(result[0].has_value());
    const LaidWay& way = *result[0];
    EXPECT_TRUE(way.mPassages.empty());
    ASSERT_TRUE(way.mFollows.has_value());
    EXPECT_EQ(way.mFollows->mLine, LineKind::River);
    // The land line runs west, so east is against it.
    EXPECT_EQ(way.mFollows->mWay, AlongLine::Against);
    // It covers the street of the Bank and reaches no nearer the water.
    const double streetNorthM = kStraightNorthM - river.mValues.mHalfLandM +
                                river.mValues.mBankStreetM - (kMainStreetWidthM / 2.0);
    for (std::size_t i = way.mFollows->mFromPoint; i < way.mWay.size(); ++i) {
        EXPECT_NEAR(NorthM(way.mWay[i]), streetNorthM, kRoundingM);
        EXPECT_GT(EastM(way.mWay[i]), 0.0);
    }
    // Where it meets the land it cuts the corner, 22 m on.
    const double metM = (kStraightNorthM - river.mValues.mHalfLandM) / 0.58;
    EXPECT_NEAR(EastM(way.mWay[way.mFollows->mFromPoint]), metM + 22.0, 0.01);
    // It goes on for 3,600 m.
    double lengthM = 0.0;
    for (std::size_t i = 1; i < way.mWay.size(); ++i) {
        lengthM += CityGrammar::Detail::DistanceM(way.mWay[i - 1], way.mWay[i]);
    }
    EXPECT_NEAR(lengthM, CityGrammar::Detail::kWayReachM, 0.01);
}

TEST(WaysAtLines, AWayThatWouldRunBesideTheBankForLongTurnsToItAtOnce) {
    const RiverAndRailway lines = StraightRiver();
    const Line& river = *lines.mRiver;
    const double edgeM = kStraightNorthM - river.mValues.mHalfLandM;
    // 60 m short of the land, it would run 300 m along it before it gets there.
    const WaysRequest request{.mMainStreetWidthM = kMainStreetWidthM,
                              .mWays = {Way({At(0.0, edgeM - 60.0)}, 1.0, 0.2)}};
    Counts counts;
    const std::vector<std::optional<LaidWay>> result = LayAndCheck(lines, request, counts);
    ASSERT_TRUE(result[0].has_value());
    const LaidWay& way = *result[0];
    ASSERT_TRUE(way.mFollows.has_value());
    EXPECT_EQ(way.mFollows->mFromPoint, 1U);
    // It heads for the land 0.8 of 60 m along, and cuts the corner by 22 m from there.
    EXPECT_NEAR(EastM(way.mWay[1]), (0.8 * 60.0) + 22.0, kRoundingM);

    // Where the steepest way would cross the old edge, it takes the next one.
    WaysRequest edged = request;
    edged.mOldEdge = {At(-100.0, -100.0), At(0.0, -100.0), At(0.0, edgeM - 60.0),
                      At(30.0, edgeM - 30.0), At(-100.0, edgeM - 30.0)};
    const std::vector<std::optional<LaidWay>> next = LayAndCheck(lines, edged, counts);
    ASSERT_TRUE(next[0].has_value());
    EXPECT_NEAR(EastM(next[0]->mWay[1]), (1.2 * 60.0) + 22.0, kRoundingM);

    // Starting 130 m short, it runs on to the land.
    const WaysRequest far{.mMainStreetWidthM = kMainStreetWidthM,
                          .mWays = {Way({At(0.0, edgeM - 130.0)}, 1.0, 0.2)}};
    const std::vector<std::optional<LaidWay>> on = LayAndCheck(lines, far, counts);
    ASSERT_TRUE(on[0].has_value());
    EXPECT_NEAR(EastM(on[0]->mWay[1]), (130.0 / 0.2) + 22.0, kRoundingM);
}

TEST(WaysAtLines, AWayJoinsAnotherThatHasItsWayAlreadyOnAPointThatBothHold) {
    const RiverAndRailway lines = StraightRiver();
    // Both meet the river at the same low angle, the first from the west heading east, the second
    // from the east heading west: the second meets the first along the Bank.
    const WaysRequest request{
        .mMainStreetWidthM = kMainStreetWidthM,
        .mWays = {Way({At(-600.0, 0.0)}, 1.0, 0.5), Way({At(600.0, 0.0)}, -1.0, 0.5)}};
    Counts counts;
    const std::vector<std::optional<LaidWay>> result = LayAndCheck(lines, request, counts);
    ASSERT_TRUE(result[0].has_value());
    ASSERT_TRUE(result[1].has_value());
    EXPECT_FALSE(result[0]->mJoins.has_value());
    ASSERT_TRUE(result[1]->mJoins.has_value());
    EXPECT_EQ(*result[1]->mJoins, (JoinedWay{.mFixed = false, .mIndex = 0}));
    EXPECT_TRUE(Holds(result[0]->mWay, result[1]->mWay.back()));
    EXPECT_FALSE(result[1]->mFollows.has_value());

    // With the first one fixed, the second joins it on one of its points.
    const WaysRequest fixed{
        .mMainStreetWidthM = kMainStreetWidthM,
        .mWays = {request.mWays[1]},
        .mFixed = {FixedWay{.mWay = result[0]->mWay, .mPassages = result[0]->mPassages}}};
    const std::vector<std::optional<LaidWay>> joined = LayAndCheck(lines, fixed, counts);
    ASSERT_TRUE(joined[0].has_value());
    EXPECT_EQ(joined[0]->mJoins, (JoinedWay{.mFixed = true, .mIndex = 0}));
    EXPECT_TRUE(Holds(result[0]->mWay, joined[0]->mWay.back()));
}

TEST(WaysAtLines, AWayJoinsAndLosesThePassagesItWouldHaveHadAfterThatPoint) {
    const RiverAndRailway lines = StraightRiver();
    // A fixed way along the south of the Bank, which a way going north meets before the river.
    const FixedWay fixed{.mWay = {At(-2000.0, 200.0), At(2000.0, 200.0)}};
    const WaysRequest request{.mMainStreetWidthM = kMainStreetWidthM,
                              .mWays = {Way({At(0.0, 0.0)}, 0.0, 1.0)},
                              .mFixed = {fixed}};
    Counts counts;
    const std::vector<std::optional<LaidWay>> result = LayAndCheck(lines, request, counts);
    ASSERT_TRUE(result[0].has_value());
    EXPECT_TRUE(result[0]->mPassages.empty());
    EXPECT_EQ(result[0]->mWay.back(), fixed.mWay.front());
    EXPECT_EQ(result[0]->mJoins, (JoinedWay{.mFixed = true, .mIndex = 0}));
}

TEST(WaysAtLines, AWayThatWouldEnterTheOldEdgeAgainOrFollowALineThatIsntThereFindsNone) {
    const RiverAndRailway lines = StraightRiver();
    const WaysRequest request{
        .mMainStreetWidthM = kMainStreetWidthM,
        .mOldEdge = SquareAround({}, 100.0),
        .mWays = {Way({At(100.0, 0.0)}, -1.0, 0.1), Way({At(100.0, 0.0)}, 1.0, 0.1),
                  WayToLay{.mPoints = {At(0.0, 100.0)},
                           .mFollow = FollowAtOnce{.mLine = LineKind::Railway}}}};
    Counts counts;
    const std::vector<std::optional<LaidWay>> result = LayAndCheck(lines, request, counts);
    EXPECT_FALSE(result[0].has_value());
    EXPECT_TRUE(result[1].has_value());
    EXPECT_FALSE(result[2].has_value());
    EXPECT_EQ(counts.mNoWay, 2U);
}

TEST(WaysAtLines, APassageTooNearAnotherMakesTheWayFollowTheLineAwayFromIt) {
    const RiverAndRailway lines = StraightRiver();
    const double leastM = lines.mRiver->mValues.mLeastBetweenCrossingsM;
    // Two ways straight north, closer than the least distance between bridges.
    const WaysRequest request{
        .mMainStreetWidthM = kMainStreetWidthM,
        .mWays = {Way({At(0.0, 0.0)}, 0.0, 1.0), Way({At(leastM - 20.0, 0.0)}, 0.0, 1.0)}};
    Counts counts;
    const std::vector<std::optional<LaidWay>> result = LayAndCheck(lines, request, counts);
    ASSERT_TRUE(result[0].has_value());
    ASSERT_TRUE(result[1].has_value());
    EXPECT_EQ(result[0]->mPassages.size(), 1U);
    EXPECT_TRUE(result[1]->mPassages.empty());
    ASSERT_TRUE(result[1]->mFollows.has_value());
    // It turns east, away from the bridge, though it points straight across.
    EXPECT_GT(EastM(result[1]->mWay.back()), leastM);
    // Just beyond the distance, it goes across.
    const WaysRequest apart{
        .mMainStreetWidthM = kMainStreetWidthM,
        .mWays = {Way({At(0.0, 0.0)}, 0.0, 1.0), Way({At(leastM + 1.0, 0.0)}, 0.0, 1.0)}};
    const std::vector<std::optional<LaidWay>> across = LayAndCheck(lines, apart, counts);
    ASSERT_TRUE(across[1].has_value());
    EXPECT_EQ(across[1]->mPassages.size(), 1U);
}

TEST(WaysAtLines, TheMainStreetToTheStationFollowsTheLineAtOnceTheWayItIsTold) {
    const RiverAndRailway lines = StraightRiver();
    const Line& river = *lines.mRiver;
    const double edgeM = kStraightNorthM - river.mValues.mHalfLandM;
    for (const AlongLine along : {AlongLine::Along, AlongLine::Against}) {
        const WaysRequest request{
            .mMainStreetWidthM = kMainStreetWidthM,
            .mWays = {WayToLay{.mPoints = {At(0.0, 0.0), At(0.0, edgeM - 10.0)},
                               .mFollow = FollowAtOnce{.mLine = LineKind::River, .mWay = along}}}};
        Counts counts;
        const std::vector<std::optional<LaidWay>> result = LayAndCheck(lines, request, counts);
        ASSERT_TRUE(result[0].has_value());
        ASSERT_TRUE(result[0]->mFollows.has_value());
        EXPECT_EQ(result[0]->mFollows->mFromPoint, 2U);
        EXPECT_EQ(result[0]->mFollows->mWay, along);
        // Along the land line is west.
        EXPECT_EQ(EastM(result[0]->mWay.back()) < 0.0, along == AlongLine::Along);
    }
}

TEST(WaysAtLines, WithoutARiverAndARailwayEveryWayRunsStraightOn) {
    const WaysRequest request{.mMainStreetWidthM = kMainStreetWidthM,
                              .mOldEdge = SquareAround({}, 100.0),
                              .mWays = {Way({At(0.0, 0.0), At(100.0, 0.0)}, 1.0, 0.0),
                                        Way({At(0.0, 100.0)}, 0.0, 1.0),
                                        Way({At(-100.0, -50.0)}, -1.0, -0.5)}};
    Counts counts;
    const std::vector<std::optional<LaidWay>> result =
        LayAndCheck(RiverAndRailway{}, request, counts);
    for (std::size_t i = 0; i < result.size(); ++i) {
        ASSERT_TRUE(result[i].has_value());
        const WayToLay& toLay = request.mWays[i];
        ASSERT_EQ(result[i]->mWay.size(), toLay.mPoints.size() + 1);
        const PointM end =
            CityGrammar::Detail::Moved(CityGrammar::Detail::ToMetres(toLay.mPoints.back()),
                                       toLay.mDirection, CityGrammar::Detail::kWayReachM);
        EXPECT_EQ(result[i]->mWay.back(), CityGrammar::Detail::ToGrid(end));
        EXPECT_TRUE(result[i]->mPassages.empty());
        EXPECT_FALSE(result[i]->mFollows.has_value());
        EXPECT_FALSE(result[i]->mJoins.has_value());
    }
}

TEST(WaysAtLines,
     AWayThatFollowsOneLineGoesAcrossTheOtherAtRightAnglesAndBehindOneCrossesTheOther) {
    // The railway runs north at 800 m east, across the river.
    RiverAndRailway lines = StraightRiver();
    lines.mRailway = StraightRailway(At(800.0, -5000.0), At(800.0, 5000.0));
    const WaysRequest request{.mMainStreetWidthM = kMainStreetWidthM,
                              .mWays = {Way({At(0.0, 0.0)}, 1.0, 0.58)}};
    Counts counts;
    const std::vector<std::optional<LaidWay>> result = LayAndCheck(lines, request, counts);
    ASSERT_TRUE(result[0].has_value());
    const LaidWay& way = *result[0];
    ASSERT_TRUE(way.mFollows.has_value());
    EXPECT_EQ(way.mFollows->mLine, LineKind::River);
    ASSERT_EQ(way.mPassages.size(), 1U);
    EXPECT_EQ(way.mPassages[0].mLine, LineKind::Railway);
    EXPECT_NEAR(EastM(way.mPassages[0].mMiddle), 800.0, kRoundingM);
    EXPECT_NEAR(way.mPassages[0].mAcross.mEast, 1.0, 1e-12);
    EXPECT_GT(EastM(way.mWay.back()), 800.0);

    // The railway runs west 500 m north of the Centre, behind the river: a way that crosses the
    // river meets it, and crosses it too.
    RiverAndRailway behind = StraightRiver();
    behind.mRailway = StraightRailway(At(5000.0, 500.0), At(-5000.0, 500.0));
    const WaysRequest north{.mMainStreetWidthM = kMainStreetWidthM,
                            .mWays = {Way({At(0.0, 0.0)}, 0.0, 1.0)}};
    const std::vector<std::optional<LaidWay>> both = LayAndCheck(behind, north, counts);
    ASSERT_TRUE(both[0].has_value());
    ASSERT_EQ(both[0]->mPassages.size(), 2U);
    EXPECT_EQ(both[0]->mPassages[0].mLine, LineKind::River);
    EXPECT_EQ(both[0]->mPassages[1].mLine, LineKind::Railway);
    EXPECT_NEAR(NorthM(both[0]->mPassages[1].mMiddle), 500.0, kRoundingM);
}

// The rules for a Passage hold for a way that follows a Line too: where they forbid one over the
// other Line, the way ends at its land.
TEST(WaysAtLines, AWayThatFollowsOneLineEndsWhereItMayNotCrossTheOther) {
    RiverAndRailway lines = StraightRiver();
    lines.mRailway = StraightRailway(At(800.0, -5000.0), At(800.0, 5000.0));
    const WaysRequest open{.mMainStreetWidthM = kMainStreetWidthM,
                           .mWays = {Way({At(0.0, 0.0)}, 1.0, 0.58)}};
    Counts counts;
    const std::vector<std::optional<LaidWay>> across = LayAndCheck(lines, open, counts);
    ASSERT_TRUE(across[0].has_value());
    ASSERT_EQ(across[0]->mPassages.size(), 1U);
    const GridPoint middle = across[0]->mPassages[0].mMiddle;

    WaysRequest kept = open;
    kept.mKeepFree = KeepFree{.mPlace = middle, .mWithinM = 120.0};
    WaysRequest near = open;
    const double northM = NorthM(middle) - 200.0;
    near.mFixed = {{.mWay = {At(780.0, northM), At(900.0, northM)},
                    .mPassages = {{.mLine = LineKind::Railway,
                                   .mMiddle = At(800.0, northM),
                                   .mAcross = {.mEast = 1.0, .mNorth = 0.0}}}}};
    for (const WaysRequest& request : {kept, near}) {
        const std::vector<std::optional<LaidWay>> result = LayAndCheck(lines, request, counts);
        ASSERT_TRUE(result[0].has_value());
        EXPECT_TRUE(result[0]->mPassages.empty());
        EXPECT_TRUE(result[0]->mFollows.has_value());
        EXPECT_NEAR(EastM(result[0]->mWay.back()), 800.0 - lines.mRailway->mValues.mHalfLandM,
                    kRoundingM);
    }
}

// ---- A bent river

TEST(WaysAtLines, AtABentRiverEachCaseHolds) {
    const RiverAndRailway lines = BentRiver();
    ASSERT_TRUE(lines.mRiver.has_value());
    const WaysRequest request{.mMainStreetWidthM = kMainStreetWidthM,
                              .mOldEdge = SquareAround({}, 100.0),
                              .mWays = {// Along, east, away from the bridge of the next one.
                                        Way({At(0.0, 100.0)}, 0.1, 1.0),
                                        // Across: it meets the river most nearly at right angles.
                                        Way({At(-100.0, 50.0)}, -0.3, 1.0),
                                        // Across, then joins the one before.
                                        Way({At(-900.0, -100.0)}, 0.2, 1.0),
                                        // Turns to the Bank at once: it starts near it.
                                        Way({At(-1300.0, 0.0)}, -1.0, 0.1),
                                        // No way: it heads back into the old edge.
                                        Way({At(-100.0, -50.0)}, 1.0, 0.0)}};
    Counts counts;
    const std::vector<std::optional<LaidWay>> result = LayAndCheck(lines, request, counts);
    ASSERT_TRUE(result[0].has_value());
    EXPECT_TRUE(result[0]->mPassages.empty());
    ASSERT_TRUE(result[0]->mFollows.has_value());
    EXPECT_GT(EastM(result[0]->mWay.back()), 2000.0);
    ASSERT_TRUE(result[1].has_value());
    EXPECT_EQ(result[1]->mPassages.size(), 1U);
    EXPECT_FALSE(result[1]->mFollows.has_value());
    ASSERT_TRUE(result[2].has_value());
    EXPECT_EQ(result[2]->mPassages.size(), 1U);
    EXPECT_EQ(result[2]->mJoins, (JoinedWay{.mFixed = false, .mIndex = 1}));
    ASSERT_TRUE(result[3].has_value());
    ASSERT_TRUE(result[3]->mFollows.has_value());
    EXPECT_EQ(result[3]->mFollows->mFromPoint, 1U);
    // Without turning at once, it would meet the land about 300 m west.
    EXPECT_GT(EastM(result[3]->mWay[1]), -1300.0 - 150.0) << "it didn't turn to the Bank at once";
    EXPECT_LT(EastM(result[3]->mWay.back()), -4000.0);
    EXPECT_FALSE(result[4].has_value());
}

// ---- Joining another way

// A way that joins another and then finds no way leaves the other as it was. Before, the other took
// the point where they met although nothing ended there.
TEST(WaysAtLines, AWayThatFindsNoWayLeavesTheWayItWouldHaveJoinedAsItWas) {
    const RiverAndRailway none;
    const WaysRequest request{
        .mMainStreetWidthM = kMainStreetWidthM,
        .mOldEdge = SquareAround({}, 100.0),
        // The first runs north east of the old edge; the second runs through the old edge and then
        // meets the first between its points.
        .mWays = {Way({At(200.0, -100.0)}, 0.0, 1.0), Way({At(-150.0, 0.0)}, 1.0, 0.0)}};
    Counts counts;
    const std::vector<std::optional<LaidWay>> result = LayAndCheck(none, request, counts);
    ASSERT_TRUE(result[0].has_value());
    EXPECT_FALSE(result[1].has_value());
    EXPECT_EQ(result[0]->mWay.size(), 2U) << "it took the point of a way that isn't there";

    // Outside the old edge, the second joins the first at a point that both hold.
    WaysRequest outside = request;
    outside.mWays[1] = Way({At(150.0, 0.0)}, 1.0, 0.0);
    const std::vector<std::optional<LaidWay>> joined = LayAndCheck(none, outside, counts);
    ASSERT_TRUE(joined[0].has_value());
    ASSERT_TRUE(joined[1].has_value());
    EXPECT_EQ(joined[1]->mJoins, (JoinedWay{.mFixed = false, .mIndex = 0}));
    EXPECT_EQ(joined[0]->mWay.size(), 3U);
    EXPECT_EQ(joined[1]->mWay.back(), At(200.0, 0.0));
}

// A way that meets another just behind a Line has crossed that Line, so it keeps its Passage.
// Before, it lost the Passage and crossed without one (#347).
TEST(WaysAtLines, AWayThatMeetsAnotherJustBehindALineKeepsItsPassage) {
    RiverAndRailway lines;
    lines.mRailway = StraightRailway(At(5000.0, kStraightNorthM), At(-5000.0, kStraightNorthM));
    // The centre line of a street that runs along the far side of the railway.
    const double behindM =
        kStraightNorthM + lines.mRailway->mValues.mHalfLandM + (kMainStreetWidthM / 2.0);
    const WayToLay north = Way({At(0.0, 0.0)}, 0.0, 1.0);
    const WaysRequest request{.mMainStreetWidthM = kMainStreetWidthM,
                              .mWays = {Way({At(-600.0, behindM)}, 1.0, 0.0), north}};
    Counts counts;
    const std::vector<std::optional<LaidWay>> result = LayAndCheck(lines, request, counts);
    ASSERT_TRUE(result[1].has_value());
    EXPECT_EQ(result[1]->mJoins, (JoinedWay{.mFixed = false, .mIndex = 0}));
    EXPECT_EQ(result[1]->mWay.back(), At(0.0, behindM));
    EXPECT_EQ(result[1]->mPassages.size(), 1U);

    // A fixed way takes no new point, and to lead the end to one it has would bend the crossing: it
    // finds no way, unless the fixed one has a point right there.
    for (const bool hasPoint : {false, true}) {
        SCOPED_TRACE(hasPoint ? "with a point" : "without a point");
        WaysRequest later{.mMainStreetWidthM = kMainStreetWidthM,
                          .mWays = {north},
                          .mFixed = {FixedWay{.mWay = {At(-600.0, behindM), At(600.0, behindM)}}}};
        if (hasPoint) {
            later.mFixed[0].mWay.insert(later.mFixed[0].mWay.begin() + 1, At(0.0, behindM));
        }
        const std::vector<std::optional<LaidWay>> joined = LayAndCheck(lines, later, counts);
        ASSERT_EQ(joined[0].has_value(), hasPoint);
        if (hasPoint) {
            EXPECT_EQ(joined[0]->mWay.back(), At(0.0, behindM));
            EXPECT_EQ(joined[0]->mPassages.size(), 1U);
        }
    }
}

// A way ends on a point that a fixed way has, so its last segment turns. Where that would lead it
// over the land of a Line or through another way, it takes the other end of the segment it meets.
// Before, nothing checked the turned segment (#347).
TEST(WaysAtLines, AWayThatJoinsAFixedOneTakesTheEndItReachesWithoutCrossingAnything) {
    const GridPoint nearEnd = At(-400.0, -200.0);
    const GridPoint farEnd = At(2000.0, 1000.0);
    // It starts at (200, -400) and meets the fixed way at (200, 100).
    const WaysRequest request{.mMainStreetWidthM = kMainStreetWidthM,
                              .mWays = {Way({At(200.0, -400.0)}, 0.0, 1.0)},
                              .mFixed = {FixedWay{.mWay = {nearEnd, farEnd}}}};
    Counts counts;
    const std::vector<std::optional<LaidWay>> open =
        LayAndCheck(RiverAndRailway{}, request, counts);
    ASSERT_TRUE(open[0].has_value());
    EXPECT_EQ(open[0]->mWay.back(), nearEnd);

    // A railway with a bend that reaches up between the way and the nearer end.
    const GridPoint bend = At(0.0, -150.0);
    const Line east = StraightRailway(At(600.0, -4000.0), bend);
    const Line west = StraightRailway(bend, At(-600.0, -4000.0));
    Line railway = east;
    railway.mCentreLine.push_back(west.mCentreLine.back());
    railway.mLandLine = railway.mCentreLine;
    const std::optional<Rings> land = CityGrammar::Detail::Boolean(
        CityGrammar::Detail::BooleanOperation::Union, east.mLand, west.mLand);
    ASSERT_TRUE(land.has_value());
    railway.mLand = *land;
    const std::vector<std::optional<LaidWay>> atBend =
        LayAndCheck(RiverAndRailway{.mRailway = railway}, request, counts);
    ASSERT_TRUE(atBend[0].has_value());
    EXPECT_EQ(atBend[0]->mWay.back(), farEnd);

    // Another fixed way that ends between the way and the nearer end.
    WaysRequest between = request;
    between.mFixed.push_back({.mWay = {At(0.0, -600.0), At(0.0, -100.0)}});
    const std::vector<std::optional<LaidWay>> past =
        LayAndCheck(RiverAndRailway{}, between, counts);
    ASSERT_TRUE(past[0].has_value());
    EXPECT_EQ(past[0]->mWay.back(), farEnd);

    // One in front of the farther end too: it finds no way.
    between.mFixed.push_back({.mWay = {At(600.0, -600.0), At(600.0, 200.0)}});
    const std::vector<std::optional<LaidWay>> none =
        LayAndCheck(RiverAndRailway{}, between, counts);
    EXPECT_FALSE(none[0].has_value());
}

// The tolerances of ADR 0009, each on both sides of its edge.

TEST(WaysAtLines, AWayJoinsAnotherOnlyBeyondkJoinsBeyondStartMFromWhereItStarts) {
    const RiverAndRailway none;
    for (const double shortM : {5.9, 6.1}) {
        SCOPED_TRACE(std::format("{} m from the other", shortM));
        const WaysRequest request{.mMainStreetWidthM = kMainStreetWidthM,
                                  .mWays = {Way({At(200.0, -100.0)}, 0.0, 1.0),
                                            Way({At(200.0 - shortM, 0.0)}, 1.0, 0.0)}};
        const std::vector<std::optional<LaidWay>> result = LayWaysAtLines(none, request);
        ASSERT_TRUE(result[1].has_value());
        EXPECT_EQ(result[1]->mJoins.has_value(), shortM > CityGrammar::Detail::kJoinsBeyondStartM);
    }
}

TEST(WaysAtLines, AWayJoinsAtAPointOfTheOtherWithinkJoinAtPointM) {
    const RiverAndRailway none;
    Counts counts;
    for (const double northM : {0.4, 0.6}) {
        SCOPED_TRACE(std::format("{} m from the point", northM));
        // The first had a point at (200, 0) already, and goes on north from there.
        const WaysRequest request{.mMainStreetWidthM = kMainStreetWidthM,
                                  .mWays = {Way({At(200.0, -100.0), At(200.0, 0.0)}, 0.0, 1.0),
                                            Way({At(0.0, northM)}, 1.0, 0.0)}};
        const std::vector<std::optional<LaidWay>> result = LayAndCheck(none, request, counts);
        ASSERT_TRUE(result[0].has_value());
        ASSERT_TRUE(result[1].has_value());
        const bool atPoint = northM < CityGrammar::Detail::kJoinAtPointM;
        EXPECT_EQ(result[1]->mWay.back(), atPoint ? At(200.0, 0.0) : At(200.0, northM));
        EXPECT_EQ(result[0]->mWay.size(), atPoint ? 3U : 4U);
    }
    EXPECT_EQ(counts.mJoins, 2U);
}

TEST(WaysAtLines, AWayThatEndsWithinkJoinAtPointMOfAnotherJoinsIt) {
    const RiverAndRailway none;
    Counts counts;
    const double reachM = CityGrammar::Detail::kWayReachM;
    for (const double besideM : {0.4, 0.6}) {
        SCOPED_TRACE(std::format("it ends {} m beside the other", besideM));
        const WaysRequest request{.mMainStreetWidthM = kMainStreetWidthM,
                                  .mWays = {Way({At(reachM + besideM, -100.0)}, 0.0, 1.0),
                                            Way({At(0.0, 0.0)}, 1.0, 0.0)}};
        const std::vector<std::optional<LaidWay>> result = LayAndCheck(none, request, counts);
        ASSERT_TRUE(result[1].has_value());
        const bool joins = besideM < CityGrammar::Detail::kJoinAtPointM;
        EXPECT_EQ(result[1]->mJoins.has_value(), joins);
        EXPECT_EQ(result[1]->mWay.back(), At(reachM, 0.0));
    }
    EXPECT_EQ(counts.mJoins, 1U);
}

TEST(WaysAtLines, AWayMayCrossTheOldEdgeOnlyWithinkLeavesEdgeMOfWhereItStarts) {
    const RiverAndRailway none;
    for (const double insideM : {0.4, 0.6}) {
        SCOPED_TRACE(std::format("it starts {} m inside the old edge", insideM));
        const WaysRequest request{.mMainStreetWidthM = kMainStreetWidthM,
                                  .mOldEdge = SquareAround({}, 100.0),
                                  .mWays = {Way({At(100.0 - insideM, 0.0)}, 1.0, 0.0)}};
        Counts counts;
        const std::vector<std::optional<LaidWay>> result = LayAndCheck(none, request, counts);
        EXPECT_EQ(result[0].has_value(), insideM < CityGrammar::Detail::kLeavesEdgeM);
    }
}

// ---- Fixed ways, the place to keep free and the order

TEST(WaysAtLines, WaysLaidOutLaterLeaveTheFixedOnesAndTheirPassagesAsTheyAre) {
    const RiverAndRailway lines = BentRiver();
    const WaysRequest first{
        .mMainStreetWidthM = kMainStreetWidthM,
        .mOldEdge = SquareAround({}, 100.0),
        .mWays = {Way({At(0.0, 100.0)}, 0.0, 1.0), Way({At(100.0, 0.0)}, 1.0, 0.3)}};
    Counts counts;
    const std::vector<std::optional<LaidWay>> laid = LayAndCheck(lines, first, counts);
    WaysRequest more{.mMainStreetWidthM = kMainStreetWidthM,
                     .mOldEdge = first.mOldEdge,
                     .mWays = {Way({At(-100.0, 20.0)}, -0.2, 1.0), Way({At(60.0, 100.0)}, 0.2, 1.0),
                               Way({At(100.0, 60.0)}, 1.0, 0.5)}};
    for (const std::optional<LaidWay>& way : laid) {
        ASSERT_TRUE(way.has_value());
        more.mFixed.push_back({.mWay = way->mWay, .mPassages = way->mPassages});
    }
    const std::vector<std::optional<LaidWay>> later = LayAndCheck(lines, more, counts);
    // The request can't change, so what shows is that the new ways leave the fixed ones and their
    // Passages as they are: CheckWays finds that each new way that joins a fixed one ends on a
    // point it had, that none crosses one, and that no new Passage lies near one of theirs. Those
    // checks ran: there are fixed Passages, and a new way joins a fixed one.
    std::size_t fixedPassages = 0;
    for (const FixedWay& fixed : more.mFixed) {
        fixedPassages += fixed.mPassages.size();
    }
    EXPECT_GE(fixedPassages, 1U);
    std::size_t joinsFixed = 0;
    for (const std::optional<LaidWay>& way : later) {
        ASSERT_TRUE(way.has_value());
        joinsFixed += way->mJoins.has_value() && way->mJoins->mFixed ? 1U : 0U;
    }
    EXPECT_GE(joinsFixed, 1U);
    EXPECT_EQ(counts.mNoWay, 0U);
}

TEST(WaysAtLines, NoNewPassageOfTheRailwayLiesNearThePlaceToKeepFree) {
    const Result<RiverAndRailway> lines = LayRiverAndRailway(
        {.mSeed = 3, .mRailway = RailwaySettings{.mSide = CompassSide::East, .mDistanceM = 400.0}});
    ASSERT_TRUE(lines.has_value());
    const WaysRequest open{.mMainStreetWidthM = kMainStreetWidthM,
                           .mOldEdge = SquareAround({}, 100.0),
                           .mWays = {Way({At(100.0, 0.0)}, 1.0, 0.0)}};
    Counts counts;
    const std::vector<std::optional<LaidWay>> without = LayAndCheck(*lines, open, counts);
    ASSERT_TRUE(without[0].has_value());
    ASSERT_EQ(without[0]->mPassages.size(), 1U);
    const GridPoint place = without[0]->mPassages[0].mMiddle;
    WaysRequest kept = open;
    kept.mKeepFree = KeepFree{.mPlace = place, .mWithinM = 120.0};
    const std::vector<std::optional<LaidWay>> with = LayAndCheck(*lines, kept, counts);
    ASSERT_TRUE(with[0].has_value());
    EXPECT_TRUE(with[0]->mPassages.empty());
    EXPECT_TRUE(with[0]->mFollows.has_value());
    // Further away, it crosses.
    std::size_t crossings = 0;
    for (const double northM : {-300.0, 300.0}) {
        WaysRequest aside = kept;
        aside.mWays = {Way({At(100.0, northM / 3.0)}, 1.0, northM / 400.0)};
        const std::vector<std::optional<LaidWay>> crossed = LayAndCheck(*lines, aside, counts);
        ASSERT_TRUE(crossed[0].has_value());
        for (const WayPassage& passage : crossed[0]->mPassages) {
            EXPECT_GE(CityGrammar::Detail::DistanceM(passage.mMiddle, place), 120.0);
            ++crossings;
        }
    }
    EXPECT_EQ(crossings, 2U);
}

TEST(WaysAtLines, TurningTheOrderOfTwoWaysWithDifferentDirectionsToTheLineChangesNothing) {
    const RiverAndRailway lines = StraightRiver();
    // Both want a bridge nearer each other than the least distance; the one more nearly at right
    // angles gets it, whichever comes first.
    const WayToLay steep = Way({At(0.0, 0.0)}, 0.2, 1.0);
    const WayToLay shallow = Way({At(150.0, 0.0)}, 0.4, 1.0);
    Counts counts;
    const std::vector<std::optional<LaidWay>> one = LayAndCheck(
        lines, {.mMainStreetWidthM = kMainStreetWidthM, .mWays = {steep, shallow}}, counts);
    const std::vector<std::optional<LaidWay>> two = LayAndCheck(
        lines, {.mMainStreetWidthM = kMainStreetWidthM, .mWays = {shallow, steep}}, counts);
    ASSERT_TRUE(one[0].has_value() && one[1].has_value());
    ASSERT_TRUE(two[0].has_value() && two[1].has_value());
    EXPECT_EQ(one[0]->mPassages.size(), 1U);
    EXPECT_TRUE(one[1]->mPassages.empty());
    const auto swapped = [](LaidWay way) {
        if (way.mJoins.has_value() && !way.mJoins->mFixed) {
            way.mJoins->mIndex = 1 - way.mJoins->mIndex;
        }
        return way;
    };
    EXPECT_EQ(*one[0], swapped(*two[1]));
    EXPECT_EQ(*one[1], swapped(*two[0]));
}

// ---- Over many seeds

namespace {

// What the test over many seeds lays out: the lines, the old edge and the Main Streets.
struct SeedCase {
    RiverAndRailway mLines = {};
    WaysRequest mRequest = {};
    GridPoint mCentre = {};
    std::string mName = {};
};

// The case of `seed`: a river, a railway or both, in a Borough or beside a village of 60, with
// water of 8, 12, 45, 90 or 100 m on one of the four sides, and four to eight Main Streets that
// leave the old edge round the Centre.
std::optional<SeedCase> CaseOf(std::uint64_t seed) {
    static constexpr std::array<double, 5> kWidths = {8.0, 12.0, 45.0, 90.0, 100.0};
    static constexpr std::array<CompassSide, 4> kSides = {CompassSide::North, CompassSide::East,
                                                          CompassSide::South, CompassSide::West};
    const std::uint64_t which = seed % 3;
    const bool borough = (seed / 3) % 2 == 1;
    const double widthM = kWidths[(seed / 6) % kWidths.size()];
    const CompassSide side = kSides[(seed / 30) % kSides.size()];
    SeedCase made;
    LinesInput input{.mSeed = seed, .mBorough = borough};
    if (borough) {
        made.mRequest.mOldEdge = SquareAround({}, 200.0);
        input.mKeepOut = {made.mRequest.mOldEdge};
    } else {
        const std::optional<LinesVillages::FirstPhase> phase =
            LinesVillages::Grow("village", 60, CityGrammar::Rank::Village, seed);
        if (!phase.has_value()) {
            return std::nullopt;
        }
        made.mRequest.mOldEdge = CityGrammar::Detail::OldEdgeOf(phase->mLayout);
        input.mCentre = phase->mLayout.mCentre;
        input.mFirstPhase = phase->mOutline;
        input.mMainStreets = phase->mMainStreets;
        // The old place ends at the land of the lines, as a Phase beside them does.
        std::vector<Ring> keepOut = phase->mKeepOut;
        keepOut.push_back(made.mRequest.mOldEdge);
        const std::optional<Rings> joined =
            CityGrammar::Detail::Boolean(CityGrammar::Detail::BooleanOperation::Union, keepOut, {});
        if (!joined.has_value()) {
            return std::nullopt;
        }
        input.mKeepOut = *joined;
    }
    if (which != 1) {
        input.mRiver = RiverSettings{.mSide = side, .mWidthM = widthM};
    }
    // With both, the railway lies on the same side as the river, beside it or opposite, so that
    // ways meet both.
    const CompassSide railwaySide =
        which == 1 ? side : kSides[((seed / 30) + (seed / 6)) % kSides.size()];
    if (which != 0) {
        input.mRailway = RailwaySettings{.mSide = railwaySide};
    }
    const Result<RiverAndRailway> lines = LayRiverAndRailway(input);
    if (!lines.has_value()) {
        return std::nullopt;
    }
    made.mLines = *lines;
    made.mCentre = input.mCentre;
    made.mRequest.mMainStreetWidthM = kMainStreetWidthM;
    made.mName = std::format("seed {}: {}{}, {} m, side {}, railway {}", seed,
                             which == 0   ? "river"
                             : which == 1 ? "railway"
                                          : "both",
                             borough ? " in a Borough" : "", widthM, static_cast<int>(side),
                             static_cast<int>(railwaySide));
    // Four to eight Main Streets, spread round the circle, each turned a little by chance.
    const std::size_t count = 4 + (Hash(seed, StreamId::Choice, 1U) % 5U);
    const std::size_t first = Hash(seed, StreamId::Choice, 2U) % 24U;
    const PointM centre = CityGrammar::Detail::ToMetres(input.mCentre);
    for (std::size_t i = 0; i < count; ++i) {
        const std::size_t step = first + (i * 24U / count);
        const double turn =
            (static_cast<double>(Hash(seed, StreamId::Choice, 3U, i) % 1000U) / 1000.0 - 0.5) * 0.2;
        const Direction direction =
            CityGrammar::Detail::Turn(CityGrammar::Detail::DirectionRoundCircle(step), turn);
        const double outM = CityGrammar::Detail::RayOutM(centre, direction, made.mRequest.mOldEdge);
        made.mRequest.mWays.push_back({.mPoints = {CityGrammar::Detail::ToGrid(
                                           CityGrammar::Detail::Moved(centre, direction, outM))},
                                       .mDirection = direction});
    }
    return made;
}

constexpr CityGrammar::Rgb8 kWaterColour{.mRed = 110, .mGreen = 160, .mBlue = 215};
constexpr CityGrammar::Rgb8 kBankColour{.mRed = 170, .mGreen = 205, .mBlue = 150};
constexpr CityGrammar::Rgb8 kRailwayColour{.mRed = 180, .mGreen = 170, .mBlue = 165};
constexpr CityGrammar::Rgb8 kOldEdgeColour{.mRed = 230, .mGreen = 200, .mBlue = 160};
constexpr CityGrammar::Rgb8 kWayColour{.mRed = 40, .mGreen = 40, .mBlue = 40};
constexpr CityGrammar::Rgb8 kFollowColour{.mRed = 200, .mGreen = 60, .mBlue = 40};
constexpr CityGrammar::Rgb8 kPassageColour{.mRed = 230, .mGreen = 30, .mBlue = 150};

// Adds a shape of `rings` or paths, in grid units, to `plan`.
void AddShape(CityGrammar::Plan& plan, CityGrammar::ShapeKind kind, CityGrammar::Rgb8 colour,
              double opacity, std::span<const Ring> rings, double widthM = 0.0) {
    CityGrammar::Shape shape{.mKind = kind,
                             .mColour = colour,
                             .mWidthM = widthM,
                             .mLines = {.mFirst = static_cast<std::uint32_t>(plan.mLines.size())},
                             .mOpacity = opacity};
    for (const Ring& ring : rings) {
        plan.mLines.push_back({.mFirst = static_cast<std::uint32_t>(plan.mPoints.size()),
                               .mCount = static_cast<std::uint32_t>(ring.size())});
        for (const GridPoint& point : ring) {
            plan.mPoints.push_back(
                {.mEast = GuToMetres(point.mEast), .mNorth = GuToMetres(point.mNorth)});
        }
        ++shape.mLines.mCount;
    }
    plan.mShapes.push_back(shape);
}

// Draws the lines, their land, the old edge, the ways, in red where they follow a Line, and the
// Passages of `made` into the PNG `name` among the tests' pictures.
void DrawCase(const SeedCase& made, const std::vector<std::optional<LaidWay>>& result,
              const std::string& name) {
    using CityGrammar::ShapeKind;
    CityGrammar::Plan plan;
    const double halfM = 1500.0;
    plan.mArea = {.mEast = GuToMetres(made.mCentre.mEast) - halfM,
                  .mNorth = GuToMetres(made.mCentre.mNorth) - halfM,
                  .mWidthM = 2.0 * halfM,
                  .mHeightM = 2.0 * halfM};
    AddShape(plan, ShapeKind::Area, kOldEdgeColour, 1.0,
             std::span<const Ring>(&made.mRequest.mOldEdge, 1));
    if (made.mLines.mRailway.has_value()) {
        AddShape(plan, ShapeKind::Area, kRailwayColour, 1.0, made.mLines.mRailway->mLand);
    }
    if (made.mLines.mRiver.has_value()) {
        AddShape(plan, ShapeKind::Area, kBankColour, 1.0, made.mLines.mRiver->mLand);
        AddShape(plan, ShapeKind::Area, kWaterColour, 1.0, made.mLines.mRiver->mWater);
    }
    for (const std::optional<LaidWay>& way : result) {
        if (!way.has_value()) {
            continue;
        }
        const std::size_t from =
            way->mFollows.has_value() ? way->mFollows->mFromPoint : way->mWay.size() - 1;
        const Path before(way->mWay.begin(),
                          way->mWay.begin() + static_cast<std::ptrdiff_t>(from + 1));
        const Path after(way->mWay.begin() + static_cast<std::ptrdiff_t>(from), way->mWay.end());
        AddShape(plan, ShapeKind::Stroke, kWayColour, 1.0, std::span<const Ring>(&before, 1),
                 kMainStreetWidthM);
        if (after.size() >= 2) {
            AddShape(plan, ShapeKind::Stroke, kFollowColour, 1.0, std::span<const Ring>(&after, 1),
                     kMainStreetWidthM);
        }
        for (const WayPassage& passage : way->mPassages) {
            const Ring dot{passage.mMiddle};
            AddShape(plan, ShapeKind::Stroke, kPassageColour, 1.0, std::span<const Ring>(&dot, 1),
                     40.0);
        }
    }
    const CityGrammar::PlanImage image = CityGrammar::RasterisePlan(plan, 1200);
    const Result<std::vector<std::uint8_t>> png = CityGrammar::EncodePng(image);
    ASSERT_TRUE(png.has_value());
    std::ofstream out(std::string(CITY_GRAMMAR_TEST_OUTPUT "/") + name, std::ios::binary);
    out.write(reinterpret_cast<const char*>(png->data()),
              static_cast<std::streamsize>(png->size()));
    EXPECT_TRUE(out.good());
}

// The seeds whose pictures the test over many seeds draws: a river, a railway and both, beside a
// village and in a Borough.
constexpr std::array<std::uint64_t, 6> kDrawnSeeds = {0, 1, 2, 3, 4, 5};

// Lays out every other Main Street of `made` first and fixes its way, as an earlier Phase does, and
// checks the ways of the rest beside them. Returns how many of those join a fixed one.
std::size_t CheckBesideFixed(const SeedCase& made, Counts& counts) {
    WaysRequest earlier = made.mRequest;
    WaysRequest later = made.mRequest;
    earlier.mWays.clear();
    later.mWays.clear();
    for (std::size_t i = 0; i < made.mRequest.mWays.size(); ++i) {
        (i % 2 == 0 ? earlier : later).mWays.push_back(made.mRequest.mWays[i]);
    }
    for (const std::optional<LaidWay>& way : LayWaysAtLines(made.mLines, earlier)) {
        if (way.has_value()) {
            later.mFixed.push_back({.mWay = way->mWay, .mPassages = way->mPassages});
        }
    }
    std::size_t joinsFixed = 0;
    for (const std::optional<LaidWay>& way : LayAndCheck(made.mLines, later, counts)) {
        joinsFixed += way.has_value() && way->mJoins.has_value() && way->mJoins->mFixed ? 1U : 0U;
    }
    return joinsFixed;
}

} // namespace

// Over 200 seeds, the ways keep every rule, laid out all at once and beside fixed ones, and the
// pictures `ways-at-lines-*.png` among the tests' pictures show six of them, and one that comes
// back to the old edge if there is one.
TEST(WaysAtLines, WaysHoldOverManySeedsWithEveryLineSideAndWidth) {
    Counts counts;
    Counts besideFixed;
    std::size_t joinsFixed = 0;
    std::size_t cases = 0;
    std::optional<std::uint64_t> comesBack;
    for (std::uint64_t seed = 0; seed < kSeeds; ++seed) {
        const std::optional<SeedCase> made = CaseOf(seed);
        ASSERT_TRUE(made.has_value()) << seed;
        SCOPED_TRACE(made->mName);
        ++cases;
        const std::size_t back = counts.mComesBack;
        const std::vector<std::optional<LaidWay>> result =
            LayAndCheck(made->mLines, made->mRequest, counts);
        if (std::ranges::find(kDrawnSeeds, seed) != kDrawnSeeds.end()) {
            DrawCase(*made, result, std::format("ways-at-lines-{}.png", seed));
        }
        if (counts.mComesBack > back && !comesBack.has_value()) {
            comesBack = seed;
            DrawCase(*made, result, "ways-at-lines-back.png");
        }
        SCOPED_TRACE("beside fixed ways");
        joinsFixed += CheckBesideFixed(*made, besideFixed);
    }
    std::printf("Over %zu seeds: %zu ways, %zu found none; %zu Passages, %zu follow a Line, %zu "
                "join another, %zu cross both Lines; %zu of those that follow a Line come back to "
                "the old edge, the first at seed %d.\n",
                cases, counts.mWays, counts.mNoWay, counts.mPassages, counts.mFollows,
                counts.mJoins, counts.mBothLines, counts.mComesBack,
                comesBack.has_value() ? static_cast<int>(*comesBack) : -1);
    std::printf("Beside fixed ways: %zu ways, %zu found none; %zu join a fixed one.\n",
                besideFixed.mWays, besideFixed.mNoWay, joinsFixed);
    EXPECT_EQ(cases, kSeeds);
    // The checks ran: many ways cross, follow and join, and some run on the street of the Bank.
    EXPECT_GE(counts.mWays, 4U * kSeeds * 9U / 10U);
    EXPECT_GE(counts.mPassages, kSeeds);
    EXPECT_GE(counts.mFollows, kSeeds);
    EXPECT_GE(counts.mJoins, kSeeds / 5U);
    EXPECT_GT(counts.mSamplesOnLand, 0U);
    EXPECT_GE(joinsFixed, kSeeds / 5U);
}

// ---- The same on every system

// The same input gives the same ways in Debug and Release, on Linux and Windows (ADR 0001).
TEST(WaysAtLines, TheSameInputGivesTheSameWaysOnEverySystem) {
    std::uint64_t hash = 0;
    for (const std::uint64_t seed : {2U, 5U, 11U, 17U}) {
        const std::optional<SeedCase> made = CaseOf(seed);
        ASSERT_TRUE(made.has_value());
        for (const std::optional<LaidWay>& way : LayWaysAtLines(made->mLines, made->mRequest)) {
            if (!way.has_value()) {
                hash = Hash(hash, StreamId::Choice, 0U);
                continue;
            }
            for (const GridPoint& point : way->mWay) {
                hash = Hash(hash, StreamId::Choice, point.mEast, point.mNorth);
            }
            for (const WayPassage& passage : way->mPassages) {
                hash = Hash(hash, StreamId::Choice, static_cast<std::uint64_t>(passage.mLine),
                            passage.mMiddle.mEast, passage.mMiddle.mNorth,
                            std::bit_cast<std::uint64_t>(passage.mAcross.mEast),
                            std::bit_cast<std::uint64_t>(passage.mAcross.mNorth));
            }
            if (way->mFollows.has_value()) {
                hash = Hash(
                    hash, StreamId::Choice, static_cast<std::uint64_t>(way->mFollows->mLine),
                    way->mFollows->mFromPoint, static_cast<std::uint64_t>(way->mFollows->mWay));
            }
            if (way->mJoins.has_value()) {
                hash = Hash(hash, StreamId::Choice, way->mJoins->mFixed, way->mJoins->mIndex);
            }
        }
    }
    EXPECT_EQ(hash, 0x8cf093c0affbd8c7ULL) << std::format("{:#x}", hash);
}
