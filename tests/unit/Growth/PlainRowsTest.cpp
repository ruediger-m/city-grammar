#include "Growth/PlainRows.hpp"

#include "Basics/Hash.hpp"
#include "Blocks/Blocks.hpp"
#include "Geometry/Clipper.hpp"
#include "Geometry/Grid.hpp"
#include "Geometry/Polygon.hpp"
#include "Growth/Directions.hpp"
#include "Growth/LongSide.hpp"
#include "Growth/PieceStreets.hpp"
#include "Layout/Layout.hpp"
#include "Layout/LayoutCheck.hpp"
#include "Layout/StreetLand.hpp"
#include "Lots/Lots.hpp"
#include "Placement/DistrictPlacement.hpp"
#include "Plan/DrawLayout.hpp"
#include "Rules/RuleFile.hpp"
#include "unit/Growth/StreetPieces.hpp"
#include "unit/Rules/RuleFileChecks.hpp"

#include <CityGrammar/Plan.hpp>
#include <CityGrammar/Result.hpp>

#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <format>
#include <fstream>
#include <optional>
#include <span>
#include <string>
#include <utility>
#include <vector>

// The street technique `plain_rows` of the village edge, with the values of the shipped Rule File.

using CityGrammar::Detail::AreaSquareM;
using CityGrammar::Detail::Block;
using CityGrammar::Detail::BuildingPart;
using CityGrammar::Detail::CheckLayout;
using CityGrammar::Detail::Describe;
using CityGrammar::Detail::Direction;
using CityGrammar::Detail::EdgeDirection;
using CityGrammar::Detail::Extent;
using CityGrammar::Detail::ExtentAlong;
using CityGrammar::Detail::GridPoint;
using CityGrammar::Detail::GuToMetres;
using CityGrammar::Detail::Layout;
using CityGrammar::Detail::LayoutMistake;
using CityGrammar::Detail::MetresToGu;
using CityGrammar::Detail::Path;
using CityGrammar::Detail::PieceKey;
using CityGrammar::Detail::PieceStreets;
using CityGrammar::Detail::PlainRow;
using CityGrammar::Detail::PlainRowsValues;
using CityGrammar::Detail::PointM;
using CityGrammar::Detail::Ring;
using CityGrammar::Detail::Rings;
using CityGrammar::Detail::RuleFile;
using CityGrammar::Detail::Street;
using CityGrammar::Detail::StreetPiece;
using CityGrammar::Detail::ToGrid;
using CityGrammar::Detail::ToMetres;
using CityGrammar::Detail::TwiceAreaToSquareMetres;
using CityGrammar::Detail::TwiceSignedArea;
using StreetPieces::Kind;

namespace {

constexpr Direction kEast{.mEast = 1.0, .mNorth = 0.0};
constexpr Kind kVillageEdge{
    .mEra = StreetPieces::kContemporary, .mName = "village_edge", .mIsGrid = false};

// How many random pieces the tests over many pieces lay out.
constexpr std::uint64_t kRandomPieces = 240;

// Half the width of the streets round the pieces made by hand: Main Streets 12 m wide.
constexpr double kHalfMainStreetM = 6.0;

PlainRowsValues ValuesOf(const Kind& kind) {
    return {.mBlockLengthM = StreetPieces::StreetsNumber(kind, "block_length"),
            .mStreetM = StreetPieces::StreetsNumber(kind, "street")};
}

PlainRowsValues VillageValues(double blockLengthM = 0.0) {
    PlainRowsValues values = ValuesOf(kVillageEdge);
    if (blockLengthM > 0.0) {
        values.mBlockLengthM = blockLengthM;
    }
    return values;
}

PieceStreets RowsOf(const StreetPiece& piece, const Direction& along, std::uint64_t seed,
                    const PlainRowsValues& values = VillageValues()) {
    return CityGrammar::Detail::PlainRows(piece, along, values,
                                          PieceKey{.mSeed = seed, .mPhase = 1, .mPiece = 0});
}

// A rectangle from the origin with Main Streets round it, and none on the edges `without`.
StreetPiece Rectangle(double eastM, double northM, std::span<const std::size_t> without = {}) {
    StreetPiece piece = StreetPieces::Rectangle(eastM, northM, kHalfMainStreetM);
    for (const std::size_t edge : without) {
        piece.mHalfWidthGuOfEachEdge[edge].reset();
    }
    return piece;
}

bool RunsNorth(const Street& street) {
    const Path& line = street.mCentreLine;
    return std::abs(line.back().mNorth - line.front().mNorth) >
           std::abs(line.back().mEast - line.front().mEast);
}

// How many rows, row streets and cross streets a piece along east got.
struct Counted {
    std::size_t mRows = 0;
    std::size_t mRowStreets = 0;
    std::size_t mCrossStreets = 0;
};

Counted Count(const PieceStreets& streets) {
    Counted counted{.mRows = streets.mPlainRows.size()};
    for (const Street& street : streets.mStreets) {
        (RunsNorth(street) ? counted.mCrossStreets : counted.mRowStreets) += 1;
    }
    return counted;
}

// How deep the convex ring `points` is on average across `along`, as PlainRows measures it: its
// area divided by its length along `along` halfway across it.
double MeanDepthM(std::span<const PointM> points, const Direction& along) {
    const Direction across = CityGrammar::Detail::LeftOf(along);
    const Extent extent = ExtentAlong(points, across);
    const double halfwayM = (extent.mLeastM + extent.mLargestM) / 2.0;
    std::vector<double> atM;
    for (std::size_t i = 0; i < points.size(); ++i) {
        const PointM& a = points[i];
        const PointM& b = points[(i + 1) % points.size()];
        const double sideA = CityGrammar::Detail::Along(a, across) - halfwayM;
        const double sideB = CityGrammar::Detail::Along(b, across) - halfwayM;
        if ((sideA > 0.0) != (sideB > 0.0) && sideA != sideB) {
            const double share = sideA / (sideA - sideB);
            atM.push_back(
                CityGrammar::Detail::Along(a, along) +
                ((CityGrammar::Detail::Along(b, along) - CityGrammar::Detail::Along(a, along)) *
                 share));
        }
    }
    EXPECT_EQ(atM.size(), 2U);
    if (atM.size() != 2) {
        return 0.0;
    }
    return AreaSquareM(points) / std::abs(atM[1] - atM[0]);
}

std::vector<PointM> InMetres(const Ring& ring) {
    std::vector<PointM> points;
    for (const GridPoint& point : ring) {
        points.push_back(ToMetres(point));
    }
    return points;
}

// Whether `point` lies inside the convex ring `ring`, counter-clockwise, or on it.
bool Inside(std::span<const PointM> ring, const PointM& point) {
    for (std::size_t i = 0; i < ring.size(); ++i) {
        const PointM& a = ring[i];
        const PointM& b = ring[(i + 1) % ring.size()];
        const double cross = ((b.mEastM - a.mEastM) * (point.mNorthM - a.mNorthM)) -
                             ((b.mNorthM - a.mNorthM) * (point.mEastM - a.mEastM));
        if (cross < 0.0) {
            return false;
        }
    }
    return true;
}

// The options of the random pieces of the village edge: 0.5 to 12 ha, Main Streets or streets
// round them, half of them with an edge without a street, a quarter of those with a second.
constexpr StreetPieces::RandomPieceOptions kVillageOptions{.mLeastSquareM = 5'000.0,
                                                           .mLargestSquareM = 120'000.0,
                                                           .mWithoutStreetShare = 0.5,
                                                           .mSecondWithoutStreetShare = 0.25,
                                                           .mHalfWidthsM = {6.0, 4.0, 6.0, 7.5}};

// A random piece laid out along the direction of its longest edge, with its Layout.
struct Case {
    StreetPiece mPiece = {};
    Direction mLongSide = {};
    PieceStreets mStreets = {};
    Layout mLayout = {};
};

const std::vector<Case>& RandomCases() {
    static std::vector<Case> sCases;
    if (sCases.empty()) {
        for (std::uint64_t index = 0; index < kRandomPieces; ++index) {
            Case laidOut{.mPiece = StreetPieces::RandomPiece(index, kVillageOptions)};
            laidOut.mLongSide = EdgeDirection(
                laidOut.mPiece, CityGrammar::Detail::LongestEdge(laidOut.mPiece.mRing));
            laidOut.mStreets = RowsOf(laidOut.mPiece, laidOut.mLongSide, index);
            laidOut.mLayout =
                StreetPieces::LayoutOf(kVillageEdge, laidOut.mPiece, laidOut.mStreets);
            sCases.push_back(std::move(laidOut));
        }
    }
    return sCases;
}

double PieceSquareM(const StreetPiece& piece) {
    return TwiceAreaToSquareMetres(TwiceSignedArea(piece.mRing));
}

} // namespace

// ---- Values

TEST(PlainRows, ReadsBlockLength125AndStreet8FromTheRuleFile) {
    const PlainRowsValues values = VillageValues();
    EXPECT_EQ(values.mBlockLengthM, 125.0);
    EXPECT_EQ(values.mStreetM, 8.0);
}

// ---- Rectangles

TEST(PlainRows, GivesTheRowsAndCrossStreetsOfARectangleWithStreetsAllRound) {
    // 420 by 240 m between the centre lines of Main Streets 12 m wide: the land is 408 by 228 m.
    // Rows: 4 of (228 - 3 * 8) / 4 = 51 m are nearest to 56 m; 3 would be 70.7 m.
    // Cross streets: (408 + 8) / (80 + 8) = 4.7, so 5 Blocks; 416 / 133 = 3.1, so 3; 416 / 208 = 2.
    const StreetPiece piece = Rectangle(420.0, 240.0);
    const std::array<std::pair<double, std::size_t>, 3> blocks = {
        {{80.0, 5}, {125.0, 3}, {200.0, 2}}};
    for (const auto& [lengthM, perRow] : blocks) {
        SCOPED_TRACE(lengthM);
        for (std::uint64_t seed = 0; seed < 10; ++seed) {
            const PieceStreets streets = RowsOf(piece, kEast, seed, VillageValues(lengthM));
            const Counted counted = Count(streets);
            EXPECT_EQ(counted.mRows, 4U);
            EXPECT_EQ(counted.mRowStreets, 3U);
            EXPECT_EQ(counted.mCrossStreets, 4 * (perRow - 1));
            for (const PlainRow& row : streets.mPlainRows) {
                EXPECT_FALSE(row.mIsField);
                EXPECT_NEAR(MeanDepthM(row.mLandM, row.mAlong), 51.0, 0.01);
            }
        }
    }
}

TEST(PlainRows, GivesTheRowsAndCrossStreetsOfARectangleWithAFieldSide) {
    // The same rectangle without a street on its south edge: the land is 408 by 234 m. With a
    // field row half as deep as the others, 4 rows: (234 - 3 * 8) / 3.5 = 60 m and 30 m beside
    // the field. 5 rows would be 44.9 m, 3 rows 87.2 m.
    const std::array<std::size_t, 1> south = {0};
    const StreetPiece piece = Rectangle(420.0, 240.0, south);
    const std::array<std::pair<double, std::size_t>, 3> blocks = {
        {{80.0, 5}, {125.0, 3}, {200.0, 2}}};
    for (const auto& [lengthM, perRow] : blocks) {
        SCOPED_TRACE(lengthM);
        for (std::uint64_t seed = 0; seed < 10; ++seed) {
            const PieceStreets streets = RowsOf(piece, kEast, seed, VillageValues(lengthM));
            const Counted counted = Count(streets);
            ASSERT_EQ(counted.mRows, 4U);
            EXPECT_EQ(counted.mRowStreets, 3U);
            EXPECT_EQ(counted.mCrossStreets, 4 * (perRow - 1));
            for (std::size_t row = 0; row < streets.mPlainRows.size(); ++row) {
                const PlainRow& laidOut = streets.mPlainRows[row];
                EXPECT_EQ(laidOut.mIsField, row == 0);
                EXPECT_NEAR(MeanDepthM(laidOut.mLandM, laidOut.mAlong), row == 0 ? 30.0 : 60.0,
                            0.01);
            }
        }
    }
    // With the north edge too, the land is 240 m deep: two field rows and three others of
    // (240 - 4 * 8) / 4 = 52 m, nearer to 56 m than three of 72 m and two of 36 m.
    const std::array<std::size_t, 2> both = {0, 2};
    const PieceStreets streets = RowsOf(Rectangle(420.0, 240.0, both), kEast, 1);
    ASSERT_EQ(streets.mPlainRows.size(), 5U);
    EXPECT_TRUE(streets.mPlainRows.front().mIsField);
    EXPECT_TRUE(streets.mPlainRows.back().mIsField);
    EXPECT_NEAR(MeanDepthM(streets.mPlainRows[1].mLandM, kEast), 52.0, 0.01);
    EXPECT_NEAR(MeanDepthM(streets.mPlainRows.back().mLandM, kEast), 26.0, 0.01);
}

TEST(PlainRows, SpreadsTheCrossStreetsUpTo15PercentOfTheEvenDistanceOffTheirPlaces) {
    // One row of land 408 by 88 m: 3 Blocks, cross streets planned at 6 + 138.7 - 4 and
    // 6 + 277.3 - 4 m east, up to 20.8 m off.
    const StreetPiece piece = Rectangle(420.0, 100.0);
    const double evenM = (408.0 + 8.0) / 3.0;
    double mostOffM = 0.0;
    for (std::uint64_t seed = 0; seed < 200; ++seed) {
        const PieceStreets streets = RowsOf(piece, kEast, seed);
        ASSERT_EQ(streets.mStreets.size(), 2U);
        std::vector<double> eastM;
        for (const Street& street : streets.mStreets) {
            eastM.push_back(GuToMetres(street.mCentreLine.front().mEast));
        }
        std::ranges::sort(eastM);
        for (std::size_t k = 0; k < 2; ++k) {
            const double offM = eastM[k] - (6.0 + (evenM * static_cast<double>(k + 1)) - 4.0);
            EXPECT_LE(std::abs(offM), 0.15 * evenM + 0.01);
            mostOffM = std::max(mostOffM, std::abs(offM));
        }
    }
    std::printf("The cross streets lie up to %.1f m off their places, of %.1f m.\n", mostOffM,
                0.15 * evenM);
    EXPECT_GT(mostOffM, 0.13 * evenM);
}

// ---- Pieces made by hand

TEST(PlainRows, LetsTheRowsOfAWedgeShareIt) {
    // The south edge is 500 m long, the north edge runs from 300 m at the east to 180 m at the
    // west: the rows turn from east towards its direction and are deeper at the east.
    const std::array<PointM, 4> ring = {{{.mEastM = 0.0, .mNorthM = 0.0},
                                         {.mEastM = 500.0, .mNorthM = 0.0},
                                         {.mEastM = 500.0, .mNorthM = 300.0},
                                         {.mEastM = 0.0, .mNorthM = 180.0}}};
    const StreetPiece piece = StreetPieces::PieceOf(ring, kHalfMainStreetM);
    const PieceStreets streets = RowsOf(piece, kEast, 3);
    // Four rows of about 50 m would be nearer to 56 m where they are measured, but about 38 m deep
    // at the west, too shallow for a Block at that end. So there are three, each with cross
    // streets.
    ASSERT_EQ(streets.mPlainRows.size(), 3U);
    EXPECT_GE(Count(streets).mCrossStreets, 6U);
    // Each row street rises to the east, by more the further north it lies, and less than the
    // north edge.
    std::vector<std::pair<double, double>> slopes;
    for (const Street& street : streets.mStreets) {
        if (RunsNorth(street)) {
            continue;
        }
        const PointM from = ToMetres(street.mCentreLine.front());
        const PointM to = ToMetres(street.mCentreLine.back());
        slopes.emplace_back((from.mNorthM + to.mNorthM) / 2.0,
                            (to.mNorthM - from.mNorthM) / (to.mEastM - from.mEastM));
    }
    ASSERT_EQ(slopes.size(), streets.mPlainRows.size() - 1);
    std::ranges::sort(slopes);
    double before = 0.0;
    for (const auto& [northM, slope] : slopes) {
        EXPECT_GT(slope, before) << northM;
        EXPECT_LT(slope, 120.0 / 500.0) << northM;
        before = slope;
    }
    // Every row is deeper at the east than at the west, by about the share of the wedge.
    for (const PlainRow& row : streets.mPlainRows) {
        const auto depthAt = [&row](double eastM) {
            double leastM = 1e9;
            double mostM = -1e9;
            for (std::size_t i = 0; i < row.mLandM.size(); ++i) {
                const PointM& a = row.mLandM[i];
                const PointM& b = row.mLandM[(i + 1) % row.mLandM.size()];
                if ((a.mEastM - eastM) * (b.mEastM - eastM) > 0.0 || a.mEastM == b.mEastM) {
                    continue;
                }
                const double northM = a.mNorthM + ((b.mNorthM - a.mNorthM) * (eastM - a.mEastM) /
                                                   (b.mEastM - a.mEastM));
                leastM = std::min(leastM, northM);
                mostM = std::max(mostM, northM);
            }
            return mostM - leastM;
        };
        const double share = depthAt(450.0) / depthAt(50.0);
        EXPECT_GT(share, 1.25);
        EXPECT_LT(share, 2.0);
        EXPECT_GE(MeanDepthM(row.mLandM, row.mAlong), 46.0);
        EXPECT_LE(MeanDepthM(row.mLandM, row.mAlong), 80.0);
    }
}

TEST(PlainRows, KeepsAPieceLessThan100MetresDeepOneRowWithOnlyCrossStreets) {
    // Land 98 and 102 m deep between Main Streets, and 78 and 86 m beside the field, where the two
    // rows would be 25 + 8 + 45 m deep at 78 m.
    const std::array<std::size_t, 1> south = {0};
    const std::array<std::tuple<double, bool, std::size_t>, 4> pieces = {
        {{110.0, false, 1}, {114.0, false, 2}, {84.0, true, 1}, {92.0, true, 2}}};
    for (const auto& [northM, field, rows] : pieces) {
        SCOPED_TRACE(std::format("{} m, field side {}", northM, field));
        const StreetPiece piece =
            field ? Rectangle(420.0, northM, south) : Rectangle(420.0, northM);
        const Counted counted = Count(RowsOf(piece, kEast, 2));
        EXPECT_EQ(counted.mRows, rows);
        EXPECT_EQ(counted.mRowStreets, rows - 1);
        EXPECT_EQ(counted.mCrossStreets, 2 * rows);
    }
}

TEST(PlainRows, DividesATriangleIntoRowsThatKeepTheirDepths) {
    // The tip of a triangle reaches far beyond the line across it through its centroid, where the
    // rows are measured at first, unless it lies above the middle of the long side.
    for (const double eastM : {0.0, 100.0, 200.0, 300.0}) {
        for (const double northM : {200.0, 260.0}) {
            SCOPED_TRACE(std::format("tip at {}, {}", eastM, northM));
            const std::array<PointM, 3> ring = {{{.mEastM = 0.0, .mNorthM = 0.0},
                                                 {.mEastM = 400.0, .mNorthM = 0.0},
                                                 {.mEastM = eastM, .mNorthM = northM}}};
            const StreetPiece piece = StreetPieces::PieceOf(ring, kHalfMainStreetM);
            const PieceStreets streets = RowsOf(piece, kEast, 5);
            EXPECT_GE(streets.mPlainRows.size(), 2U);
            for (const PlainRow& row : streets.mPlainRows) {
                EXPECT_GE(MeanDepthM(row.mLandM, row.mAlong), 46.0);
                EXPECT_LE(MeanDepthM(row.mLandM, row.mAlong), 80.0);
            }
        }
    }
}

TEST(PlainRows, TakesTheLeastTooDeepRowsWhereNoNumberOfRowsKeepsToTheDepths) {
    // Beside one field, two rows fill at most 40 + 8 + 80 = 128 m, and three at least
    // 25 + 2 * 8 + 2 * 46 = 133 m. Land 130 m deep gets two, one of them 2 m too deep.
    const std::array<std::size_t, 1> south = {0};
    const PieceStreets one = RowsOf(Rectangle(420.0, 136.0, south), kEast, 5);
    ASSERT_EQ(one.mPlainRows.size(), 2U);
    EXPECT_TRUE(one.mPlainRows[0].mIsField);
    EXPECT_NEAR(MeanDepthM(one.mPlainRows[0].mLandM, kEast), 40.0, 0.01);
    EXPECT_NEAR(MeanDepthM(one.mPlainRows[1].mLandM, kEast), 82.0, 0.01);
    // Between two fields, two rows fill at most 40 + 8 + 40 = 88 m, and three at least
    // 25 + 8 + 46 + 8 + 25 = 112 m. Land 100 m deep gets two of 46 m, each with a street.
    const std::array<std::size_t, 2> both = {0, 2};
    const PieceStreets two = RowsOf(Rectangle(420.0, 100.0, both), kEast, 5);
    ASSERT_EQ(two.mPlainRows.size(), 2U);
    for (const PlainRow& row : two.mPlainRows) {
        EXPECT_TRUE(row.mIsField);
        EXPECT_NEAR(MeanDepthM(row.mLandM, kEast), 46.0, 0.01);
    }
}

TEST(PlainRows, TakesAnEdgeWithoutAStreetForAFieldSideOnlyIfItReachesHalfTheLand) {
    // The north side has two edges: one of 270 m along the rows and one of 150 m at 15 degrees to
    // them, which is 37 % of the 408 m of the land.
    const std::array<PointM, 5> ring = {{{.mEastM = 0.0, .mNorthM = 0.0},
                                         {.mEastM = 420.0, .mNorthM = 0.0},
                                         {.mEastM = 420.0, .mNorthM = 200.0},
                                         {.mEastM = 270.0, .mNorthM = 240.0},
                                         {.mEastM = 0.0, .mNorthM = 240.0}}};
    const auto hasFieldRow = [&ring](std::size_t without) {
        StreetPiece piece = StreetPieces::PieceOf(ring, kHalfMainStreetM);
        piece.mHalfWidthGuOfEachEdge[without].reset();
        const PieceStreets streets = RowsOf(piece, kEast, 5);
        EXPECT_GE(streets.mPlainRows.size(), 3U);
        return streets.mPlainRows.back().mIsField;
    };
    EXPECT_TRUE(hasFieldRow(3));
    EXPECT_FALSE(hasFieldRow(2));
}

TEST(PlainRows, TurnsNoRowTowardsAnEdgeAtMoreThan45DegreesToTheLongestOne) {
    // The north side has an edge of 220 m at 55 degrees to the longest one, and a shorter one of
    // 200 m along it. The rows follow the shorter one.
    const std::array<PointM, 5> ring = {{{.mEastM = 0.0, .mNorthM = 0.0},
                                         {.mEastM = 326.0, .mNorthM = 0.0},
                                         {.mEastM = 326.0, .mNorthM = 60.0},
                                         {.mEastM = 200.0, .mNorthM = 240.0},
                                         {.mEastM = 0.0, .mNorthM = 240.0}}};
    const PieceStreets streets = RowsOf(StreetPieces::PieceOf(ring, kHalfMainStreetM), kEast, 5);
    ASSERT_GE(streets.mPlainRows.size(), 3U);
    for (const PlainRow& row : streets.mPlainRows) {
        EXPECT_EQ(row.mAlong.mNorth, 0.0);
    }
}

TEST(PlainRows, LeavesOutStreetsThatReachNoStreetRoundThePiece) {
    // One row 420 m long between two fields. With a street only at one short edge, cross streets
    // would run from field to field and reach nothing. With one along the row they reach it.
    const std::array<std::size_t, 3> onlyEast = {0, 2, 3};
    const StreetPiece cutOff = Rectangle(420.0, 60.0, onlyEast);
    const PieceStreets none = RowsOf(cutOff, kEast, 5);
    EXPECT_TRUE(none.mStreets.empty());
    EXPECT_TRUE(CheckLayout(StreetPieces::LayoutOf(kVillageEdge, cutOff, none)).empty());
    const std::array<std::size_t, 3> onlySouth = {1, 2, 3};
    const StreetPiece reached = Rectangle(420.0, 60.0, onlySouth);
    const PieceStreets some = RowsOf(reached, kEast, 5);
    EXPECT_EQ(Count(some).mCrossStreets, 2U);
    EXPECT_TRUE(CheckLayout(StreetPieces::LayoutOf(kVillageEdge, reached, some)).empty());
    // With two rows, the cross streets reach the street at the short edge through the row street.
    const StreetPiece twoRows = Rectangle(420.0, 80.0, onlyEast);
    const PieceStreets through = RowsOf(twoRows, kEast, 5);
    EXPECT_EQ(Count(through).mRowStreets, 1U);
    EXPECT_EQ(Count(through).mCrossStreets, 4U);
    EXPECT_TRUE(CheckLayout(StreetPieces::LayoutOf(kVillageEdge, twoRows, through)).empty());
}

TEST(PlainRows, GivesAPieceTooSmallForAnyStreetNone) {
    // Land 68 by 68 m: no row street, and a cross street would leave Blocks less than 40 m long.
    const PieceStreets streets = RowsOf(Rectangle(80.0, 80.0), kEast, 4);
    EXPECT_TRUE(streets.mStreets.empty());
    EXPECT_EQ(streets.mBlocksM.size(), 1U);
    ASSERT_EQ(streets.mPlainRows.size(), 1U);
    // Land 68 m by 40 m beside a field and Main Streets: a Block of the field row may be 25 m deep,
    // but none may be less than 40 m long.
    const std::array<std::size_t, 1> south = {0};
    EXPECT_TRUE(RowsOf(Rectangle(80.0, 46.0, south), kEast, 4).mStreets.empty());
}

namespace {

// `piece` with an older street that arrives at `at`, `widthM` wide, from `arriving`.
StreetPiece WithOlder(StreetPiece piece, const PointM& at, const Direction& arriving) {
    piece.mOlderStreets.push_back({.mPoint = ToGrid(at), .mArriving = arriving, .mWidthM = 8.0});
    return piece;
}

const Street* EndingAt(const PieceStreets& streets, const GridPoint& point) {
    for (const Street& street : streets.mStreets) {
        if (street.mCentreLine.front() == point || street.mCentreLine.back() == point) {
            return &street;
        }
    }
    return nullptr;
}

// The tangents of 23 and 27 degrees: just within and just beyond the angle of about 25 degrees up
// to which a new street goes on from an older one.
constexpr double kTan23 = 0.4245;
constexpr double kTan27 = 0.5095;

constexpr Direction kNorth{.mEast = 0.0, .mNorth = 1.0};

} // namespace

TEST(PlainRows, LetsACrossStreetGoOnFromAnOlderStreetButNotOneTooFarAwayOrAtTooFlatAnAngle) {
    // The rectangle of 420 by 240 m: in the first row, the cross streets are planned at
    // 6 + 138.7 - 4 = 140.7 and 279.3 m east, up to 20.8 m off, and reach 45 m from there. An
    // older street at 163 m is always within reach of the first, but never within the 1 m in which
    // any street ends on it; one at 210 m is never within reach of either.
    const StreetPiece rectangle = Rectangle(420.0, 240.0);
    using CityGrammar::Detail::Turn;
    std::size_t movedRowStreets = 0;
    for (std::uint64_t seed = 0; seed < 20; ++seed) {
        SCOPED_TRACE(std::format("seed {}", seed));
        const PointM near{.mEastM = 163.0, .mNorthM = 0.0};
        const PieceStreets goesOn =
            RowsOf(WithOlder(rectangle, near, Turn(kNorth, -kTan23)), kEast, seed);
        const Street* onOlder = EndingAt(goesOn, ToGrid(near));
        ASSERT_NE(onOlder, nullptr);
        EXPECT_TRUE(RunsNorth(*onOlder));
        EXPECT_EQ(Count(goesOn).mCrossStreets, 8U);
        const PieceStreets tooFlat =
            RowsOf(WithOlder(rectangle, near, Turn(kNorth, -kTan27)), kEast, seed);
        EXPECT_EQ(EndingAt(tooFlat, ToGrid(near)), nullptr);
        const PointM far{.mEastM = 210.0, .mNorthM = 0.0};
        EXPECT_EQ(EndingAt(RowsOf(WithOlder(rectangle, far, kNorth), kEast, seed), ToGrid(far)),
                  nullptr);

        // A row street goes on from an older street at the west edge 3 m off its place at 61 m
        // north, where the rows keep 54 and 48 m deep, but not from one 24 m off.
        const PointM side{.mEastM = 0.0, .mNorthM = 64.0};
        const PieceStreets row = RowsOf(WithOlder(rectangle, side, kEast), kEast, seed);
        const Street* onSide = EndingAt(row, ToGrid(side));
        ASSERT_NE(onSide, nullptr);
        EXPECT_FALSE(RunsNorth(*onSide));
        movedRowStreets += 1;
        const PointM tooFar{.mEastM = 0.0, .mNorthM = 85.0};
        EXPECT_EQ(
            EndingAt(RowsOf(WithOlder(rectangle, tooFar, kEast), kEast, seed), ToGrid(tooFar)),
            nullptr);
    }
    EXPECT_EQ(movedRowStreets, 20U);
}

TEST(PlainRows, MovesARowStreetOntoAnOlderStreetOnlyIfBothRowsKeepTheirDepths) {
    // Land 408 by 112 m between Main Streets: two rows of 52 m, the row street at 58 + 6 = 64 m
    // north. An older street at 50 m north is 14 m off, within reach, but would leave the row
    // below 38 m deep.
    const StreetPiece piece = Rectangle(420.0, 124.0);
    const PointM at{.mEastM = 420.0, .mNorthM = 50.0};
    const PieceStreets streets =
        RowsOf(WithOlder(piece, at, CityGrammar::Detail::Opposite(kEast)), kEast, 6);
    EXPECT_EQ(EndingAt(streets, ToGrid(at)), nullptr);
    EXPECT_EQ(Count(streets).mRowStreets, 1U);
    // At 60 m it does.
    const PointM within{.mEastM = 420.0, .mNorthM = 60.0};
    EXPECT_NE(
        EndingAt(RowsOf(WithOlder(piece, within, CityGrammar::Detail::Opposite(kEast)), kEast, 6),
                 ToGrid(within)),
        nullptr);
}

TEST(PlainRows, EndsTwoCrossStreetsOfNeighbouringRowsLessThan1MetreApartAtOnePoint) {
    // Over many seeds, cross streets of neighbouring rows that end on the street between them
    // either share a point or lie at least 1 m apart.
    const StreetPiece piece = Rectangle(420.0, 240.0);
    std::size_t shared = 0;
    for (std::uint64_t seed = 0; seed < 4000; ++seed) {
        const PieceStreets streets = RowsOf(piece, kEast, seed);
        for (const Street& street : streets.mStreets) {
            if (RunsNorth(street)) {
                continue;
            }
            const Path& line = street.mCentreLine;
            for (std::size_t i = 1; i + 1 < line.size(); ++i) {
                for (std::size_t j = i + 1; j + 1 < line.size(); ++j) {
                    EXPECT_GE(CityGrammar::Detail::DistanceM(line[i], line[j]), 1.0)
                        << "seed " << seed;
                }
            }
            for (std::size_t i = 1; i + 1 < line.size(); ++i) {
                std::size_t ending = 0;
                for (const Street& other : streets.mStreets) {
                    ending += other.mCentreLine.front() == line[i] ? 1U : 0U;
                    ending += other.mCentreLine.back() == line[i] ? 1U : 0U;
                }
                shared += ending == 2 ? 1U : 0U;
            }
        }
    }
    std::printf("%zu points are shared by two cross streets.\n", shared);
    EXPECT_GT(shared, 0U);
}

// ---- Random pieces

TEST(PlainRows, LaysOutRandomPiecesWhoseStreetsMeetOnlyAtSharedPoints) {
    std::size_t withStreets = 0;
    std::size_t withField = 0;
    for (std::size_t index = 0; index < kRandomPieces; ++index) {
        const Case& laidOut = RandomCases()[index];
        SCOPED_TRACE(std::format("piece {}", index));
        EXPECT_TRUE(StreetPieces::MeetOnlyAtSharedPoints(laidOut.mPiece, laidOut.mStreets));
        for (const Street& street : laidOut.mStreets.mStreets) {
            EXPECT_FALSE(street.mIsMainStreet);
            EXPECT_EQ(street.mHalfWidthGu, MetresToGu(4.0));
        }
        withStreets += laidOut.mStreets.mStreets.empty() ? 0U : 1U;
        withField +=
            std::ranges::any_of(laidOut.mStreets.mPlainRows, &PlainRow::mIsField) ? 1U : 0U;
    }
    std::printf("Of %llu pieces, %zu have streets and %zu a field row.\n",
                static_cast<unsigned long long>(kRandomPieces), withStreets, withField);
    EXPECT_GT(withStreets, kRandomPieces * 9 / 10);
    EXPECT_GT(withField, kRandomPieces / 5);
}

TEST(PlainRows, LaysOutRandomPiecesWhoseBlocksCoverTheLandWithoutAMistake) {
    double worstShare = 0.0;
    for (std::size_t index = 0; index < kRandomPieces; ++index) {
        const Case& laidOut = RandomCases()[index];
        SCOPED_TRACE(std::format("piece {}", index));
        for (const LayoutMistake& mistake : CheckLayout(laidOut.mLayout)) {
            ADD_FAILURE() << Describe(mistake);
        }
        const std::optional<Rings> streetLand =
            CityGrammar::Detail::StreetLand(laidOut.mLayout.mStreets);
        ASSERT_TRUE(streetLand.has_value());
        const std::optional<Rings> land =
            CityGrammar::Detail::Boolean(CityGrammar::Detail::BooleanOperation::Difference,
                                         laidOut.mLayout.mDistricts[0].mOutline, *streetLand);
        ASSERT_TRUE(land.has_value());
        const double landSquareM =
            TwiceAreaToSquareMetres(TwiceSignedArea(std::span<const Ring>(*land)));
        double blocksSquareM = 0.0;
        for (const Block& block : laidOut.mLayout.mBlocks) {
            blocksSquareM +=
                TwiceAreaToSquareMetres(TwiceSignedArea(std::span<const Ring>(block.mArea)));
        }
        const double share = std::abs(landSquareM - blocksSquareM) / landSquareM;
        EXPECT_LT(share, 0.002) << landSquareM << " " << blocksSquareM;
        worstShare = std::max(worstShare, share);
        EXPECT_EQ(laidOut.mLayout.mBlocks.size(), laidOut.mStreets.mBlocksM.size());
    }
    std::printf("The Blocks cover the land beside the streets up to %.4f %%.\n",
                worstShare * 100.0);
}

TEST(PlainRows, KeepsTheRowsOfRandomPiecesToTheirDepths) {
    // Only a piece less than 100 m deep, or 80 m with a field side, is one row. Some depths beside
    // a field lie between what two rows and three can fill, and the rows that are the least too
    // deep fill those: a few pieces, by a few metres.
    std::size_t checked = 0;
    std::size_t tooDeep = 0;
    for (std::size_t index = 0; index < kRandomPieces; ++index) {
        const Case& laidOut = RandomCases()[index];
        SCOPED_TRACE(std::format("piece {}", index));
        const std::vector<PlainRow>& rows = laidOut.mStreets.mPlainRows;
        if (rows.size() < 2) {
            ASSERT_EQ(rows.size(), 1U);
            EXPECT_LT(MeanDepthM(rows.front().mLandM, rows.front().mAlong),
                      rows.front().mIsField ? 80.0 : 100.0);
            continue;
        }
        const bool besideField = std::ranges::any_of(rows, &PlainRow::mIsField);
        double tooDeepM = 0.0;
        for (const PlainRow& row : rows) {
            const double depthM = MeanDepthM(row.mLandM, row.mAlong);
            EXPECT_GE(depthM, row.mIsField ? 25.0 : 46.0) << "field " << row.mIsField;
            tooDeepM = std::max(tooDeepM, depthM - (row.mIsField ? 40.0 : 80.0));
            ++checked;
        }
        EXPECT_LE(tooDeepM, besideField ? 5.0 : 0.0);
        tooDeep += tooDeepM > 0.0 ? 1U : 0U;
    }
    std::printf("%zu rows checked; %zu pieces have a row that is too deep.\n", checked, tooDeep);
    EXPECT_LE(tooDeep, kRandomPieces / 100);
    EXPECT_GT(checked, kRandomPieces * 2);
}

TEST(PlainRows, MakesTheMiddleBlockAboutBlockLengthLongAnd56MetresDeep) {
    std::vector<double> lengthsM;
    std::vector<double> depthsM;
    for (const Case& laidOut : RandomCases()) {
        for (const Block& block : laidOut.mLayout.mBlocks) {
            const std::vector<PointM> points = InMetres(block.mArea.front());
            PointM centroid{};
            for (const PointM& point : points) {
                centroid.mEastM += point.mEastM / static_cast<double>(points.size());
                centroid.mNorthM += point.mNorthM / static_cast<double>(points.size());
            }
            const auto row = std::ranges::find_if(
                laidOut.mStreets.mPlainRows,
                [&centroid](const PlainRow& each) { return Inside(each.mLandM, centroid); });
            ASSERT_NE(row, laidOut.mStreets.mPlainRows.end());
            const Extent extent = ExtentAlong(points, row->mAlong);
            const double lengthM = extent.mLargestM - extent.mLeastM;
            lengthsM.push_back(lengthM);
            if (!row->mIsField) {
                depthsM.push_back(MeanDepthM(points, row->mAlong));
            }
        }
    }
    ASSERT_GT(depthsM.size(), kRandomPieces * 3);
    std::ranges::sort(lengthsM);
    std::ranges::sort(depthsM);
    const double lengthM = lengthsM[lengthsM.size() / 2];
    const double depthM = depthsM[depthsM.size() / 2];
    std::printf("Of %zu Blocks the middle one is %.1f m long; of %zu with houses on both sides the "
                "middle one is %.1f m deep.\n",
                lengthsM.size(), lengthM, depthsM.size(), depthM);
    EXPECT_NEAR(lengthM, 125.0, 0.15 * 125.0);
    EXPECT_NEAR(depthM, 56.0, 0.1 * 56.0);
}

// ---- What the streets don't depend on

namespace {

// A hash of the streets and the points on the edges that `laidOut` gives.
std::uint64_t HashOf(const PieceStreets& laidOut) {
    using CityGrammar::Detail::Hash;
    using CityGrammar::Detail::StreamId;
    std::uint64_t hash = 0;
    for (const Street& street : laidOut.mStreets) {
        hash = Hash(hash, StreamId::Shares, street.mHalfWidthGu, street.mCentreLine.size());
        for (const GridPoint& point : street.mCentreLine) {
            hash = Hash(hash, StreamId::Shares, point.mEast, point.mNorth);
        }
    }
    for (const auto& point : laidOut.mEdgePoints) {
        hash = Hash(hash, StreamId::Shares, point.mEdge, point.mPoint.mEast, point.mPoint.mNorth);
    }
    return hash;
}

// The facts of a village that asks for 300 Main Buildings.
const CityGrammar::Detail::PhaseFacts kVillageFacts{.mRank = "village",
                                                    .mRegion = "north",
                                                    .mMainBuildings = 300.0,
                                                    .mSettlementMainBuildings = 400.0};

// `layout` of a village, with the Lots of `file` added, and with buildings placed if `place`.
void AddLotsAndBuildings(Layout& layout, const RuleFile& file, std::uint64_t seed, bool place) {
    layout.mPhases.front().mRank = kVillageFacts.mRank;
    const CityGrammar::Result<void> lots =
        CityGrammar::Detail::AddLots(layout, 0, file, seed, kVillageFacts, nullptr);
    ASSERT_TRUE(lots.has_value()) << lots.error().mMessage;
    if (!place) {
        return;
    }
    const CityGrammar::Detail::PlacementSettings settings{
        .mSeed = seed, .mPhase = 0, .mPhaseFacts = kVillageFacts, .mCentre = layout.mCentre};
    const CityGrammar::Result<void> placed =
        CityGrammar::Detail::PlaceDistrict(layout, 0, std::span(&file, 1), settings, nullptr);
    ASSERT_TRUE(placed.has_value()) << placed.error().mMessage;
}

} // namespace

TEST(PlainRows, ChangesNoStreetWhenDepthOrWidthOfTheLotsChanges) {
    const CityGrammar::BuiltInRuleFile* builtIn =
        RuleFileChecks::BuiltInOfEra(StreetPieces::kContemporary);
    ASSERT_NE(builtIn, nullptr);
    std::string text(builtIn->mText);
    RuleFileChecks::ReplaceOnce(text, "width = 18   # a single house", "width = 22");
    RuleFileChecks::ReplaceOnce(text, "depth = 28\n", "depth = 36\n");
    const CityGrammar::Result<RuleFile> changed = CityGrammar::Detail::ReadRuleFile(text);
    ASSERT_TRUE(changed.has_value()) << changed.error().mMessage;
    const RuleFile& shipped = StreetPieces::FileOf(StreetPieces::kContemporary);
    const auto valuesOf = [](const RuleFile& file) {
        return PlainRowsValues{
            .mBlockLengthM = StreetPieces::StreetsNumber(file, kVillageEdge, "block_length"),
            .mStreetM = StreetPieces::StreetsNumber(file, kVillageEdge, "street")};
    };
    const PlainRowsValues before = valuesOf(shipped);
    const PlainRowsValues after = valuesOf(*changed);
    std::size_t otherLots = 0;
    for (std::uint64_t index = 0; index < 20; ++index) {
        SCOPED_TRACE(std::format("piece {}", index));
        const Case& laidOut = RandomCases()[index];
        const PieceStreets streets = RowsOf(laidOut.mPiece, laidOut.mLongSide, index, after);
        EXPECT_EQ(HashOf(streets),
                  HashOf(RowsOf(laidOut.mPiece, laidOut.mLongSide, index, before)));
        // The Lots do change.
        Layout shippedLayout = laidOut.mLayout;
        ASSERT_NO_FATAL_FAILURE(AddLotsAndBuildings(shippedLayout, shipped, index, false));
        Layout changedLayout = StreetPieces::LayoutOf(kVillageEdge, laidOut.mPiece, streets);
        ASSERT_NO_FATAL_FAILURE(AddLotsAndBuildings(changedLayout, *changed, index, false));
        EXPECT_EQ(shippedLayout.mStreets, changedLayout.mStreets);
        EXPECT_EQ(shippedLayout.mBlocks, changedLayout.mBlocks);
        otherLots += shippedLayout.mLots != changedLayout.mLots ? 1U : 0U;
    }
    EXPECT_GE(otherLots, 15U);
}

// ---- The same on every system

namespace {

// A piece with slanted sides, a field side and two older streets.
StreetPiece SlantedPiece() {
    const std::array<PointM, 5> ring = {{{.mEastM = 0.0, .mNorthM = 0.0},
                                         {.mEastM = 520.0, .mNorthM = -40.0},
                                         {.mEastM = 560.0, .mNorthM = 200.0},
                                         {.mEastM = 180.0, .mNorthM = 300.0},
                                         {.mEastM = -30.0, .mNorthM = 220.0}}};
    StreetPiece piece = StreetPieces::PieceOf(ring, kHalfMainStreetM);
    piece.mHalfWidthGuOfEachEdge[2].reset();
    piece.mOlderStreets.push_back({.mPoint = ToGrid({.mEastM = 260.0, .mNorthM = -20.0}),
                                   .mArriving = {.mEast = 0.0, .mNorth = 1.0},
                                   .mWidthM = 8.0});
    piece.mOlderStreets.push_back({.mPoint = ToGrid({.mEastM = -15.0, .mNorthM = 110.0}),
                                   .mArriving = CityGrammar::Detail::Normalised(1.0, 0.1),
                                   .mWidthM = 8.0});
    return piece;
}

} // namespace

TEST(PlainRows, GivesTheSameStreetsOnEverySystem) {
    const StreetPiece piece = SlantedPiece();
    const PieceStreets streets = RowsOf(piece, EdgeDirection(piece, 0), 11);
    const std::uint64_t hash = HashOf(streets);
    std::printf("plain_rows: 0x%016llX\n", static_cast<unsigned long long>(hash));
    EXPECT_GE(streets.mStreets.size(), 8U);
    // Pinned: Debug and Release, on Linux and Windows, give this.
    EXPECT_EQ(hash, 0x012836701DF460FEULL);
}

// ---- Lots and buildings

namespace {

// How many Lots of the Layout have no Main Building, whatever else stands on them.
std::size_t LotsWithoutAHouse(const Layout& layout) {
    std::vector<bool> housed(layout.mLots.size(), false);
    for (const auto& footprint : layout.mFootprints) {
        if (footprint.mPart == BuildingPart::MainBuilding) {
            housed[footprint.mLot] = true;
        }
    }
    return static_cast<std::size_t>(std::ranges::count(housed, false));
}

} // namespace

// On two of these pieces, the garages of two neighbouring Lots stand back to back along the line
// the Lots share, at a slant to the grid, and once overlapped. At most 5.5 % of the Lots stay
// without a house. Before #299, 4,621 of 28,674 did, 16.1 %, at slanted ends of Blocks: Lots too
// shallow for a house, and Lots much wider behind than at the street, whose buildings stood in the
// middle of the whole width. Now 1,253 of 25,389 do, 4.9 %.
TEST(PlainRows, HasNoLayoutMistakeOnRandomPiecesOf2HectaresAndMore) {
    const RuleFile& file = StreetPieces::FileOf(StreetPieces::kContemporary);
    std::size_t pieces = 0;
    std::size_t withMistakes = 0;
    double squareM = 0.0;
    std::size_t mainBuildings = 0;
    std::size_t lots = 0;
    std::size_t lotsWithoutHouse = 0;
    std::size_t smallApartmentBuildings = 0;
    for (std::size_t index = 0; index < kRandomPieces; ++index) {
        const Case& laidOut = RandomCases()[index];
        if (PieceSquareM(laidOut.mPiece) < 20'000.0) {
            continue;
        }
        SCOPED_TRACE(std::format("piece {}", index));
        Layout layout = laidOut.mLayout;
        ASSERT_NO_FATAL_FAILURE(AddLotsAndBuildings(layout, file, index, true));
        const std::vector<LayoutMistake> mistakes = CheckLayout(layout);
        for (const LayoutMistake& mistake : mistakes) {
            ADD_FAILURE() << Describe(mistake);
        }
        withMistakes += mistakes.empty() ? 0U : 1U;
        ++pieces;
        squareM += PieceSquareM(laidOut.mPiece);
        for (const auto& footprint : layout.mFootprints) {
            if (footprint.mPart != BuildingPart::MainBuilding) {
                continue;
            }
            ++mainBuildings;
            // As the tests of the Lots of the village edge count them: a small apartment building
            // is 21 x 13 m, and the largest house 14 x 12 m.
            const bool paired = layout.mLots[footprint.mLot].mPartner.has_value();
            smallApartmentBuildings +=
                !paired && TwiceAreaToSquareMetres(TwiceSignedArea(footprint.mOutline)) > 200.0
                    ? 1U
                    : 0U;
        }
        lots += layout.mLots.size();
        lotsWithoutHouse += LotsWithoutAHouse(layout);
    }
    std::printf("On %zu pieces of %.1f ha: %.1f Main Buildings per hectare; %zu of %zu Lots (%.1f "
                "%%) without a house; %.2f small apartment buildings per piece; CheckLayout finds "
                "mistakes on %zu pieces.\n",
                pieces, squareM / 10'000.0,
                static_cast<double>(mainBuildings) / (squareM / 10'000.0), lotsWithoutHouse, lots,
                static_cast<double>(lotsWithoutHouse) / static_cast<double>(lots) * 100.0,
                static_cast<double>(smallApartmentBuildings) / static_cast<double>(pieces),
                withMistakes);
    EXPECT_GT(pieces, kRandomPieces / 2);
    EXPECT_LE(lotsWithoutHouse * 1'000, lots * 55);
}

// The Blocks of a rectangle with streets all round are rectangles too, so every Lot of a row is
// large enough for its house. Before Lots faced the street they were cut for (#285), the Lot at
// each end of a row took the side street as its front. There it was about 25 m wide and only 9 to
// 19 m deep. The rules then gave every Lot wider than 24 m a small apartment building, which needs
// 20 m of depth, so 802 of these 6,035 Lots stayed without a house.
TEST(PlainRows, LeavesAtMost1In100LotsOfARectangleWithoutAHouse) {
    const RuleFile& file = StreetPieces::FileOf(StreetPieces::kContemporary);
    const StreetPiece piece = Rectangle(420.0, 240.0);
    std::size_t lots = 0;
    std::size_t lotsWithoutHouse = 0;
    for (std::uint64_t seed = 0; seed < 30; ++seed) {
        SCOPED_TRACE(std::format("seed {}", seed));
        Layout layout = StreetPieces::LayoutOf(kVillageEdge, piece,
                                               RowsOf(piece, EdgeDirection(piece, 0), seed));
        ASSERT_NO_FATAL_FAILURE(AddLotsAndBuildings(layout, file, seed, true));
        for (const LayoutMistake& mistake : CheckLayout(layout)) {
            ADD_FAILURE() << Describe(mistake);
        }
        lots += layout.mLots.size();
        lotsWithoutHouse += LotsWithoutAHouse(layout);
    }
    std::printf("On 30 rectangles of 420 x 240 m: %zu of %zu Lots without a house.\n",
                lotsWithoutHouse, lots);
    EXPECT_GT(lots, 5'000U);
    EXPECT_LE(lotsWithoutHouse * 100, lots);
}

// ---- Plans

namespace {

// Writes `layout` as a Plan to `name` in the tests' output folder.
void WritePlan(const Layout& layout, const std::string& name) {
    const CityGrammar::PlanImage image =
        CityGrammar::RasterisePlan(CityGrammar::Detail::DrawLayout(layout), 1400);
    const CityGrammar::Result<std::vector<std::uint8_t>> png = CityGrammar::EncodePng(image);
    ASSERT_TRUE(png.has_value());
    std::ofstream out(std::string(CITY_GRAMMAR_TEST_OUTPUT "/") + name, std::ios::binary);
    out.write(reinterpret_cast<const char*>(png->data()),
              static_cast<std::streamsize>(png->size()));
    EXPECT_TRUE(out.good());
}

} // namespace

TEST(PlainRows, DrawsPlansOfARectangleAPieceWithAFieldSideAWedgeAndOneWithOlderStreets) {
    const std::array<PointM, 4> wedge = {{{.mEastM = 0.0, .mNorthM = 0.0},
                                          {.mEastM = 500.0, .mNorthM = 0.0},
                                          {.mEastM = 500.0, .mNorthM = 300.0},
                                          {.mEastM = 0.0, .mNorthM = 180.0}}};
    const std::array<std::size_t, 1> south = {0};
    StreetPiece older = Rectangle(420.0, 240.0);
    older.mOlderStreets.push_back(
        {.mPoint = ToGrid({.mEastM = 175.0, .mNorthM = 0.0}), .mArriving = kNorth, .mWidthM = 8.0});
    older.mOlderStreets.push_back(
        {.mPoint = ToGrid({.mEastM = 0.0, .mNorthM = 64.0}), .mArriving = kEast, .mWidthM = 8.0});
    const std::array<std::pair<std::string, StreetPiece>, 4> pieces = {
        {{"rectangle", Rectangle(420.0, 240.0)},
         {"field", Rectangle(420.0, 240.0, south)},
         {"wedge", StreetPieces::PieceOf(wedge, kHalfMainStreetM)},
         {"older", older}}};
    const RuleFile& file = StreetPieces::FileOf(StreetPieces::kContemporary);
    for (const auto& [shape, piece] : pieces) {
        SCOPED_TRACE(shape);
        WritePlan(StreetPieces::LayoutOf(kVillageEdge, piece, {}),
                  std::format("plain-rows-{}-before.png", shape));
        Layout layout =
            StreetPieces::LayoutOf(kVillageEdge, piece, RowsOf(piece, EdgeDirection(piece, 0), 5));
        ASSERT_NO_FATAL_FAILURE(AddLotsAndBuildings(layout, file, 5, true));
        for (const LayoutMistake& mistake : CheckLayout(layout)) {
            ADD_FAILURE() << Describe(mistake);
        }
        EXPECT_GT(layout.mFootprints.size(), 0U);
        WritePlan(layout, std::format("plain-rows-{}.png", shape));
    }
}
