#include "Growth/FillLand.hpp"

#include "Basics/Hash.hpp"
#include "Geometry/Clipper.hpp"
#include "Geometry/Grid.hpp"
#include "Geometry/Polygon.hpp"
#include "Geometry/Predicates.hpp"
#include "Geometry/Rings.hpp"
#include "Growth/ConvexPieces.hpp"
#include "Growth/Directions.hpp"
#include "Growth/GridStreets.hpp"
#include "Layout/Layout.hpp"
#include "Layout/LayoutCheck.hpp"
#include "Lots/Lots.hpp"
#include "Placement/DistrictPlacement.hpp"
#include "Plan/DrawLayout.hpp"
#include "unit/Growth/NewLands.hpp"
#include "unit/Growth/StreetPieces.hpp"

#include <CityGrammar/Plan.hpp>
#include <CityGrammar/Result.hpp>

#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <format>
#include <fstream>
#include <map>
#include <optional>
#include <span>
#include <string>
#include <variant>
#include <vector>

// FillLand: one side of new land cut into convex pieces at its inward corners, shared out among
// the District Kinds of a Phase, and each piece filled with the street technique of its kind.

using CityGrammar::Detail::BooleanOperation;
using CityGrammar::Detail::CheckLayout;
using CityGrammar::Detail::Describe;
using CityGrammar::Detail::Direction;
using CityGrammar::Detail::DirectionFrom;
using CityGrammar::Detail::FilledLand;
using CityGrammar::Detail::FilledPiece;
using CityGrammar::Detail::FillLand;
using CityGrammar::Detail::GridPoint;
using CityGrammar::Detail::GuToMetres;
using CityGrammar::Detail::LandEdge;
using CityGrammar::Detail::LandKey;
using CityGrammar::Detail::LandKind;
using CityGrammar::Detail::Layout;
using CityGrammar::Detail::LayoutMistake;
using CityGrammar::Detail::MetresToGu;
using CityGrammar::Detail::NewLand;
using CityGrammar::Detail::Path;
using CityGrammar::Detail::PointM;
using CityGrammar::Detail::Ring;
using CityGrammar::Detail::Rings;
using CityGrammar::Detail::Street;
using CityGrammar::Detail::ToGrid;
using CityGrammar::Detail::ToMetres;
using NewLands::LandKindOf;
using NewLands::LandOf;
using NewLands::SquareMOf;
using StreetPieces::kKinds;

namespace {

// How many random lands the tests over many lands fill for each set of District Kinds.
constexpr std::uint64_t kRandomLands = 200;

constexpr LandKey kKey{.mSeed = 7, .mPhase = 1, .mCentre = {}, .mFirstPiece = 0};

// The District Kinds the tests fill land with, by their indices in kKinds, and their shares.
struct KindSet {
    std::string_view mName;
    std::vector<std::size_t> mKinds;
    std::vector<double> mShares;
};

const std::vector<KindSet>& KindSets() {
    static const std::vector<KindSet> sSets = {{"gruenderzeit", {0, 1, 2}, {0.5, 0.3, 0.2}},
                                               {"contemporary", {3, 4}, {0.6, 0.4}},
                                               {"tenements", {0}, {1.0}},
                                               {"rows", {1}, {1.0}},
                                               {"villas", {2}, {1.0}},
                                               {"apartments", {3}, {1.0}},
                                               {"inner_city", {4}, {1.0}}};
    return sSets;
}

std::vector<LandKind> LandKindsOf(const KindSet& set) {
    std::vector<LandKind> kinds;
    for (std::size_t i = 0; i < set.mKinds.size(); ++i) {
        kinds.push_back(LandKindOf(kKinds[set.mKinds[i]], set.mShares[i]));
    }
    return kinds;
}

// Whether `ring` is convex, counter-clockwise, with no three points on a line, exactly.
bool IsConvex(const Ring& ring) {
    if (ring.size() < 3) {
        return false;
    }
    for (std::size_t i = 0; i < ring.size(); ++i) {
        if (CityGrammar::Detail::Orientation(ring[i], ring[(i + 1) % ring.size()],
                                             ring[(i + 2) % ring.size()]) <= 0) {
            return false;
        }
    }
    return true;
}

// The pieces and the green land of `filled`, as rings.
std::vector<Ring> PiecesAndGreen(const FilledLand& filled) {
    std::vector<Ring> rings;
    for (const FilledPiece& piece : filled.mPieces) {
        rings.push_back(piece.mRing);
    }
    rings.insert(rings.end(), filled.mGreen.begin(), filled.mGreen.end());
    return rings;
}

// How far the pieces and the green land miss covering `land` exactly once, in square metres:
// the land they miss or cover outside it, and the land they cover twice.
struct Coverage {
    double mMissedSquareM = 0.0;
    double mTwiceSquareM = 0.0;
    /// What is left of the land they miss or cover outside it when shrunk by kSlightCornerM:
    /// nothing, when it is all slivers at slight corners.
    double mBeyondSlightSquareM = 0.0;
};

Coverage CoverageOf(const NewLand& land, const FilledLand& filled) {
    const std::vector<Ring> rings = PiecesAndGreen(filled);
    double sumSquareM = 0.0;
    for (const Ring& ring : rings) {
        sumSquareM += SquareMOf(ring);
    }
    const std::optional<Rings> together =
        CityGrammar::Detail::Boolean(BooleanOperation::Union, rings, {});
    const Rings landRings = {land.mRing};
    const std::optional<Rings> missed =
        together.has_value()
            ? CityGrammar::Detail::Boolean(BooleanOperation::Xor, *together, landRings)
            : std::nullopt;
    if (!together.has_value() || !missed.has_value()) {
        ADD_FAILURE() << "Clipper2 failed";
        return {.mMissedSquareM = 1e12, .mTwiceSquareM = 1e12, .mBeyondSlightSquareM = 1e12};
    }
    const std::optional<Rings> shrunk =
        CityGrammar::Detail::OffsetRings(*missed, -MetresToGu(CityGrammar::Detail::kSlightCornerM),
                                         CityGrammar::Detail::OffsetJoin::Mitre);
    if (!shrunk.has_value()) {
        ADD_FAILURE() << "Clipper2 failed";
        return {.mMissedSquareM = 1e12, .mTwiceSquareM = 1e12, .mBeyondSlightSquareM = 1e12};
    }
    return {.mMissedSquareM = SquareMOf(*missed),
            .mTwiceSquareM = sumSquareM - SquareMOf(*together),
            .mBeyondSlightSquareM = SquareMOf(*shrunk)};
}

// A filled random land with its Layout.
struct Case {
    NewLands::RandomLand mLand = {};
    FilledLand mFilled = {};
    Layout mLayout = {};
};

const std::vector<Case>& RandomCases(std::size_t set) {
    static std::vector<std::vector<Case>> sAll(KindSets().size());
    std::vector<Case>& cases = sAll[set];
    if (cases.empty()) {
        const KindSet& kinds = KindSets()[set];
        const std::vector<LandKind> landKinds = LandKindsOf(kinds);
        for (std::uint64_t index = 0; index < kRandomLands; ++index) {
            Case filled{.mLand = NewLands::MakeRandomLand(index)};
            filled.mFilled =
                FillLand(filled.mLand.mLand, landKinds,
                         {.mSeed = index, .mPhase = 1, .mCentre = {}, .mFirstPiece = 0});
            const StreetPieces::Kind& first = kKinds[kinds.mKinds.front()];
            filled.mLayout =
                NewLands::LayoutOf(first.mEra, filled.mLand.mLand, filled.mFilled,
                                   NewLands::WholeLand(filled.mLand.mLand, first.mName));
            cases.push_back(std::move(filled));
        }
    }
    return cases;
}

} // namespace

// ---- Lands made by hand

TEST(FillLand, CutsAnLShapedLandIntoTwoConvexPiecesByOneStreet) {
    const std::array<PointM, 6> ring = {{{.mEastM = 0.0, .mNorthM = 0.0},
                                         {.mEastM = 600.0, .mNorthM = 0.0},
                                         {.mEastM = 600.0, .mNorthM = 250.0},
                                         {.mEastM = 250.0, .mNorthM = 250.0},
                                         {.mEastM = 250.0, .mNorthM = 600.0},
                                         {.mEastM = 0.0, .mNorthM = 600.0}}};
    const NewLand land = LandOf(ring, 7.5);
    const std::array<LandKind, 1> kinds = {LandKindOf(kKinds[0], 1.0)};
    const FilledLand filled = FillLand(land, kinds, kKey);
    ASSERT_EQ(filled.mPieces.size(), 2U);
    EXPECT_EQ(filled.mLandCuts, 1U);
    EXPECT_TRUE(filled.mGreen.empty());
    // It starts at the inward corner, as wide as `side_street` of tenements.
    const Street& cut = filled.mStreets.front();
    EXPECT_TRUE(cut.mCentreLine.front() == land.mRing[3] ||
                cut.mCentreLine.back() == land.mRing[3]);
    EXPECT_EQ(cut.mHalfWidthGu,
              MetresToGu(StreetPieces::StreetsNumber(kKinds[0], "side_street") / 2.0));
    for (const FilledPiece& piece : filled.mPieces) {
        EXPECT_TRUE(IsConvex(piece.mRing));
        EXPECT_GT(piece.mStreetCount, 0U);
    }
    EXPECT_TRUE(NewLands::MeetOnlyAtSharedPoints(land, filled));
    const Coverage coverage = CoverageOf(land, filled);
    EXPECT_LT(coverage.mMissedSquareM, 1.0);
    EXPECT_LT(coverage.mTwiceSquareM, 1.0);
    EXPECT_EQ(coverage.mBeyondSlightSquareM, 0.0);
    // The checks see a mistake: a piece missing, and a point the land's streets don't hold.
    FilledLand withoutPiece = filled;
    withoutPiece.mPieces.pop_back();
    EXPECT_GT(CoverageOf(land, withoutPiece).mBeyondSlightSquareM, 1000.0);
    FilledLand withoutPoint = filled;
    withoutPoint.mEdgePoints.clear();
    EXPECT_FALSE(NewLands::MeetOnlyAtSharedPoints(land, withoutPoint));
}

TEST(FillLand, CutsLandWhoseInwardCornerRoundingFoldedByAGridUnit) {
    // At its one inward corner the ring goes a grid unit back west before it runs on, as rounding
    // leaves the border street of a third Phase. No cut from the corner that is left there runs
    // into the land, and all of it stayed green (#306): 9.4 ha in one Phase, a Block too large.
    NewLand land;
    for (const PointM& point : std::array<PointM, 3>{{{.mEastM = -200.0, .mNorthM = 300.0},
                                                      {.mEastM = -200.0, .mNorthM = 116.0},
                                                      {.mEastM = 0.0, .mNorthM = 0.0}}}) {
        land.mRing.push_back(CityGrammar::Detail::ToGrid(point));
    }
    land.mRing.push_back({-1, 0});
    land.mRing.push_back({2, -1});
    for (const PointM& point : std::array<PointM, 3>{{{.mEastM = 150.0, .mNorthM = -150.0},
                                                      {.mEastM = 300.0, .mNorthM = -150.0},
                                                      {.mEastM = 300.0, .mNorthM = 300.0}}}) {
        land.mRing.push_back(CityGrammar::Detail::ToGrid(point));
    }
    land.mEdges.assign(land.mRing.size(), {.mHalfWidthGu = MetresToGu(7.5)});
    ASSERT_FALSE(CityGrammar::Detail::FindDefect(land.mRing).has_value());
    const std::array<LandKind, 1> kinds = {LandKindOf(kKinds[0], 1.0)};
    const FilledLand filled = FillLand(land, kinds, kKey);
    EXPECT_TRUE(filled.mGreen.empty());
    ASSERT_EQ(filled.mPieces.size(), 2U);
    EXPECT_TRUE(NewLands::MeetOnlyAtSharedPoints(land, filled));
}

TEST(FillLand, LeavesASlightInwardCornerWithoutAStreetButEndsTheStreetsOnTheRealEdge) {
    // A rectangle whose southern edge bends 1.5 m into the land, and one whose bend is 1.7 m.
    for (const double bendM : {1.5, 1.7}) {
        SCOPED_TRACE(bendM);
        const std::array<PointM, 5> ring = {{{.mEastM = 0.0, .mNorthM = 0.0},
                                             {.mEastM = 260.0, .mNorthM = bendM},
                                             {.mEastM = 520.0, .mNorthM = 0.0},
                                             {.mEastM = 520.0, .mNorthM = 320.0},
                                             {.mEastM = 0.0, .mNorthM = 320.0}}};
        const NewLand land = LandOf(ring, 7.5);
        const std::array<LandKind, 1> kinds = {LandKindOf(kKinds[0], 1.0)};
        const FilledLand filled = FillLand(land, kinds, kKey);
        if (bendM < CityGrammar::Detail::kSlightCornerM) {
            ASSERT_EQ(filled.mPieces.size(), 1U);
            EXPECT_EQ(filled.mLandCuts, 0U);
            EXPECT_EQ(filled.mPieces.front().mRing.size(), 4U);
            // A street of the piece ends on the bent edge, at a point it holds.
            const bool onBentEdge = std::ranges::any_of(filled.mEdgePoints, [](const auto& point) {
                return point.mEdge == 0 || point.mEdge == 1;
            });
            EXPECT_TRUE(onBentEdge);
        } else {
            EXPECT_EQ(filled.mPieces.size(), 2U);
            EXPECT_EQ(filled.mLandCuts, 1U);
        }
        EXPECT_TRUE(NewLands::MeetOnlyAtSharedPoints(land, filled));
        const Layout layout = NewLands::LayoutOf(kKinds[0].mEra, land, filled,
                                                 NewLands::WholeLand(land, "tenements"));
        for (const LayoutMistake& mistake : CheckLayout(layout)) {
            ADD_FAILURE() << Describe(mistake);
        }
    }
}

TEST(FillLand, LetsACutGoOnFromAnOlderStreetThatArrivesNearTheInwardCorner) {
    const std::array<PointM, 6> ring = {{{.mEastM = 0.0, .mNorthM = 0.0},
                                         {.mEastM = 600.0, .mNorthM = 0.0},
                                         {.mEastM = 600.0, .mNorthM = 250.0},
                                         {.mEastM = 250.0, .mNorthM = 250.0},
                                         {.mEastM = 250.0, .mNorthM = 600.0},
                                         {.mEastM = 0.0, .mNorthM = 600.0}}};
    const Direction arriving = CityGrammar::Detail::Normalised(-0.3, -1.0);
    for (const double awayM : {20.0, 30.0}) {
        SCOPED_TRACE(awayM);
        NewLand land = LandOf(ring, 7.5);
        land.mOlderStreets.push_back({.mPoint = ToGrid({.mEastM = 250.0 + awayM, .mNorthM = 250.0}),
                                      .mArriving = arriving,
                                      .mWidthM = 12.0});
        const std::array<LandKind, 1> kinds = {LandKindOf(kKinds[0], 1.0)};
        const FilledLand filled = FillLand(land, kinds, kKey);
        ASSERT_EQ(filled.mLandCuts, 1U);
        const Path& line = filled.mStreets.front().mCentreLine;
        const Direction cut = DirectionFrom(ToMetres(line.front()), ToMetres(line.back()));
        const double across = std::abs(CityGrammar::Detail::Cross(cut, arriving));
        if (awayM < CityGrammar::Detail::kOlderNearCornerM) {
            // Within 26 m the cut goes on in the older street's direction, from the corner.
            EXPECT_LT(across, 0.001);
            EXPECT_EQ(filled.mPieces.size(), 2U);
        } else {
            EXPECT_GT(across, 0.1);
        }
        EXPECT_TRUE(NewLands::MeetOnlyAtSharedPoints(land, filled));
    }
}

namespace {

// A land with two inward corners on its south side, at (300, 100) and (500, 150), and an edge
// without a street on its north side, at 400 m north. From near each corner an older street runs
// on towards `endsEastM` metres east on the north edge, so that a cut goes on from it.
NewLand LandWithTwoCutsToTheNorth(const std::array<double, 2>& endsEastM) {
    const std::array<PointM, 8> ring = {{{.mEastM = 0.0, .mNorthM = 0.0},
                                         {.mEastM = 250.0, .mNorthM = 0.0},
                                         {.mEastM = 300.0, .mNorthM = 100.0},
                                         {.mEastM = 400.0, .mNorthM = 90.0},
                                         {.mEastM = 500.0, .mNorthM = 150.0},
                                         {.mEastM = 800.0, .mNorthM = 0.0},
                                         {.mEastM = 800.0, .mNorthM = 400.0},
                                         {.mEastM = 0.0, .mNorthM = 400.0}}};
    NewLand land = LandOf(ring, 8.0);
    land.mEdges[6] = {};
    for (const std::size_t which : {0U, 1U}) {
        const std::size_t corner = which == 0 ? 2 : 4;
        const PointM at = CityGrammar::Detail::Moved(
            ring[corner], DirectionFrom(ring[corner], ring[corner + 1]), 10.0);
        land.mOlderStreets.push_back(
            {.mPoint = ToGrid(at),
             .mArriving =
                 DirectionFrom(ring[corner], {.mEastM = endsEastM[which], .mNorthM = 400.0}),
             .mWidthM = 12.0});
    }
    return land;
}

} // namespace

TEST(FillLand, KeepsCutsApartOrGivesThemOnePointWhereTheyEndOnAnEdgeWithoutAStreet) {
    // Two cuts that end at the same point, the first of them square to the edge, and two that lean
    // towards each other and end 1.5 m apart, so that running straight on they would cross outside.
    for (const std::array<double, 2>& endsEastM :
         {std::array{300.0, 300.0}, std::array{380.0, 381.5}}) {
        SCOPED_TRACE(endsEastM[1]);
        const NewLand land = LandWithTwoCutsToTheNorth(endsEastM);
        const std::array<LandKind, 1> kinds = {LandKindOf(kKinds[0], 1.0)};
        const FilledLand filled = FillLand(land, kinds, kKey);
        ASSERT_EQ(filled.mLandCuts, 2U);
        for (std::size_t cut = 0; cut < 2; ++cut) {
            const GridPoint end = ToGrid({.mEastM = endsEastM[cut], .mNorthM = 400.0});
            EXPECT_TRUE(std::ranges::any_of(
                filled.mStreets[cut].mCentreLine, [&end](const GridPoint& point) {
                    return CityGrammar::Detail::DistanceM(point, end) < 0.01;
                }));
        }
        EXPECT_TRUE(NewLands::MeetOnlyAtSharedPoints(land, filled));
        const Layout layout = NewLands::LayoutOf(kKinds[0].mEra, land, filled,
                                                 NewLands::WholeLand(land, "tenements"));
        for (const LayoutMistake& mistake : CheckLayout(layout)) {
            ADD_FAILURE() << Describe(mistake);
        }
    }
}

TEST(FillLand, CutsAPieceLongerThan900MetresAcrossItsMiddle) {
    const std::array<PointM, 4> ring = {{{.mEastM = 0.0, .mNorthM = 0.0},
                                         {.mEastM = 1500.0, .mNorthM = 0.0},
                                         {.mEastM = 1500.0, .mNorthM = 300.0},
                                         {.mEastM = 0.0, .mNorthM = 300.0}}};
    const NewLand land = LandOf(ring, 7.5);
    const std::array<LandKind, 1> kinds = {LandKindOf(kKinds[3], 1.0)};
    const FilledLand filled = FillLand(land, kinds, kKey);
    ASSERT_EQ(filled.mLandCuts, 1U);
    EXPECT_EQ(filled.mPieces.size(), 2U);
    const Street& cut = filled.mStreets.front();
    EXPECT_EQ(cut.mHalfWidthGu, MetresToGu(CityGrammar::Detail::kLongPieceCutM / 2.0));
    for (const GridPoint& point : cut.mCentreLine) {
        EXPECT_NEAR(ToMetres(point).mEastM, 750.0, 0.01);
    }
    // 900 m and shorter stays whole.
    const std::array<PointM, 4> shorter = {{{.mEastM = 0.0, .mNorthM = 0.0},
                                            {.mEastM = 900.0, .mNorthM = 0.0},
                                            {.mEastM = 900.0, .mNorthM = 300.0},
                                            {.mEastM = 0.0, .mNorthM = 300.0}}};
    EXPECT_EQ(FillLand(LandOf(shorter, 7.5), kinds, kKey).mLandCuts, 0U);
    EXPECT_TRUE(NewLands::MeetOnlyAtSharedPoints(land, filled));
}

TEST(FillLand, LeavesAPieceGreenThatIsTooSmallOrTooShallowForStreets) {
    // A rectangle with a narrow arm 30 m wide: the cut at the inward corner leaves the arm
    // as a piece whose land is 15 m deep on average.
    const std::array<PointM, 6> ring = {{{.mEastM = 0.0, .mNorthM = 0.0},
                                         {.mEastM = 400.0, .mNorthM = 0.0},
                                         {.mEastM = 400.0, .mNorthM = 300.0},
                                         {.mEastM = 30.0, .mNorthM = 300.0},
                                         {.mEastM = 30.0, .mNorthM = 340.0},
                                         {.mEastM = 0.0, .mNorthM = 340.0}}};
    const NewLand land = LandOf(ring, 7.5);
    const std::array<LandKind, 1> kinds = {LandKindOf(kKinds[0], 1.0)};
    const FilledLand filled = FillLand(land, kinds, kKey);
    EXPECT_EQ(filled.mLandCuts, 1U);
    EXPECT_EQ(filled.mPieces.size(), 1U);
    ASSERT_EQ(filled.mGreen.size(), 1U);
    EXPECT_NEAR(SquareMOf(filled.mGreen.front()), 30.0 * 340.0, 1.0);
    EXPECT_TRUE(NewLands::MeetOnlyAtSharedPoints(land, filled));
    // A land of 40 by 30 m between streets 15 m wide has 375 square metres of land: green.
    const std::array<PointM, 4> small = {{{.mEastM = 0.0, .mNorthM = 0.0},
                                          {.mEastM = 40.0, .mNorthM = 0.0},
                                          {.mEastM = 40.0, .mNorthM = 30.0},
                                          {.mEastM = 0.0, .mNorthM = 30.0}}};
    const FilledLand tiny = FillLand(LandOf(small, 7.5), kinds, kKey);
    EXPECT_TRUE(tiny.mPieces.empty());
    EXPECT_TRUE(tiny.mStreets.empty());
    EXPECT_EQ(tiny.mGreen.size(), 1U);
}

// ---- Random lands

TEST(FillLand, CutsRandomLandsIntoConvexPiecesThatCoverItOnce) {
    for (std::size_t set = 0; set < KindSets().size(); ++set) {
        SCOPED_TRACE(KindSets()[set].mName);
        std::size_t pieces = 0;
        std::size_t cuts = 0;
        double worstMissed = 0.0;
        for (std::size_t index = 0; index < kRandomLands; ++index) {
            const Case& filled = RandomCases(set)[index];
            SCOPED_TRACE(std::format("land {}", index));
            for (const FilledPiece& piece : filled.mFilled.mPieces) {
                EXPECT_TRUE(IsConvex(piece.mRing));
            }
            for (const Ring& green : filled.mFilled.mGreen) {
                EXPECT_FALSE(CityGrammar::Detail::FindDefect(green).has_value());
            }
            const Coverage coverage = CoverageOf(filled.mLand.mLand, filled.mFilled);
            EXPECT_LT(coverage.mTwiceSquareM, 1.0);
            // What they miss are slivers at the slight corners.
            EXPECT_EQ(coverage.mBeyondSlightSquareM, 0.0);
            worstMissed = std::max(worstMissed, coverage.mMissedSquareM / filled.mLand.mSquareM);
            pieces += filled.mFilled.mPieces.size();
            cuts += filled.mFilled.mLandCuts;
        }
        std::printf("%s: %zu pieces and %zu cuts in %llu lands, which miss up to %.3f %% at slight "
                    "corners.\n",
                    std::string(KindSets()[set].mName).c_str(), pieces, cuts,
                    static_cast<unsigned long long>(kRandomLands), worstMissed * 100.0);
        EXPECT_GT(cuts, kRandomLands);
    }
}

TEST(FillLand, FillsRandomLandsWithStreetsThatMeetOnlyAtSharedPoints) {
    for (std::size_t set = 0; set < KindSets().size(); ++set) {
        SCOPED_TRACE(KindSets()[set].mName);
        for (std::size_t index = 0; index < kRandomLands; ++index) {
            const Case& filled = RandomCases(set)[index];
            SCOPED_TRACE(std::format("land {}", index));
            EXPECT_TRUE(NewLands::MeetOnlyAtSharedPoints(filled.mLand.mLand, filled.mFilled));
            for (const Street& street : filled.mFilled.mStreets) {
                EXPECT_FALSE(street.mIsMainStreet);
            }
        }
    }
}

TEST(FillLand, FillsRandomLandsWhoseBlocksHaveNoMistakeAndAtMost5Hectares) {
    for (std::size_t set = 0; set < KindSets().size(); ++set) {
        SCOPED_TRACE(KindSets()[set].mName);
        std::size_t blocks = 0;
        for (std::size_t index = 0; index < kRandomLands; ++index) {
            const Case& filled = RandomCases(set)[index];
            SCOPED_TRACE(std::format("land {}", index));
            for (const LayoutMistake& mistake : CheckLayout(filled.mLayout)) {
                ADD_FAILURE() << Describe(mistake);
            }
            for (const CityGrammar::Detail::Block& block : filled.mLayout.mBlocks) {
                EXPECT_FALSE(CityGrammar::Detail::IsBlockTooLarge(block.mArea))
                    << SquareMOf(block.mArea) << " square metres";
            }
            blocks += filled.mLayout.mBlocks.size();
        }
        EXPECT_GT(blocks, kRandomLands * 5);
    }
}

TEST(FillLand, LeavesAtMost5PercentOfRandomLandsAbove5HectaresGreen) {
    for (std::size_t set = 0; set < KindSets().size(); ++set) {
        SCOPED_TRACE(KindSets()[set].mName);
        std::size_t checked = 0;
        double worst = 0.0;
        for (std::size_t index = 0; index < kRandomLands; ++index) {
            const Case& filled = RandomCases(set)[index];
            if (filled.mLand.mSquareM <= 50'000.0) {
                continue;
            }
            double greenSquareM = 0.0;
            for (const Ring& green : filled.mFilled.mGreen) {
                greenSquareM += SquareMOf(green);
            }
            const double share = greenSquareM / filled.mLand.mSquareM;
            EXPECT_LE(share, 0.05) << "land " << index;
            worst = std::max(worst, share);
            ++checked;
        }
        std::printf("%s: at most %.2f %% of a land stays green.\n",
                    std::string(KindSets()[set].mName).c_str(), worst * 100.0);
        EXPECT_GT(checked, kRandomLands * 3 / 4);
    }
}

namespace {

// Whether pieces `a` and `b` share a stretch of edge of at least about 10 m.
bool AreNeighbours(const Ring& a, const Ring& b) {
    const std::vector<Ring> rings = {a};
    const std::optional<Rings> grown = CityGrammar::Detail::OffsetRings(
        rings, MetresToGu(0.5), CityGrammar::Detail::OffsetJoin::Mitre);
    if (!grown.has_value()) {
        return false;
    }
    const std::vector<Ring> other = {b};
    const std::optional<Rings> shared =
        CityGrammar::Detail::Boolean(BooleanOperation::Intersection, *grown, other);
    return shared.has_value() && SquareMOf(*shared) > 5.0;
}

} // namespace

TEST(FillLand, GivesEachDistrictKindItsShareOfRandomLandsAbove20HectaresInOneStretch) {
    for (std::size_t set = 0; set < 2; ++set) {
        const KindSet& kinds = KindSets()[set];
        SCOPED_TRACE(kinds.mName);
        std::size_t checked = 0;
        double worst = 0.0;
        for (std::size_t index = 0; index < kRandomLands; ++index) {
            const Case& filled = RandomCases(set)[index];
            if (filled.mLand.mSquareM <= 200'000.0) {
                continue;
            }
            SCOPED_TRACE(std::format("land {}", index));
            ++checked;
            double totalSquareM = 0.0;
            std::vector<double> squareMOfEachKind(kinds.mKinds.size(), 0.0);
            for (const FilledPiece& piece : filled.mFilled.mPieces) {
                totalSquareM += SquareMOf(piece.mRing);
                squareMOfEachKind[piece.mKind] += SquareMOf(piece.mRing);
            }
            for (std::size_t kind = 0; kind < kinds.mKinds.size(); ++kind) {
                const double off =
                    std::abs((squareMOfEachKind[kind] / totalSquareM) - kinds.mShares[kind]);
                EXPECT_LE(off, 0.05) << "kind " << kind;
                worst = std::max(worst, off);
                // Its pieces hang together: each reaches each over neighbours of its kind.
                std::vector<std::size_t> mine;
                for (std::size_t i = 0; i < filled.mFilled.mPieces.size(); ++i) {
                    if (filled.mFilled.mPieces[i].mKind == kind) {
                        mine.push_back(i);
                    }
                }
                if (mine.empty()) {
                    continue;
                }
                std::vector<std::uint8_t> reached = {1};
                reached.resize(mine.size(), 0);
                for (bool more = true; more;) {
                    more = false;
                    for (std::size_t i = 0; i < mine.size(); ++i) {
                        for (std::size_t j = 0; j < mine.size(); ++j) {
                            if (reached[i] != 0 && reached[j] == 0 &&
                                AreNeighbours(filled.mFilled.mPieces[mine[i]].mRing,
                                              filled.mFilled.mPieces[mine[j]].mRing)) {
                                reached[j] = 1;
                                more = true;
                            }
                        }
                    }
                }
                EXPECT_TRUE(std::ranges::all_of(reached, [](std::uint8_t is) { return is != 0; }))
                    << "kind " << kind << " in " << mine.size() << " pieces";
            }
        }
        std::printf("%s: each District Kind is at most %.1f percentage points off its share.\n",
                    std::string(kinds.mName).c_str(), worst * 100.0);
        EXPECT_GT(checked, kRandomLands / 3);
    }
}

TEST(FillLand, MovesNoStreetInThePiecesOfOneDistrictKindWhenTheValuesOfAnotherChange) {
    std::size_t compared = 0;
    bool otherChanged = false;
    for (std::uint64_t index = 0; index < 12; ++index) {
        SCOPED_TRACE(std::format("land {}", index));
        const NewLands::RandomLand land = NewLands::MakeRandomLand(index);
        std::array<LandKind, 2> kinds = {LandKindOf(kKinds[0], 0.5), LandKindOf(kKinds[1], 0.5)};
        const FilledLand before = FillLand(land.mLand, kinds, kKey);
        auto& rows = std::get<CityGrammar::Detail::GridValues>(kinds[1].mTechnique);
        rows.mBlockLengthM *= 1.3;
        rows.mBlockDepthM *= 0.8;
        const FilledLand after = FillLand(land.mLand, kinds, kKey);
        ASSERT_EQ(before.mPieces.size(), after.mPieces.size());
        for (std::size_t i = 0; i < before.mPieces.size(); ++i) {
            const FilledPiece& was = before.mPieces[i];
            const FilledPiece& is = after.mPieces[i];
            ASSERT_EQ(was.mRing, is.mRing);
            ASSERT_EQ(was.mKind, is.mKind);
            const auto streets = [](const FilledLand& filled, const FilledPiece& piece) {
                return std::vector<Street>(
                    filled.mStreets.begin() + static_cast<std::ptrdiff_t>(piece.mFirstStreet),
                    filled.mStreets.begin() +
                        static_cast<std::ptrdiff_t>(piece.mFirstStreet + piece.mStreetCount));
            };
            if (was.mKind == 0) {
                EXPECT_EQ(streets(before, was), streets(after, is)) << "piece " << i;
                compared += was.mStreetCount;
            } else {
                otherChanged = otherChanged || streets(before, was) != streets(after, is);
            }
        }
    }
    // The change shows in the pieces of rows.
    EXPECT_TRUE(otherChanged);
    EXPECT_GT(compared, 50U);
}

// ---- The same on every system

namespace {

// A land with inward corners, a slight one, an edge without a street and two older streets.
NewLand HandMadeLand() {
    const std::array<PointM, 9> ring = {{{.mEastM = 0.0, .mNorthM = 0.0},
                                         {.mEastM = 700.0, .mNorthM = -30.0},
                                         {.mEastM = 760.0, .mNorthM = 380.0},
                                         {.mEastM = 470.0, .mNorthM = 330.0},
                                         {.mEastM = 420.0, .mNorthM = 640.0},
                                         {.mEastM = 210.0, .mNorthM = 641.0},
                                         {.mEastM = 0.0, .mNorthM = 660.0},
                                         {.mEastM = 120.0, .mNorthM = 330.0},
                                         {.mEastM = -40.0, .mNorthM = 200.0}}};
    NewLand land = LandOf(ring, 10.0);
    land.mEdges[0].mIsMainStreet = true;
    land.mEdges[4] = {};
    land.mEdges[5] = {};
    land.mEdges[7] = {.mHalfWidthGu = MetresToGu(8.0), .mIsBorder = true};
    land.mEdges[8] = {.mHalfWidthGu = MetresToGu(8.0), .mIsBorder = true};
    land.mOlderStreets.push_back({.mPoint = ToGrid({.mEastM = 350.0, .mNorthM = -15.0}),
                                  .mArriving = {.mEast = 0.0, .mNorth = 1.0},
                                  .mWidthM = 14.0});
    land.mOlderStreets.push_back({.mPoint = ToGrid({.mEastM = 40.0, .mNorthM = 265.0}),
                                  .mArriving = CityGrammar::Detail::Normalised(1.0, 0.2),
                                  .mWidthM = 12.0});
    return land;
}

std::uint64_t HashOf(const FilledLand& filled) {
    using CityGrammar::Detail::Hash;
    using CityGrammar::Detail::StreamId;
    std::uint64_t hash = 0;
    for (const Street& street : filled.mStreets) {
        hash = Hash(hash, StreamId::Shares, street.mHalfWidthGu, street.mCentreLine.size());
        for (const GridPoint& point : street.mCentreLine) {
            hash = Hash(hash, StreamId::Shares, point.mEast, point.mNorth);
        }
    }
    for (const auto& point : filled.mEdgePoints) {
        hash = Hash(hash, StreamId::Shares, point.mEdge, point.mPoint.mEast, point.mPoint.mNorth);
    }
    for (const FilledPiece& piece : filled.mPieces) {
        hash = Hash(hash, StreamId::Shares, piece.mKind, piece.mNumber, piece.mRing.size());
        for (const GridPoint& point : piece.mRing) {
            hash = Hash(hash, StreamId::Shares, point.mEast, point.mNorth);
        }
    }
    for (const Ring& green : filled.mGreen) {
        for (const GridPoint& point : green) {
            hash = Hash(hash, StreamId::Shares, point.mEast, point.mNorth);
        }
    }
    return hash;
}

} // namespace

TEST(FillLand, GivesTheSameStreetsOnEverySystem) {
    const NewLand land = HandMadeLand();
    std::array<std::uint64_t, 2> hashes{};
    for (std::size_t set = 0; set < 2; ++set) {
        const FilledLand filled =
            FillLand(land, LandKindsOf(KindSets()[set]),
                     {.mSeed = 11,
                      .mPhase = 2,
                      .mCentre = ToGrid({.mEastM = -300.0, .mNorthM = -200.0}),
                      .mFirstPiece = 4});
        EXPECT_TRUE(NewLands::MeetOnlyAtSharedPoints(land, filled));
        hashes[set] = HashOf(filled);
        std::printf("%s: 0x%016llX\n", std::string(KindSets()[set].mName).c_str(),
                    static_cast<unsigned long long>(hashes[set]));
    }
    // Pinned: Debug and Release, on Linux and Windows, give these.
    const std::array<std::uint64_t, 2> pinned = {0x20F05354CD8A5EAFULL, 0x01C0A987D7BD5EE2ULL};
    EXPECT_EQ(hashes, pinned);
}

TEST(FillLand, SaysHowLongALandOfNearly60HectaresTakes) {
    // The largest of the first random lands, above 55 ha.
    std::uint64_t largest = 0;
    double largestSquareM = 0.0;
    for (std::uint64_t index = 0; index < 60; ++index) {
        const double squareM = NewLands::MakeRandomLand(index).mSquareM;
        if (squareM > largestSquareM) {
            largest = index;
            largestSquareM = squareM;
        }
    }
    const NewLands::RandomLand land = NewLands::MakeRandomLand(largest);
    for (std::size_t set = 0; set < 2; ++set) {
        const std::vector<LandKind> kinds = LandKindsOf(KindSets()[set]);
        const auto start = std::chrono::steady_clock::now();
        const FilledLand filled = FillLand(land.mLand, kinds, kKey);
        const auto took = std::chrono::steady_clock::now() - start;
        std::printf("%s: a land of %.1f ha took %.1f ms, with %zu pieces and %zu streets.\n",
                    std::string(KindSets()[set].mName).c_str(), land.mSquareM / 10'000.0,
                    std::chrono::duration<double, std::milli>(took).count(), filled.mPieces.size(),
                    filled.mStreets.size());
        EXPECT_FALSE(filled.mPieces.empty());
    }
    EXPECT_GT(largestSquareM, 550'000.0);
}

// ---- Plans

namespace {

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

// The Districts of `filled`: the pieces of each District Kind joined, each area one District.
std::vector<NewLands::DistrictOf> DistrictsOf(const FilledLand& filled, const KindSet& kinds) {
    std::vector<NewLands::DistrictOf> districts;
    for (std::size_t kind = 0; kind < kinds.mKinds.size(); ++kind) {
        std::vector<Ring> rings;
        for (const FilledPiece& piece : filled.mPieces) {
            if (piece.mKind == kind) {
                rings.push_back(piece.mRing);
            }
        }
        const auto areas = CityGrammar::Detail::BooleanAreas(BooleanOperation::Union, rings, {});
        if (!areas.has_value()) {
            ADD_FAILURE() << "Clipper2 failed";
            continue;
        }
        for (const Rings& area : *areas) {
            districts.push_back(
                {.mOutline = area, .mKind = std::string(kKinds[kinds.mKinds[kind]].mName)});
        }
    }
    return districts;
}

// A land with many inward corners: a border street that bends in and out along the older
// District, a bent Main Street, a straight one and an outer edge without a street.
NewLand JaggedLand() {
    const std::array<PointM, 15> ring = {{{.mEastM = 0.0, .mNorthM = 0.0},
                                          {.mEastM = 900.0, .mNorthM = 0.0},
                                          {.mEastM = 900.0, .mNorthM = 620.0},
                                          {.mEastM = 810.0, .mNorthM = 620.0},
                                          {.mEastM = 740.0, .mNorthM = 500.0},
                                          {.mEastM = 660.0, .mNorthM = 610.0},
                                          {.mEastM = 560.0, .mNorthM = 560.0},
                                          {.mEastM = 470.0, .mNorthM = 640.0},
                                          {.mEastM = 390.0, .mNorthM = 520.0},
                                          {.mEastM = 300.0, .mNorthM = 600.0},
                                          {.mEastM = 220.0, .mNorthM = 540.0},
                                          {.mEastM = 130.0, .mNorthM = 620.0},
                                          {.mEastM = 0.0, .mNorthM = 620.0},
                                          {.mEastM = 20.0, .mNorthM = 300.0},
                                          {.mEastM = 1.0, .mNorthM = 150.0}}};
    NewLand land = LandOf(ring, 8.0);
    land.mEdges[0] = {};
    for (const std::size_t edge : {1U, 12U, 13U, 14U}) {
        land.mEdges[edge] = {.mHalfWidthGu = MetresToGu(10.0), .mIsMainStreet = true};
    }
    for (std::size_t edge = 2; edge < 12; ++edge) {
        land.mEdges[edge].mIsBorder = true;
    }
    land.mOlderStreets.push_back({.mPoint = ToGrid({.mEastM = 515.0, .mNorthM = 600.0}),
                                  .mArriving = CityGrammar::Detail::Normalised(0.2, -1.0),
                                  .mWidthM = 14.0});
    return land;
}

} // namespace

TEST(FillLand, DrawsPlansOfThreeLandsWithLotsAndBuildings) {
    struct Drawn {
        std::string mName;
        NewLand mLand;
        std::size_t mKindSet;
    };
    const std::array<Drawn, 3> lands = {{{"gruenderzeit", NewLands::MakeRandomLand(3).mLand, 0},
                                         {"contemporary", NewLands::MakeRandomLand(5).mLand, 1},
                                         {"inward-corners", JaggedLand(), 2}}};
    for (const Drawn& drawn : lands) {
        SCOPED_TRACE(drawn.mName);
        const KindSet& kinds = KindSets()[drawn.mKindSet];
        const StreetPieces::Kind& first = kKinds[kinds.mKinds.front()];
        WritePlan(NewLands::LayoutOf(first.mEra, drawn.mLand, {}, {}),
                  std::format("land-{}-before.png", drawn.mName));
        const FilledLand filled = FillLand(drawn.mLand, LandKindsOf(kinds), kKey);
        Layout layout =
            NewLands::LayoutOf(first.mEra, drawn.mLand, filled, DistrictsOf(filled, kinds));
        const CityGrammar::Detail::RuleFile& file = StreetPieces::FileOf(first.mEra);
        const CityGrammar::Detail::PhaseFacts facts{.mRank = "big_city",
                                                    .mRegion = "north",
                                                    .mMainBuildings = 2000.0,
                                                    .mSettlementMainBuildings = 2000.0};
        for (std::uint32_t district = 0; district < layout.mDistricts.size(); ++district) {
            const CityGrammar::Result<void> lots =
                CityGrammar::Detail::AddLots(layout, district, file, 5, facts, nullptr);
            ASSERT_TRUE(lots.has_value()) << lots.error().mMessage;
            const CityGrammar::Detail::PlacementSettings settings{
                .mSeed = 5, .mPhase = 0, .mPhaseFacts = facts, .mCentre = layout.mCentre};
            const CityGrammar::Result<void> placed = CityGrammar::Detail::PlaceDistrict(
                layout, district, std::span(&file, 1), settings, nullptr);
            ASSERT_TRUE(placed.has_value()) << placed.error().mMessage;
        }
        for (const LayoutMistake& mistake : CheckLayout(layout)) {
            ADD_FAILURE() << Describe(mistake);
        }
        EXPECT_GT(layout.mFootprints.size(), 0U);
        WritePlan(layout, std::format("land-{}.png", drawn.mName));
    }
}

// ---- plain_rows

namespace {

using CityGrammar::Detail::PlainRowsEdge;
using CityGrammar::Detail::StreetPiece;

// Which edge PlainRowsEdge gives for `piece` with the edges of `border` on the border to the older
// District and those of `main` on a Main Street.
std::size_t RowsEdgeOf(const StreetPiece& piece, std::initializer_list<std::size_t> border,
                       std::initializer_list<std::size_t> main) {
    std::array<bool, 8> onBorder = {};
    std::array<bool, 8> onMain = {};
    for (const std::size_t edge : border) {
        onBorder.at(edge) = true;
    }
    for (const std::size_t edge : main) {
        onMain.at(edge) = true;
    }
    const std::size_t count = piece.mRing.size();
    return PlainRowsEdge(piece, std::span<const bool>(onBorder.data(), count),
                         std::span<const bool>(onMain.data(), count));
}

const CityGrammar::Detail::LandKind kVillageEdge{
    .mTechnique = CityGrammar::Detail::PlainRowsValues{.mBlockLengthM = 125.0, .mStreetM = 8.0},
    .mShare = 1.0};

} // namespace

TEST(FillLand, LaysTheRowsOfAPieceLessThan104MetresDeepAlongItsLongestEdge) {
    // 300 m along the bottom, 280 m along the top and 100 m deep: thin, so the longest edge, the
    // bottom, counts, wherever the border and the Main Streets are.
    const std::array<PointM, 4> ring = {{{.mEastM = 0.0, .mNorthM = 0.0},
                                         {.mEastM = 300.0, .mNorthM = 0.0},
                                         {.mEastM = 290.0, .mNorthM = 100.0},
                                         {.mEastM = 10.0, .mNorthM = 100.0}}};
    StreetPiece piece = StreetPieces::PieceOf(ring, 4.0);
    EXPECT_EQ(RowsEdgeOf(piece, {2}, {1, 3}), 0U);
    piece.mHalfWidthGuOfEachEdge[0].reset();
    EXPECT_EQ(RowsEdgeOf(piece, {2}, {1, 3}), 0U);
    // 105 m deep, it isn't thin: the border counts.
    const std::array<PointM, 4> deeper = {{{.mEastM = 0.0, .mNorthM = 0.0},
                                           {.mEastM = 300.0, .mNorthM = 0.0},
                                           {.mEastM = 290.0, .mNorthM = 105.0},
                                           {.mEastM = 10.0, .mNorthM = 105.0}}};
    EXPECT_EQ(RowsEdgeOf(StreetPieces::PieceOf(deeper, 4.0), {2}, {1, 3}), 2U);
}

TEST(FillLand, LaysTheRowsOfADeeperPieceAlongTheBorderThenAMainStreetThenAStreet) {
    // 300 by 200 m, no longer thin.
    StreetPiece piece = StreetPieces::Rectangle(300.0, 200.0, 4.0);
    // The longest edge on the border, even where a Main Street is longer.
    EXPECT_EQ(RowsEdgeOf(piece, {1, 3}, {0}), 1U);
    EXPECT_EQ(RowsEdgeOf(piece, {1, 2}, {0}), 2U);
    // Without a border, the longest on a Main Street.
    EXPECT_EQ(RowsEdgeOf(piece, {}, {3}), 3U);
    EXPECT_EQ(RowsEdgeOf(piece, {}, {1, 2}), 2U);
    // Without either, the longest edge that isn't on the outer edge of the Settlement.
    piece.mHalfWidthGuOfEachEdge[0].reset();
    EXPECT_EQ(RowsEdgeOf(piece, {}, {}), 2U);
    piece.mHalfWidthGuOfEachEdge[2].reset();
    EXPECT_EQ(RowsEdgeOf(piece, {}, {}), 1U);
    // Without any street, the longest edge, the first of those as long.
    piece.mHalfWidthGuOfEachEdge[1].reset();
    piece.mHalfWidthGuOfEachEdge[3].reset();
    EXPECT_EQ(RowsEdgeOf(piece, {}, {}), 0U);
}

TEST(FillLand, CutsAPieceOfPlainRowsLongerThan330MetresAcrossByAStreet10MetresWide) {
    const std::array<PointM, 4> ring = {{{.mEastM = 0.0, .mNorthM = 0.0},
                                         {.mEastM = 500.0, .mNorthM = 0.0},
                                         {.mEastM = 500.0, .mNorthM = 200.0},
                                         {.mEastM = 0.0, .mNorthM = 200.0}}};
    const NewLand land = LandOf(ring, 4.5);
    const std::array<LandKind, 1> kinds = {kVillageEdge};
    const FilledLand filled = FillLand(land, kinds, kKey, CityGrammar::Detail::kPlainPieceLimits);
    ASSERT_EQ(filled.mLandCuts, 1U);
    EXPECT_EQ(filled.mPieces.size(), 2U);
    const Street& cut = filled.mStreets.front();
    EXPECT_EQ(cut.mHalfWidthGu, MetresToGu(CityGrammar::Detail::kLongPlainPieceCutM / 2.0));
    for (const GridPoint& point : cut.mCentreLine) {
        EXPECT_NEAR(ToMetres(point).mEastM, 250.0, 0.01);
    }
    EXPECT_TRUE(NewLands::MeetOnlyAtSharedPoints(land, filled));
    // With the limits of other District Kinds, it stays whole, and so does one of 330 m.
    EXPECT_EQ(FillLand(land, kinds, kKey).mLandCuts, 0U);
    const std::array<PointM, 4> shorter = {{{.mEastM = 0.0, .mNorthM = 0.0},
                                            {.mEastM = 330.0, .mNorthM = 0.0},
                                            {.mEastM = 330.0, .mNorthM = 200.0},
                                            {.mEastM = 0.0, .mNorthM = 200.0}}};
    EXPECT_EQ(FillLand(LandOf(shorter, 4.5), kinds, kKey, CityGrammar::Detail::kPlainPieceLimits)
                  .mLandCuts,
              0U);
}

// A strip 300 m long between streets 9 m wide. 20 m deep without its streets, it is too shallow
// for the streets of other District Kinds and stays green, but a Phase of `plain_rows` makes it a
// piece, a row of houses on one side (#360). Less deep than kLeastPlainPieceDepthM, it stays green
// there too.
TEST(FillLand, MakesAPieceOfPlainRowsOfAStripTooShallowForOtherStreets) {
    const std::array<LandKind, 1> kinds = {kVillageEdge};
    const auto strip = [](double depthM) {
        const std::array<PointM, 4> ring = {{{.mEastM = 0.0, .mNorthM = 0.0},
                                             {.mEastM = 300.0, .mNorthM = 0.0},
                                             {.mEastM = 300.0, .mNorthM = depthM + 9.0},
                                             {.mEastM = 0.0, .mNorthM = depthM + 9.0}}};
        return LandOf(ring, 4.5);
    };
    const NewLand twenty = strip(20.0);
    const FilledLand plain = FillLand(twenty, kinds, kKey, CityGrammar::Detail::kPlainPieceLimits);
    EXPECT_EQ(plain.mPieces.size(), 1U);
    EXPECT_TRUE(plain.mGreen.empty());
    EXPECT_TRUE(NewLands::MeetOnlyAtSharedPoints(twenty, plain));
    const FilledLand other = FillLand(twenty, kinds, kKey);
    EXPECT_TRUE(other.mPieces.empty());
    EXPECT_EQ(other.mGreen.size(), 1U);
    const double leastM = CityGrammar::Detail::kLeastPlainPieceDepthM;
    EXPECT_EQ(FillLand(strip(leastM + 0.1), kinds, kKey, CityGrammar::Detail::kPlainPieceLimits)
                  .mPieces.size(),
              1U);
    const FilledLand shallow =
        FillLand(strip(leastM - 0.1), kinds, kKey, CityGrammar::Detail::kPlainPieceLimits);
    EXPECT_TRUE(shallow.mPieces.empty());
    EXPECT_EQ(shallow.mGreen.size(), 1U);
}

TEST(FillLand, LaysAFieldRowOfPlainRowsAlongTheOuterEdgeOfTheSettlement) {
    // 320 by 200 m. With the top without a street, the edge of the piece there has none, so the
    // row beside it is a field row, kLeastFieldRowDepthM to kMostFieldRowDepthM deep; with a
    // street there, the row is at least kLeastRowDepthM deep.
    const std::array<PointM, 4> ring = {{{.mEastM = 0.0, .mNorthM = 0.0},
                                         {.mEastM = 320.0, .mNorthM = 0.0},
                                         {.mEastM = 320.0, .mNorthM = 200.0},
                                         {.mEastM = 0.0, .mNorthM = 200.0}}};
    const std::array<LandKind, 1> kinds = {kVillageEdge};
    // How far the topmost row street lies from the top, in metres.
    const auto topRowM = [&](const NewLand& land) {
        const FilledLand filled =
            FillLand(land, kinds, kKey, CityGrammar::Detail::kPlainPieceLimits);
        EXPECT_TRUE(NewLands::MeetOnlyAtSharedPoints(land, filled));
        double topM = 0.0;
        for (const Street& street : filled.mStreets) {
            const Path& line = street.mCentreLine;
            for (std::size_t i = 0; i + 1 < line.size(); ++i) {
                const PointM from = ToMetres(line[i]);
                const PointM to = ToMetres(line[i + 1]);
                if (std::abs(to.mNorthM - from.mNorthM) < 1.0) {
                    topM = std::max(topM, from.mNorthM);
                }
            }
        }
        return 200.0 - topM;
    };
    NewLand field = LandOf(ring, 4.5);
    field.mEdges[2].mHalfWidthGu.reset();
    const double fieldRowM = topRowM(field);
    EXPECT_GE(fieldRowM, CityGrammar::Detail::kLeastFieldRowDepthM);
    // topRowM measures to the centre line of the row street, and the row ends at its edge.
    const double halfStreetM =
        std::get<CityGrammar::Detail::PlainRowsValues>(kVillageEdge.mTechnique).mStreetM / 2.0;
    EXPECT_LE(fieldRowM, CityGrammar::Detail::kMostFieldRowDepthM + halfStreetM);
    EXPECT_GE(topRowM(LandOf(ring, 4.5)), CityGrammar::Detail::kLeastRowDepthM);
}
