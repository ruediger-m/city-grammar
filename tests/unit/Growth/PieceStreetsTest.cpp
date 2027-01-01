#include "Growth/PieceStreets.hpp"

#include "Basics/Hash.hpp"
#include "Geometry/Clipper.hpp"
#include "Geometry/Grid.hpp"
#include "Geometry/Polygon.hpp"
#include "Growth/CutInTwo.hpp"
#include "Growth/Directions.hpp"
#include "Growth/GridStreets.hpp"
#include "Growth/LongSide.hpp"
#include "Layout/Layout.hpp"
#include "Layout/LayoutCheck.hpp"
#include "Layout/StreetLand.hpp"
#include "Lots/Lots.hpp"
#include "Placement/DistrictPlacement.hpp"
#include "Plan/DrawLayout.hpp"
#include "unit/Growth/StreetPieces.hpp"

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
#include <vector>

// The street techniques that fill one convex piece of land: `grids_between_main_streets` for the
// Gründerzeit and `cut_in_two` for `apartments` and `inner_city`, with the values of the shipped
// Rule Files, and BestLongSide, which picks the direction of their long side.

using CityGrammar::Detail::AreaSquareM;
using CityGrammar::Detail::BestLongSide;
using CityGrammar::Detail::Block;
using CityGrammar::Detail::BooleanOperation;
using CityGrammar::Detail::CheckLayout;
using CityGrammar::Detail::Cross;
using CityGrammar::Detail::Describe;
using CityGrammar::Detail::Direction;
using CityGrammar::Detail::DirectionFrom;
using CityGrammar::Detail::Dot;
using CityGrammar::Detail::EdgeDirection;
using CityGrammar::Detail::Extent;
using CityGrammar::Detail::ExtentAlong;
using CityGrammar::Detail::GridPoint;
using CityGrammar::Detail::GridRow;
using CityGrammar::Detail::GuToMetres;
using CityGrammar::Detail::IsBlockTooLarge;
using CityGrammar::Detail::kLeastBlockDepthM;
using CityGrammar::Detail::kLeastBlockMeanDepthM;
using CityGrammar::Detail::kLeastBlockSquareM;
using CityGrammar::Detail::Layout;
using CityGrammar::Detail::LayoutMistake;
using CityGrammar::Detail::LeftOf;
using CityGrammar::Detail::MetresToGu;
using CityGrammar::Detail::OlderStreetEnd;
using CityGrammar::Detail::Path;
using CityGrammar::Detail::PieceStreets;
using CityGrammar::Detail::PointM;
using CityGrammar::Detail::Ring;
using CityGrammar::Detail::Rings;
using CityGrammar::Detail::Street;
using CityGrammar::Detail::StreetPiece;
using CityGrammar::Detail::ToGrid;
using CityGrammar::Detail::ToMetres;
using CityGrammar::Detail::TwiceAreaToSquareMetres;
using CityGrammar::Detail::TwiceSignedArea;
using StreetPieces::Kind;
using StreetPieces::kKinds;
using StreetPieces::LayOut;
using StreetPieces::LayoutOf;
using StreetPieces::Rectangle;

namespace {

constexpr Direction kEast{.mEast = 1.0, .mNorth = 0.0};

// How many random pieces the tests over many pieces lay out for each District Kind.
constexpr std::uint64_t kRandomPieces = 200;

double BlockSquareM(const Block& block) {
    return TwiceAreaToSquareMetres(TwiceSignedArea(std::span<const Ring>(block.mArea)));
}

std::vector<PointM> InMetres(const Ring& ring) {
    std::vector<PointM> points;
    for (const GridPoint& point : ring) {
        points.push_back(ToMetres(point));
    }
    return points;
}

// Whether the Block `area` is large and deep enough along `along` and across it, by the limits
// of the ticket, without the little more that the techniques sketch with.
bool KeepsTheLimits(const Rings& area, const Direction& along) {
    const std::vector<PointM> points = InMetres(area.front());
    const double areaM = TwiceAreaToSquareMetres(TwiceSignedArea(std::span<const Ring>(area)));
    if (areaM < kLeastBlockSquareM) {
        return false;
    }
    for (const Direction& way : {along, LeftOf(along)}) {
        const Extent extent = ExtentAlong(points, way);
        const double lengthM = extent.mLargestM - extent.mLeastM;
        if (lengthM < kLeastBlockDepthM || areaM / lengthM < kLeastBlockMeanDepthM) {
            return false;
        }
    }
    return true;
}

// A random piece laid out, with what was laid out in it and its Layout.
struct Case {
    StreetPiece mPiece = {};
    Direction mLongSide = {};
    PieceStreets mStreets = {};
    Layout mLayout = {};
};

// The random pieces of `kind`, laid out once for all tests along the direction of their longest
// edge.
const std::vector<Case>& RandomCases(std::size_t kind) {
    static std::array<std::vector<Case>, kKinds.size()> sAll;
    std::vector<Case>& cases = sAll[kind];
    if (cases.empty()) {
        for (std::uint64_t index = 0; index < kRandomPieces; ++index) {
            Case laidOut{.mPiece = StreetPieces::RandomPiece(index)};
            laidOut.mLongSide = EdgeDirection(
                laidOut.mPiece, CityGrammar::Detail::LongestEdge(laidOut.mPiece.mRing));
            laidOut.mStreets =
                LayOut(kKinds[kind], laidOut.mPiece, laidOut.mLongSide, index, index % 3 == 0);
            laidOut.mLayout = LayoutOf(kKinds[kind], laidOut.mPiece, laidOut.mStreets);
            cases.push_back(std::move(laidOut));
        }
    }
    return cases;
}

} // namespace

// ---- Rectangles

TEST(PieceStreets, GivesTheRowsAndCrossStreetsOfARectangleForEachDistrictKind) {
    // A rectangle of 600 by 400 m between the centre lines of streets 24 m wide: its land is
    // 576 by 376 m.
    const StreetPiece piece = Rectangle(600.0, 400.0, 12.0);
    struct Expected {
        std::size_t mRows;
        std::size_t mCrossStreets;
        std::size_t mDoubledRows;
        std::size_t mDoubledCrossStreets;
    };
    // tenements: (576 + 15) / (140 + 15) = 3.8 Blocks along, (376 + 15) / (84 + 15) = 3.9 across.
    // rows: 591 / 180 = 3.3 and 391 / 95 = 4.1. villas: 589 / 213 = 2.8 and 389 / 103 = 3.8.
    // Doubled: 2.0 and 2.1, 1.7 and 2.2, 1.4 and 2.0.
    const std::array<Expected, 3> grids = {{{4, 3, 2, 1}, {4, 2, 2, 1}, {4, 2, 2, 0}}};
    for (std::size_t kind = 0; kind < 3; ++kind) {
        SCOPED_TRACE(kKinds[kind].mName);
        for (const bool doubled : {false, true}) {
            const PieceStreets streets =
                LayOut(kKinds[kind], piece, kEast, 7, false, doubled ? 2.0 : 1.0);
            const std::size_t rows = doubled ? grids[kind].mDoubledRows : grids[kind].mRows;
            const std::size_t cross =
                doubled ? grids[kind].mDoubledCrossStreets : grids[kind].mCrossStreets;
            ASSERT_EQ(streets.mRows.size(), rows);
            for (const GridRow& row : streets.mRows) {
                EXPECT_EQ(row.mLeftOut.size(), cross);
            }
        }
    }
    // apartments: (576 + 15) / (100 + 15) = 5.1 Blocks along, (376 + 15) / (76 + 15) = 4.3
    // across; inner_city: 591 / 113 = 5.2 and 391 / 81 = 4.8. Doubled: 2.7 and 2.3, 2.8 and 2.7.
    // So 5 by 4 and 3 by 2 Blocks, and 5 by 5 and 3 by 3. Each cut makes one street and one Block
    // more.
    const std::array<std::array<std::size_t, 2>, 2> cuts = {{{20, 6}, {25, 9}}};
    for (std::size_t kind = 3; kind < 5; ++kind) {
        SCOPED_TRACE(kKinds[kind].mName);
        for (const bool doubled : {false, true}) {
            const PieceStreets streets =
                LayOut(kKinds[kind], piece, kEast, 7, false, doubled ? 2.0 : 1.0);
            const std::size_t blocks = cuts[kind - 3][doubled ? 1 : 0];
            EXPECT_EQ(streets.mBlocksM.size(), blocks);
            EXPECT_EQ(streets.mStreets.size(), blocks - 1);
            EXPECT_EQ(LayoutOf(kKinds[kind], piece, streets).mBlocks.size(), blocks);
        }
    }
}

// ---- Random pieces

TEST(PieceStreets, LaysOutRandomPiecesWhoseStreetsMeetOnlyAtSharedPoints) {
    for (std::size_t kind = 0; kind < kKinds.size(); ++kind) {
        SCOPED_TRACE(kKinds[kind].mName);
        std::size_t withStreets = 0;
        for (std::size_t index = 0; index < kRandomPieces; ++index) {
            const Case& laidOut = RandomCases(kind)[index];
            SCOPED_TRACE(std::format("piece {}", index));
            EXPECT_TRUE(StreetPieces::MeetOnlyAtSharedPoints(laidOut.mPiece, laidOut.mStreets));
            for (const Street& street : laidOut.mStreets.mStreets) {
                EXPECT_FALSE(street.mIsMainStreet);
            }
            withStreets += laidOut.mStreets.mStreets.empty() ? 0U : 1U;
        }
        // Pieces of about a hectare are too small for the larger Blocks.
        EXPECT_GT(withStreets, kRandomPieces * 4 / 5);
    }
}

TEST(PieceStreets, LaysOutRandomPiecesWhoseBlocksCoverTheLandWithoutAMistake) {
    for (std::size_t kind = 0; kind < kKinds.size(); ++kind) {
        SCOPED_TRACE(kKinds[kind].mName);
        double worstShare = 0.0;
        for (std::size_t index = 0; index < kRandomPieces; ++index) {
            const Case& laidOut = RandomCases(kind)[index];
            SCOPED_TRACE(std::format("piece {}", index));
            for (const LayoutMistake& mistake : CheckLayout(laidOut.mLayout)) {
                ADD_FAILURE() << Describe(mistake);
            }
            // The land beside the streets: the piece without the land of the streets.
            const std::optional<Rings> streetLand =
                CityGrammar::Detail::StreetLand(laidOut.mLayout.mStreets);
            ASSERT_TRUE(streetLand.has_value());
            const std::optional<Rings> land = CityGrammar::Detail::Boolean(
                BooleanOperation::Difference, laidOut.mLayout.mDistricts[0].mOutline, *streetLand);
            ASSERT_TRUE(land.has_value());
            const double landSquareM =
                TwiceAreaToSquareMetres(TwiceSignedArea(std::span<const Ring>(*land)));
            double blocksSquareM = 0.0;
            for (const Block& block : laidOut.mLayout.mBlocks) {
                blocksSquareM += BlockSquareM(block);
            }
            const double share = std::abs(landSquareM - blocksSquareM) / landSquareM;
            EXPECT_LT(share, 0.002) << landSquareM << " " << blocksSquareM;
            worstShare = std::max(worstShare, share);
            EXPECT_EQ(laidOut.mLayout.mBlocks.size(), laidOut.mStreets.mBlocksM.size());
        }
        std::printf("%s: the Blocks cover the land beside the streets up to %.4f %%.\n",
                    std::string(kKinds[kind].mName).c_str(), worstShare * 100.0);
    }
}

TEST(PieceStreets, KeepsTheBlocksOfAGridAboveTheirLimitsUnlessTheWholePieceIsBelow) {
    for (std::size_t kind = 0; kind < 3; ++kind) {
        SCOPED_TRACE(kKinds[kind].mName);
        std::size_t checked = 0;
        for (std::size_t index = 0; index < kRandomPieces; ++index) {
            const Case& laidOut = RandomCases(kind)[index];
            SCOPED_TRACE(std::format("piece {}", index));
            if (laidOut.mStreets.mStreets.empty()) {
                continue;
            }
            for (const Block& block : laidOut.mLayout.mBlocks) {
                EXPECT_TRUE(KeepsTheLimits(block.mArea, laidOut.mLongSide))
                    << BlockSquareM(block) << " square metres";
                ++checked;
            }
        }
        EXPECT_GT(checked, kRandomPieces * 4);
    }
}

TEST(PieceStreets, KeepsEveryBlockAtMost5Hectares) {
    for (std::size_t kind = 0; kind < kKinds.size(); ++kind) {
        SCOPED_TRACE(kKinds[kind].mName);
        for (std::size_t index = 0; index < kRandomPieces; ++index) {
            const Case& laidOut = RandomCases(kind)[index];
            for (const Block& block : laidOut.mLayout.mBlocks) {
                EXPECT_FALSE(IsBlockTooLarge(block.mArea))
                    << "piece " << index << ": " << BlockSquareM(block) << " square metres";
            }
        }
    }
}

TEST(PieceStreets, MakesTheMiddleBlockOfEachDistrictKindAboutBlockLengthTimesBlockDepth) {
    for (std::size_t kind = 0; kind < kKinds.size(); ++kind) {
        const Kind& of = kKinds[kind];
        SCOPED_TRACE(of.mName);
        std::vector<double> areasM;
        for (const Case& laidOut : RandomCases(kind)) {
            for (const Block& block : laidOut.mLayout.mBlocks) {
                areasM.push_back(BlockSquareM(block));
            }
        }
        ASSERT_GT(areasM.size(), kRandomPieces * 3);
        std::ranges::sort(areasM);
        const double middleM = areasM[areasM.size() / 2];
        const double expectedM = StreetPieces::StreetsNumber(of, "block_length") *
                                 StreetPieces::StreetsNumber(of, "block_depth");
        std::printf("%s: the middle Block has %.0f square metres, %.1f %% of %.0f.\n",
                    std::string(of.mName).c_str(), middleM, middleM / expectedM * 100.0, expectedM);
        EXPECT_NEAR(middleM, expectedM, 0.25 * expectedM);
    }
}

// ---- Shares of a grid

TEST(GridStreets, MakesOneStreetInFourWideAndLeavesOutAndShiftsTheirShares) {
    // tenements in a rectangle of 1,200 by 800 m: 8 rows of 7 cross streets.
    const Kind& tenements = kKinds[0];
    const StreetPiece piece = Rectangle(1200.0, 800.0, 12.0);
    const std::int64_t wideGu =
        MetresToGu(StreetPieces::GridValuesOf(tenements).mWideStreetM / 2.0);
    std::size_t streets = 0;
    std::size_t wide = 0;
    std::size_t crossStreets = 0;
    std::size_t leftOut = 0;
    std::size_t rows = 0;
    std::size_t shifted = 0;
    constexpr std::uint64_t kSeeds = 400;
    for (std::uint64_t seed = 0; seed < kSeeds; ++seed) {
        const PieceStreets laidOut = LayOut(tenements, piece, kEast, seed);
        for (const Street& street : laidOut.mStreets) {
            ++streets;
            wide += street.mHalfWidthGu == wideGu ? 1U : 0U;
        }
        for (const GridRow& row : laidOut.mRows) {
            ASSERT_EQ(row.mLeftOut.size(), 7U);
            ++rows;
            shifted += row.mShifted ? 1U : 0U;
            for (std::size_t k = 0; k < row.mLeftOut.size(); ++k) {
                ++crossStreets;
                leftOut += row.mLeftOut[k] ? 1U : 0U;
                EXPECT_FALSE(k > 0 && row.mLeftOut[k] && row.mLeftOut[k - 1])
                    << "seed " << seed << ": two cross streets next to each other left out";
            }
        }
    }
    ASSERT_EQ(rows, kSeeds * 8);
    const auto share = [](std::size_t part, std::size_t whole) {
        return static_cast<double>(part) / static_cast<double>(whole);
    };
    std::printf("Of %zu streets %.1f %% are wide; of %zu cross streets %.1f %% are left out; of "
                "%zu rows %.1f %% are shifted.\n",
                streets, share(wide, streets) * 100.0, crossStreets,
                share(leftOut, crossStreets) * 100.0, rows, share(shifted, rows) * 100.0);
    EXPECT_NEAR(share(wide, streets), 0.25, 0.03);
    EXPECT_NEAR(share(leftOut, crossStreets), 0.13, 0.03);
    EXPECT_NEAR(share(shifted, rows), 0.25, 0.03);
}

TEST(GridStreets, LeavesOutNoCrossStreetWhereThePieceHasFewerThanThree) {
    // villas in a rectangle of 600 by 400 m: 2 cross streets in each row.
    for (std::uint64_t seed = 0; seed < 50; ++seed) {
        const PieceStreets laidOut = LayOut(kKinds[2], Rectangle(600.0, 400.0, 12.0), kEast, seed);
        ASSERT_FALSE(laidOut.mRows.empty());
        for (const GridRow& row : laidOut.mRows) {
            ASSERT_EQ(row.mLeftOut.size(), 2U);
            EXPECT_EQ(std::ranges::count(row.mLeftOut, true), 0);
        }
    }
}

TEST(GridStreets, KeepsTheRollsOfTheLaterRowsWhenARowStreetIsLeftOut) {
    // tenements with Blocks 0.7 times as large, in a rectangle of 1,200 by 700 m, and in the same
    // piece with a point at the bottom: there the first row street would leave a Block that is too
    // small, and is left out, but every row above it is the same.
    const Kind& tenements = kKinds[0];
    constexpr double kScale = 0.7;
    const StreetPiece rectangle = Rectangle(1200.0, 700.0, 12.0);
    const std::array<PointM, 5> pointed = {{{.mEastM = 600.0, .mNorthM = 0.0},
                                            {.mEastM = 1200.0, .mNorthM = 400.0},
                                            {.mEastM = 1200.0, .mNorthM = 700.0},
                                            {.mEastM = 0.0, .mNorthM = 700.0},
                                            {.mEastM = 0.0, .mNorthM = 400.0}}};
    const StreetPiece piece = StreetPieces::PieceOf(pointed, 12.0);
    std::size_t seedsCompared = 0;
    std::size_t rowsCompared = 0;
    for (std::uint64_t seed = 0; seed < 20; ++seed) {
        const PieceStreets whole = LayOut(tenements, rectangle, kEast, seed, false, kScale);
        const PieceStreets cut = LayOut(tenements, piece, kEast, seed, false, kScale);
        ASSERT_GE(whole.mRows.size(), 3U);
        if (cut.mRows.size() + 1 != whole.mRows.size()) {
            // Here the pointed piece keeps as many row streets as the rectangle.
            continue;
        }
        ++seedsCompared;
        for (std::size_t row = 1; row < cut.mRows.size(); ++row) {
            EXPECT_EQ(cut.mRows[row].mShifted, whole.mRows[row + 1].mShifted)
                << "seed " << seed << ", row " << row;
            EXPECT_EQ(cut.mRows[row].mLeftOut, whole.mRows[row + 1].mLeftOut)
                << "seed " << seed << ", row " << row;
            ++rowsCompared;
        }
    }
    EXPECT_GE(seedsCompared, 10U);
    EXPECT_GE(rowsCompared, 50U);
}

// ---- Cuts in two

namespace {

// The ends of the streets of `streets` that lie inside the centre line of street `on`, each with
// the side its street comes from: 1 on the left of the centre line, -1 on the right.
struct EndOn {
    PointM mPoint = {};
    int mSide = 0;
};

std::vector<EndOn> EndsOn(const std::vector<Street>& streets, std::size_t on) {
    const Path& line = streets[on].mCentreLine;
    std::vector<EndOn> ends;
    for (std::size_t other = 0; other < streets.size(); ++other) {
        const Path& centre = streets[other].mCentreLine;
        if (other == on) {
            continue;
        }
        for (const bool atStart : {true, false}) {
            const GridPoint& end = atStart ? centre.front() : centre.back();
            const GridPoint& next = atStart ? centre[1] : centre[centre.size() - 2];
            const auto found = std::ranges::find(line.begin() + 1, line.end() - 1, end);
            if (found == line.end() - 1) {
                continue;
            }
            const int side = CityGrammar::Detail::Orientation(line.front(), line.back(), next);
            ends.push_back({.mPoint = ToMetres(end), .mSide = side});
        }
    }
    return ends;
}

} // namespace

TEST(CutInTwo, CutsNeighbouringPartsOfTwoBlocksSoThatTheirStreetsDontMeetAcrossAStreet) {
    // apartments in land of 4 by 2 Blocks: 445 by 167 m. The first cut makes two parts of 2 by 2,
    // the second cuts each across the long side, and the third cuts each of the four parts of two
    // Blocks, whose streets end on those of the second from both sides.
    const Kind& apartments = kKinds[3];
    const StreetPiece piece = Rectangle(469.0, 191.0, 12.0);
    std::size_t pairs = 0;
    double nearestM = 1000.0;
    for (std::uint64_t seed = 0; seed < 100; ++seed) {
        const PieceStreets laidOut = LayOut(apartments, piece, kEast, seed);
        ASSERT_EQ(laidOut.mBlocksM.size(), 8U) << "seed " << seed;
        for (std::size_t on = 0; on < laidOut.mStreets.size(); ++on) {
            const Path& line = laidOut.mStreets[on].mCentreLine;
            const bool alongLongSide = std::abs(line.back().mEast - line.front().mEast) >
                                       std::abs(line.back().mNorth - line.front().mNorth);
            if (!alongLongSide) {
                continue;
            }
            const std::vector<EndOn> ends = EndsOn(laidOut.mStreets, on);
            for (const EndOn& a : ends) {
                for (const EndOn& b : ends) {
                    if (a.mSide > 0 && b.mSide < 0) {
                        ++pairs;
                        nearestM = std::min(nearestM, std::abs(a.mPoint.mEastM - b.mPoint.mEastM));
                    }
                }
            }
        }
    }
    std::printf("Of %zu streets that end on a street from both sides, the nearest two lie %.1f m "
                "apart.\n",
                pairs, nearestM);
    // Each lies 16 to 28 % of a Block of about 106 m off the middle of its part, to its own side,
    // so the two are at least 34 m apart, less the few metres by which the middles of the two
    // parts differ, because the street between them leans.
    EXPECT_GE(pairs, 100U);
    EXPECT_GT(nearestM, 25.0);
}

TEST(CutInTwo, MakesTheGreenAxisAsWideAsGreenAxisAndLeansItByAxisLean) {
    const StreetPiece piece = Rectangle(600.0, 400.0, 12.0);
    for (const std::size_t kind : {3U, 4U}) {
        const Kind& of = kKinds[kind];
        SCOPED_TRACE(of.mName);
        const double leanPercent = StreetPieces::StreetsNumber(of, "axis_lean");
        const double widthM = StreetPieces::StreetsNumber(of, "green_axis");
        double least = 1.0;
        double most = -1.0;
        for (std::uint64_t seed = 0; seed < 100; ++seed) {
            const PieceStreets laidOut = LayOut(of, piece, kEast, seed, true);
            ASSERT_TRUE(laidOut.mGreenAxis.has_value());
            const Street& axis = laidOut.mStreets[*laidOut.mGreenAxis];
            EXPECT_EQ(axis.mHalfWidthGu, MetresToGu(widthM / 2.0));
            // The axis runs across the long side, from south to north: its lean is how far east
            // it goes for each metre north.
            const PointM from = ToMetres(axis.mCentreLine.front());
            const PointM to = ToMetres(axis.mCentreLine.back());
            const double lean = (from.mEastM - to.mEastM) / (to.mNorthM - from.mNorthM);
            least = std::min(least, lean);
            most = std::max(most, lean);
        }
        std::printf("%s: the green axis leans by %.3f to %.3f.\n", std::string(of.mName).c_str(),
                    least, most);
        if (leanPercent == 0.0) {
            EXPECT_NEAR(least, 0.0, 1e-4);
            EXPECT_NEAR(most, 0.0, 1e-4);
            continue;
        }
        // To both sides, a fifth more or less than axis_lean, up to the rounding to the grid.
        const double lean = leanPercent / 100.0;
        EXPECT_NEAR(most, 1.2 * lean, 0.02 * lean);
        EXPECT_NEAR(least, -1.2 * lean, 0.02 * lean);
        for (std::uint64_t seed = 0; seed < 100; ++seed) {
            const PieceStreets laidOut = LayOut(of, piece, kEast, seed, true);
            const Street& axis = laidOut.mStreets[*laidOut.mGreenAxis];
            const PointM from = ToMetres(axis.mCentreLine.front());
            const PointM to = ToMetres(axis.mCentreLine.back());
            const double leaning =
                std::abs((from.mEastM - to.mEastM) / (to.mNorthM - from.mNorthM));
            EXPECT_GT(leaning, 0.8 * lean - 1e-3);
            EXPECT_LT(leaning, 1.2 * lean + 1e-3);
        }
    }
}

TEST(CutInTwo, LetsChanceDecideWhichSideOfTheGreenAxisGetsOneBlockMore) {
    // A rectangle of 600 by 400 m is 5 Blocks long for both District Kinds: the axis lies about
    // two Blocks from one end and three from the other.
    const StreetPiece piece = Rectangle(600.0, 400.0, 12.0);
    for (const std::size_t kind : {3U, 4U}) {
        const Kind& of = kKinds[kind];
        SCOPED_TRACE(of.mName);
        std::size_t west = 0;
        std::size_t east = 0;
        for (std::uint64_t seed = 0; seed < 100; ++seed) {
            const PieceStreets laidOut = LayOut(of, piece, kEast, seed, true);
            ASSERT_TRUE(laidOut.mGreenAxis.has_value());
            const Street& axis = laidOut.mStreets[*laidOut.mGreenAxis];
            const double middleM = (ToMetres(axis.mCentreLine.front()).mEastM +
                                    ToMetres(axis.mCentreLine.back()).mEastM) /
                                   2.0;
            (middleM < 300.0 ? west : east) += 1;
        }
        EXPECT_GE(west, 30U);
        EXPECT_GE(east, 30U);
    }
}

// ---- Older streets

namespace {

// `piece` with an older street that arrives at `at`, `widthM` wide, `tangent` metres east for
// each metre north.
StreetPiece WithOlder(StreetPiece piece, const PointM& at, double tangent, double widthM) {
    piece.mOlderStreets.push_back(
        {.mPoint = ToGrid(at),
         .mArriving = CityGrammar::Detail::Turn({.mEast = 0.0, .mNorth = 1.0}, -tangent),
         .mWidthM = widthM});
    return piece;
}

// The street of `streets` that ends at `point`, if there is one.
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

} // namespace

TEST(GridStreets, LetsACrossStreetGoOnFromAnOlderStreetButNotFromOneAtTooFlatAnAngle) {
    // tenements in a rectangle of 600 by 400 m: cross streets about 144 m apart, from 12 m on.
    const Kind& tenements = kKinds[0];
    const StreetPiece rectangle = Rectangle(600.0, 400.0, 12.0);
    const PointM at{.mEastM = 330.0, .mNorthM = 0.0};
    for (std::uint64_t seed = 0; seed < 20; ++seed) {
        SCOPED_TRACE(std::format("seed {}", seed));
        const StreetPiece goesOn = WithOlder(rectangle, at, kTan23, 30.0);
        const PieceStreets laidOut = LayOut(tenements, goesOn, kEast, seed);
        const Street* onOlder = EndingAt(laidOut, ToGrid(at));
        ASSERT_NE(onOlder, nullptr);
        // As wide as the wider of the two, up to wide_street.
        EXPECT_EQ(onOlder->mHalfWidthGu, MetresToGu(10.0));
        EXPECT_TRUE(
            std::ranges::find(laidOut.mEdgePoints,
                              CityGrammar::Detail::EdgePoint{.mEdge = 0, .mPoint = ToGrid(at)}) !=
            laidOut.mEdgePoints.end());
        // The cross streets of every row lie on its line, and none is left out or shifted there.
        std::size_t onLine = 0;
        for (const Street& street : laidOut.mStreets) {
            onLine +=
                std::ranges::all_of(street.mCentreLine,
                                    [](const GridPoint& point) {
                                        return std::abs(GuToMetres(point.mEast) - 330.0) < 0.01;
                                    })
                    ? 1U
                    : 0U;
        }
        EXPECT_EQ(onLine, laidOut.mRows.size());

        const StreetPiece tooFlat = WithOlder(rectangle, at, kTan27, 30.0);
        EXPECT_EQ(EndingAt(LayOut(tenements, tooFlat, kEast, seed), ToGrid(at)), nullptr);
    }
}

TEST(GridStreets, MovesACrossStreetOntoTheNearestOlderStreetWithinReachInAnyOrder) {
    // tenements in a rectangle of 600 by 400 m: the second cross street is planned at 300 m, up to
    // 16 m off, and reaches 50.4 m. The older street at 334 m is always within its reach, the one
    // at 367 m never is, but lies nearer to 334 m than 334 m does to many of the planned places.
    const Kind& tenements = kKinds[0];
    const StreetPiece rectangle = Rectangle(600.0, 400.0, 12.0);
    const auto withBoth = [&rectangle](double firstM, double secondM) {
        return WithOlder(WithOlder(rectangle, {.mEastM = firstM, .mNorthM = 0.0}, 0.0, 12.0),
                         {.mEastM = secondM, .mNorthM = 0.0}, 0.0, 12.0);
    };
    for (std::uint64_t seed = 0; seed < 20; ++seed) {
        SCOPED_TRACE(std::format("seed {}", seed));
        const PieceStreets laidOut = LayOut(tenements, withBoth(334.0, 367.0), kEast, seed);
        EXPECT_NE(EndingAt(laidOut, ToGrid({.mEastM = 334.0, .mNorthM = 0.0})), nullptr);
        EXPECT_EQ(EndingAt(laidOut, ToGrid({.mEastM = 367.0, .mNorthM = 0.0})), nullptr);
        EXPECT_EQ(laidOut.mEdgePoints,
                  LayOut(tenements, withBoth(367.0, 334.0), kEast, seed).mEdgePoints);
        // Both within reach, one on each side: the nearer one counts.
        EXPECT_EQ(LayOut(tenements, withBoth(285.0, 330.0), kEast, seed).mEdgePoints,
                  LayOut(tenements, withBoth(330.0, 285.0), kEast, seed).mEdgePoints);
    }
}

TEST(CutInTwo, LetsACutGoOnFromAnOlderStreetButNotFromOneAtTooFlatAnAngle) {
    // apartments in land of 4 by 2 Blocks: the first cut lies about 234.5 m east.
    const Kind& apartments = kKinds[3];
    const StreetPiece rectangle = Rectangle(469.0, 191.0, 12.0);
    const PointM at{.mEastM = 250.0, .mNorthM = 0.0};
    for (std::uint64_t seed = 0; seed < 20; ++seed) {
        SCOPED_TRACE(std::format("seed {}", seed));
        const PieceStreets goesOn =
            LayOut(apartments, WithOlder(rectangle, at, -kTan23, 12.0), kEast, seed);
        const Street* onOlder = EndingAt(goesOn, ToGrid(at));
        ASSERT_NE(onOlder, nullptr);
        EXPECT_EQ(onOlder->mHalfWidthGu, MetresToGu(21.0 / 2.0));
        const PieceStreets tooFlat =
            LayOut(apartments, WithOlder(rectangle, at, -kTan27, 12.0), kEast, seed);
        EXPECT_EQ(EndingAt(tooFlat, ToGrid(at)), nullptr);
    }
}

namespace {

// The streets of `kind` in `piece` along the east, with the green axis ending on edge `axisEdge`.
PieceStreets WithAxisOn(const Kind& kind, const StreetPiece& piece, std::uint64_t seed,
                        std::size_t axisEdge) {
    return CityGrammar::Detail::CutInTwo(piece, kEast, StreetPieces::CutValuesOf(kind), true,
                                         {.mSeed = seed, .mPhase = 1, .mPiece = 0}, axisEdge);
}

// The end of the green axis of `streets` that lies on the line north = 0, if one does.
std::optional<GridPoint> AxisEndOnTheSouth(const PieceStreets& streets) {
    if (!streets.mGreenAxis.has_value()) {
        return std::nullopt;
    }
    const Path& axis = streets.mStreets[*streets.mGreenAxis].mCentreLine;
    for (const GridPoint& end : {axis.front(), axis.back()}) {
        if (end.mNorth == 0) {
            return end;
        }
    }
    return std::nullopt;
}

// A trapezoid 400 m high with streets 12 m wide, whose south edge runs from `westM` to `eastM`
// and whose north edge from 0 to 600 m east.
StreetPiece Trapezoid(double westM, double eastM) {
    const std::array<PointM, 4> ring = {{{.mEastM = westM, .mNorthM = 0.0},
                                         {.mEastM = eastM, .mNorthM = 0.0},
                                         {.mEastM = 600.0, .mNorthM = 400.0},
                                         {.mEastM = 0.0, .mNorthM = 400.0}}};
    return StreetPieces::PieceOf(ring, 6.0);
}

} // namespace

TEST(CutInTwo, EndsTheGreenAxisOnTheEdgeItIsGivenAtAPointThatEdgeHolds) {
    const StreetPiece piece = Rectangle(600.0, 400.0, 12.0);
    for (const std::size_t kind : {3U, 4U}) {
        SCOPED_TRACE(kKinds[kind].mName);
        for (std::uint64_t seed = 0; seed < 50; ++seed) {
            SCOPED_TRACE(std::format("seed {}", seed));
            const PieceStreets laidOut = WithAxisOn(kKinds[kind], piece, seed, 0);
            const std::optional<GridPoint> end = AxisEndOnTheSouth(laidOut);
            ASSERT_TRUE(end.has_value());
            EXPECT_NE(std::ranges::find(laidOut.mEdgePoints,
                                        CityGrammar::Detail::EdgePoint{.mEdge = 0, .mPoint = *end}),
                      laidOut.mEdgePoints.end());
        }
    }
}

TEST(CutInTwo, KeepsWhereTheGreenAxisCrossesItsEdgeAsFarAsItIsWideFromTheEndsOfTheEdge) {
    // The south edge is 200 m long: the axis of apartments, which doesn't lean, ends from 240 to
    // 360 m east, and its place by chance lies beyond that for some seeds. A leaning axis turns
    // square to the edge at its end, as every new street does, so its end moves off that line.
    const StreetPiece piece = Trapezoid(200.0, 400.0);
    std::size_t kept = 0;
    for (std::uint64_t seed = 0; seed < 50; ++seed) {
        SCOPED_TRACE(std::format("seed {}", seed));
        const std::optional<GridPoint> end =
            AxisEndOnTheSouth(WithAxisOn(kKinds[3], piece, seed, 0));
        ASSERT_TRUE(end.has_value());
        EXPECT_GE(end->mEast, MetresToGu(240.0));
        EXPECT_LE(end->mEast, MetresToGu(360.0));
        kept += end->mEast == MetresToGu(240.0) || end->mEast == MetresToGu(360.0) ? 1U : 0U;
    }
    EXPECT_GT(kept, 0U);
}

TEST(CutInTwo, LetsTheGreenAxisCrossTheMiddleOfAnEdgeTooShortToKeepItFromItsEnds) {
    // The south edge is 60 m long, less than twice the width of the axis of apartments.
    const StreetPiece piece = Trapezoid(270.0, 330.0);
    for (std::uint64_t seed = 0; seed < 20; ++seed) {
        SCOPED_TRACE(std::format("seed {}", seed));
        EXPECT_EQ(AxisEndOnTheSouth(WithAxisOn(kKinds[3], piece, seed, 0)),
                  ToGrid({.mEastM = 300.0, .mNorthM = 0.0}));
    }
}

TEST(CutInTwo, LetsTheGreenAxisGoOnFromAnOlderStreetOnlyWhereItStillCrossesItsEdge) {
    // An older street arrives at the north edge 340 m east. apartments' axis doesn't lean: from
    // there it crosses a south edge from 270 to 350 m east, but not one from 270 to 330 m east.
    const auto withOlder = [](double southEastM) {
        StreetPiece piece = Trapezoid(270.0, southEastM);
        piece.mOlderStreets.push_back({.mPoint = ToGrid({.mEastM = 340.0, .mNorthM = 400.0}),
                                       .mArriving = {.mEast = 0.0, .mNorth = -1.0},
                                       .mWidthM = 12.0});
        return piece;
    };
    const auto fromOlder = [](const PieceStreets& laidOut, const StreetPiece& piece) {
        const Path& axis = laidOut.mStreets[*laidOut.mGreenAxis].mCentreLine;
        return axis.front() == piece.mOlderStreets[0].mPoint ||
               axis.back() == piece.mOlderStreets[0].mPoint;
    };
    const StreetPiece crosses = withOlder(350.0);
    const StreetPiece missesIt = withOlder(330.0);
    std::size_t goneOn = 0;
    for (std::uint64_t seed = 0; seed < 20; ++seed) {
        SCOPED_TRACE(std::format("seed {}", seed));
        const PieceStreets wide = WithAxisOn(kKinds[3], crosses, seed, 0);
        const PieceStreets narrow = WithAxisOn(kKinds[3], missesIt, seed, 0);
        ASSERT_TRUE(wide.mGreenAxis.has_value());
        ASSERT_TRUE(narrow.mGreenAxis.has_value());
        goneOn += fromOlder(wide, crosses) ? 1U : 0U;
        EXPECT_FALSE(fromOlder(narrow, missesIt));
        EXPECT_TRUE(AxisEndOnTheSouth(narrow).has_value());
    }
    EXPECT_GT(goneOn, 0U);
}

TEST(CutInTwo, LeadsTheGreenAxisThroughTheMiddleOfTheLandWhereItsLeanWouldLeaveTooSmallAPart) {
    // Narrow and deep, its west side leaning by 13 %, less than the axis of inner_city: where the
    // axis ends 40 m from the west end of the south edge and leans west, it meets that side and
    // leaves less than kLeastCutPartSquareM beside it.
    const std::array<PointM, 4> ring = {{{.mEastM = 0.0, .mNorthM = 0.0},
                                         {.mEastM = 220.0, .mNorthM = 0.0},
                                         {.mEastM = 220.0, .mNorthM = 500.0},
                                         {.mEastM = -65.0, .mNorthM = 500.0}}};
    const StreetPiece piece = StreetPieces::PieceOf(ring, 6.0);
    const PointM middle = CityGrammar::Detail::CentroidOf(
        CityGrammar::Detail::PieceSketch(piece).PieceLand().mPoints);
    std::size_t throughMiddle = 0;
    for (std::uint64_t seed = 0; seed < 50; ++seed) {
        SCOPED_TRACE(std::format("seed {}", seed));
        const PieceStreets laidOut = WithAxisOn(kKinds[4], piece, seed, 0);
        ASSERT_TRUE(AxisEndOnTheSouth(laidOut).has_value());
        const Path& axis = laidOut.mStreets[*laidOut.mGreenAxis].mCentreLine;
        // How far the axis, a street of several points, passes the middle of the land.
        double offM = 1e12;
        for (std::size_t i = 0; i + 1 < axis.size(); ++i) {
            offM =
                std::min(offM, CityGrammar::Detail::DistanceBetweenM(
                                   middle, CityGrammar::Detail::NearestOnSegment(
                                               middle, ToMetres(axis[i]), ToMetres(axis[i + 1]))));
        }
        throughMiddle += offM < 0.01 ? 1U : 0U;
    }
    // Most axes keep their lean, and some can't.
    EXPECT_GT(throughMiddle, 0U);
    EXPECT_LT(throughMiddle, 25U);
}

TEST(PieceStreets, EndsAStreetOnTheOlderStreetItGoesOnFromAtAnEdgeWithoutAStreet) {
    // The south edge has no street, and an older one arrives at it, square to it or leaning, much
    // narrower than the new street or about as wide. The new street must not run on over it.
    const std::array<PointM, 4> slantedRing = {{{.mEastM = 0.0, .mNorthM = 0.0},
                                                {.mEastM = 600.0, .mNorthM = 120.0},
                                                {.mEastM = 600.0, .mNorthM = 480.0},
                                                {.mEastM = 0.0, .mNorthM = 480.0}}};
    const std::array<StreetPiece, 2> pieces = {Rectangle(600.0, 400.0, 12.0),
                                               StreetPieces::PieceOf(slantedRing, 12.0)};
    const std::array<PointM, 2> places = {
        {{.mEastM = 400.0, .mNorthM = 0.0}, {.mEastM = 400.0, .mNorthM = 80.0}}};
    for (const Kind& kind : kKinds) {
        SCOPED_TRACE(kind.mName);
        std::size_t goOn = 0;
        for (std::size_t shape = 0; shape < pieces.size(); ++shape) {
            const GridPoint at = ToGrid(places[shape]);
            for (const double widthM : {8.0, 15.0}) {
                for (const double tangent : {-0.3, 0.0, 0.3}) {
                    StreetPiece piece = WithOlder(pieces[shape], places[shape], tangent, widthM);
                    piece.mHalfWidthGuOfEachEdge[0].reset();
                    for (std::uint64_t seed = 0; seed < 10; ++seed) {
                        const PieceStreets laidOut = LayOut(kind, piece, kEast, seed, true);
                        if (std::ranges::find(laidOut.mEdgePoints, at,
                                              &CityGrammar::Detail::EdgePoint::mPoint) ==
                            laidOut.mEdgePoints.end()) {
                            continue;
                        }
                        ++goOn;
                        SCOPED_TRACE(std::format("shape {}, {} m wide, leaning {}, seed {}", shape,
                                                 widthM, tangent, seed));
                        EXPECT_NE(EndingAt(laidOut, at), nullptr);
                        const Layout layout = LayoutOf(kind, piece, laidOut);
                        for (const LayoutMistake& mistake : CheckLayout(layout)) {
                            ADD_FAILURE() << Describe(mistake);
                        }
                        EXPECT_EQ(layout.mBlocks.size(), laidOut.mBlocksM.size());
                    }
                }
            }
        }
        std::printf("%s: %zu of 120 go on.\n", std::string(kind.mName).c_str(), goOn);
        EXPECT_GE(goOn, 30U);
    }
}

TEST(PieceSketch, EndsAStreetAtAnOlderStreetWithin1MetreOfItButNotFurther) {
    // A street from south to north across a square, 0.9 m and 1.1 m east of where an older street
    // arrives at the south edge.
    const StreetPiece square =
        WithOlder(Rectangle(200.0, 200.0, 12.0), {.mEastM = 100.0, .mNorthM = 0.0}, 0.0, 15.0);
    const GridPoint older = square.mOlderStreets.front().mPoint;
    for (const double offM : {0.9, 1.1}) {
        SCOPED_TRACE(offM);
        CityGrammar::Detail::PieceSketch sketch(square);
        const CityGrammar::Detail::SketchLine line{
            .mThrough = {.mEastM = 100.0 + offM, .mNorthM = 100.0},
            .mAlong = {.mEast = 0.0, .mNorth = 1.0}};
        ASSERT_TRUE(sketch.AddStreet(sketch.PieceRegion(), line, 15.0).has_value());
        const PieceStreets finished = sketch.Finish();
        ASSERT_EQ(finished.mStreets.size(), 1U);
        const GridPoint south = finished.mStreets.front().mCentreLine.front();
        const CityGrammar::Detail::EdgePoint expected{
            .mEdge = 0,
            .mPoint = offM < 1.0 ? older : ToGrid({.mEastM = 100.0 + offM, .mNorthM = 0.0})};
        EXPECT_EQ(south, expected.mPoint);
        EXPECT_NE(std::ranges::find(finished.mEdgePoints, expected), finished.mEdgePoints.end());
    }
}

// ---- The direction

TEST(BestLongSide, PicksADirectionOtherThanThatOfTheLongestEdgeWhereItLeavesFewerPointedBlocks) {
    // A square of 450 m with its north-east corner cut off by an edge of 509 m, the longest. Along
    // it, the Blocks at the south and west edges would get corners of about 45 degrees.
    const std::array<PointM, 5> ring = {{{.mEastM = 0.0, .mNorthM = 0.0},
                                         {.mEastM = 450.0, .mNorthM = 0.0},
                                         {.mEastM = 450.0, .mNorthM = 80.0},
                                         {.mEastM = 100.0, .mNorthM = 450.0},
                                         {.mEastM = 0.0, .mNorthM = 450.0}}};
    const StreetPiece piece = StreetPieces::PieceOf(ring, 12.0);
    ASSERT_EQ(CityGrammar::Detail::LongestEdge(piece.mRing), 2U);
    const std::array<bool, 5> onMainStreet{};
    for (std::size_t kind = 0; kind < kKinds.size(); ++kind) {
        SCOPED_TRACE(kKinds[kind].mName);
        const std::size_t best = BestLongSide(piece, 2, onMainStreet, [&](const Direction& along) {
            return LayOut(kKinds[kind], piece, along, 3);
        });
        // The direction of the south edge.
        EXPECT_EQ(best, 0U);
    }
}

TEST(BestLongSide, TriesTheDirectionOfEveryLongEdgeOnceWithRightAnglesAsDirectionsOfTheirOwn) {
    // A rectangle: its long edges share one direction and its short ones another, at a right angle.
    const StreetPiece piece = Rectangle(600.0, 400.0, 12.0);
    const std::array<bool, 4> onMainStreet{};
    std::vector<Direction> tried;
    const std::size_t best = BestLongSide(piece, 0, onMainStreet, [&tried](const Direction& along) {
        tried.push_back(along);
        // Along the long edges a pointed Block, along the short ones a square one.
        PieceStreets streets;
        streets.mBlocksM.push_back({{.mEastM = 0.0, .mNorthM = 0.0},
                                    {.mEastM = 100.0, .mNorthM = 0.0},
                                    {.mEastM = 100.0, .mNorthM = 100.0}});
        if (std::abs(Dot(along, kEast)) < 0.5) {
            streets.mBlocksM.back().push_back({.mEastM = 0.0, .mNorthM = 100.0});
        }
        return streets;
    });
    ASSERT_EQ(tried.size(), 2U);
    EXPECT_NEAR(std::abs(Dot(tried[0], kEast)), 1.0, 1e-9);
    EXPECT_NEAR(Dot(tried[1], kEast), 0.0, 1e-9);
    EXPECT_EQ(best, 1U);
}

TEST(BestLongSide, KeepsTheEdgeNamedFirstUnlessAnotherIsBetterByItsMargin) {
    // A rectangle: every direction tried leaves the same Blocks, so the edge named first wins.
    const StreetPiece piece = Rectangle(600.0, 400.0, 12.0);
    const std::array<bool, 4> onMainStreet = {true, true, true, true};
    for (const std::size_t first : {0U, 1U}) {
        EXPECT_EQ(BestLongSide(
                      piece, first, onMainStreet,
                      [&](const Direction& along) { return LayOut(kKinds[0], piece, along, 3); }),
                  first);
    }
}

// ---- The same on every system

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

// A piece with slanted sides and two older streets.
StreetPiece SlantedPiece() {
    const std::array<PointM, 5> ring = {{{.mEastM = 0.0, .mNorthM = 0.0},
                                         {.mEastM = 520.0, .mNorthM = -40.0},
                                         {.mEastM = 600.0, .mNorthM = 280.0},
                                         {.mEastM = 180.0, .mNorthM = 420.0},
                                         {.mEastM = -30.0, .mNorthM = 260.0}}};
    StreetPiece piece = StreetPieces::PieceOf(ring, 12.0);
    piece.mOlderStreets.push_back({.mPoint = ToGrid({.mEastM = 260.0, .mNorthM = -20.0}),
                                   .mArriving = {.mEast = 0.0, .mNorth = 1.0},
                                   .mWidthM = 14.0});
    piece.mOlderStreets.push_back({.mPoint = ToGrid({.mEastM = -15.0, .mNorthM = 130.0}),
                                   .mArriving = CityGrammar::Detail::Normalised(1.0, 0.1),
                                   .mWidthM = 10.0});
    return piece;
}

} // namespace

TEST(PieceStreets, GivesTheSameStreetsOnEverySystem) {
    const StreetPiece piece = SlantedPiece();
    const Direction along = EdgeDirection(piece, 0);
    std::array<std::uint64_t, kKinds.size()> hashes{};
    for (std::size_t kind = 0; kind < kKinds.size(); ++kind) {
        hashes[kind] = HashOf(LayOut(kKinds[kind], piece, along, 11, true));
        std::printf("%s: 0x%016llX\n", std::string(kKinds[kind].mName).c_str(),
                    static_cast<unsigned long long>(hashes[kind]));
    }
    // Pinned: Debug and Release, on Linux and Windows, give these.
    const std::array<std::uint64_t, kKinds.size()> pinned = {
        0x3C3E49AB36B484DDULL, 0x7F13C61331BA4460ULL, 0xA04A2FDBD03155A6ULL, 0x1A208386B144FA5AULL,
        0x8F29D3B7E02BB155ULL};
    EXPECT_EQ(hashes, pinned);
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

TEST(PieceStreets, DrawsPlansOfARectangleAndASlantedPieceForEachDistrictKind) {
    const std::array<std::pair<std::string, StreetPiece>, 2> pieces = {
        {{"rectangle", Rectangle(560.0, 380.0, 12.0)}, {"slanted", SlantedPiece()}}};
    for (const auto& [shape, piece] : pieces) {
        WritePlan(LayoutOf(kKinds[0], piece, {}), std::format("piece-{}-before.png", shape));
    }
    for (const Kind& kind : kKinds) {
        SCOPED_TRACE(kind.mName);
        const CityGrammar::Detail::RuleFile& file = StreetPieces::FileOf(kind.mEra);
        for (const auto& [shape, piece] : pieces) {
            SCOPED_TRACE(shape);
            const PieceStreets laidOut = LayOut(kind, piece, EdgeDirection(piece, 0), 5, true);
            Layout layout = LayoutOf(kind, piece, laidOut);
            const CityGrammar::Detail::PhaseFacts facts{.mRank = "big_city",
                                                        .mRegion = "north",
                                                        .mMainBuildings = 2000.0,
                                                        .mSettlementMainBuildings = 2000.0};
            const CityGrammar::Result<void> lots =
                CityGrammar::Detail::AddLots(layout, 0, file, 5, facts, nullptr);
            ASSERT_TRUE(lots.has_value()) << lots.error().mMessage;
            const CityGrammar::Detail::PlacementSettings settings{
                .mSeed = 5, .mPhase = 0, .mPhaseFacts = facts, .mCentre = layout.mCentre};
            const CityGrammar::Result<void> placed = CityGrammar::Detail::PlaceDistrict(
                layout, 0, std::span(&file, 1), settings, nullptr);
            ASSERT_TRUE(placed.has_value()) << placed.error().mMessage;
            for (const LayoutMistake& mistake : CheckLayout(layout)) {
                ADD_FAILURE() << Describe(mistake);
            }
            EXPECT_GT(layout.mFootprints.size(), 0U);
            WritePlan(layout, std::format("piece-{}-{}.png", shape, kind.mName));
        }
    }
}
