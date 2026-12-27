#include "Roofs/RoofCheck.hpp"

#include "Roofs/RoofProfiles.hpp"
#include "Roofs/StraightSkeleton.hpp"
#include "SkeletonChecks.hpp"
#include "SkeletonOutlines.hpp"

#include <gtest/gtest.h>

#include <algorithm>
#include <cstddef>
#include <optional>
#include <utility>
#include <vector>

using CityGrammar::Detail::ChangeLine;
using CityGrammar::Detail::CheckRoof;
using CityGrammar::Detail::EdgeProfile;
using CityGrammar::Detail::EdgeSide;
using CityGrammar::Detail::EdgeSpeed;
using CityGrammar::Detail::MakeProfiledRoof;
using CityGrammar::Detail::MakeStraightSkeleton;
using CityGrammar::Detail::ProfiledRoof;
using CityGrammar::Detail::Ring;
using CityGrammar::Detail::RoofFault;
using CityGrammar::Detail::RoofPart;
using CityGrammar::Detail::RoofPiece;
using CityGrammar::Detail::SkeletonNode;
using CityGrammar::Detail::SlopeChange;
using CityGrammar::Detail::SteepToStreetProfiles;
using CityGrammar::Detail::StraightSkeleton;
using SkeletonChecks::Describe;
using SkeletonOutlines::OutlineWithSpeeds;

namespace {

constexpr double kPitch = 0.75;

// A rectangle 20 m wide and 8 m deep with gables at its east and west ends, and its roof, which
// CheckRoof takes. Its skeleton has the outline's four points, then the ridge's two ends; the
// faces are {0, 1, east, west}, {1, 2, east}, {2, 3, west, east} and {3, 0, west}.
struct GabledRoof {
    OutlineWithSpeeds mShape =
        SkeletonOutlines::WithVertical(SkeletonOutlines::Rectangle(100, -50, 20, 8), {1, 3});
    StraightSkeleton mSkeleton;
    std::size_t mWest = 0;
    std::size_t mEast = 0;

    GabledRoof() {
        const std::optional<StraightSkeleton> skeleton =
            MakeStraightSkeleton(mShape.mOutline, kPitch, mShape.mSpeeds);
        if (skeleton) {
            mSkeleton = *skeleton;
        }
        for (std::size_t node = 0; node < mSkeleton.mNodes.size(); ++node) {
            const SkeletonNode& at = mSkeleton.mNodes[node];
            if (at.mHeight == 3.0) {
                (at.mEast == 100.0 ? mWest : mEast) = node;
            }
        }
    }

    [[nodiscard]] RoofFault Check() const {
        return CheckRoof(mShape.mOutline, mShape.mSpeeds, kPitch, mSkeleton);
    }
};

// A row house 18 m wide and 16 m deep with the roof steep at the street, which CheckRoof takes. Its
// south edge is at the street, east and west are shared walls, and the north edge rises upright,
// then slopes. So it has a piece of every part: the street's two slopes, the walls, and the back's
// upright part and slope.
struct SteepRoof {
    Ring mOutline = SkeletonOutlines::Rectangle(-40, 30, 18, 16);
    std::vector<EdgeProfile> mProfiles = SteepToStreetProfiles(std::vector<EdgeSide>{
        EdgeSide::Street, EdgeSide::SharedWall, EdgeSide::Other, EdgeSide::SharedWall});
    ProfiledRoof mRoof;

    SteepRoof() {
        const std::optional<ProfiledRoof> roof = MakeProfiledRoof(mOutline, mProfiles);
        if (roof) {
            mRoof = *roof;
        }
    }

    [[nodiscard]] RoofFault Check() const { return CheckRoof(mOutline, mProfiles, mRoof); }

    // The piece of an edge's part.
    RoofPiece& Piece(std::size_t edge, RoofPart part) {
        const auto piece =
            std::find_if(mRoof.mPieces.begin(), mRoof.mPieces.end(),
                         [&](const RoofPiece& p) { return p.mEdge == edge && p.mPart == part; });
        EXPECT_NE(piece, mRoof.mPieces.end());
        return *piece;
    }
};

} // namespace

TEST(RoofCheck, TakesTheGabledRoofAsMade) {
    const GabledRoof roof;
    ASSERT_EQ(roof.mSkeleton.mNodes.size(), 6U);
    EXPECT_EQ(roof.mSkeleton.mFaces[0], (std::vector<std::size_t>{0, 1, roof.mEast, roof.mWest}));
    EXPECT_EQ(roof.Check(), RoofFault::None);
}

TEST(RoofCheck, TakesEveryRoofOfTheCorpus) {
    for (const Ring& outline : SkeletonOutlines::Corpus()) {
        const std::optional<StraightSkeleton> skeleton = MakeStraightSkeleton(outline, 0.8);
        ASSERT_TRUE(skeleton.has_value()) << Describe(outline);
        const std::vector<EdgeSpeed> pitched(outline.size(), EdgeSpeed::Pitched);
        EXPECT_EQ(CheckRoof(outline, pitched, 0.8, *skeleton), RoofFault::None)
            << Describe(outline);
    }
    for (const OutlineWithSpeeds& shape : SkeletonOutlines::VerticalCorpus()) {
        const std::optional<StraightSkeleton> skeleton =
            MakeStraightSkeleton(shape.mOutline, 0.8, shape.mSpeeds);
        ASSERT_TRUE(skeleton.has_value()) << Describe(shape.mOutline, shape.mSpeeds);
        EXPECT_EQ(CheckRoof(shape.mOutline, shape.mSpeeds, 0.8, *skeleton), RoofFault::None)
            << Describe(shape.mOutline, shape.mSpeeds);
    }
}

TEST(RoofCheck, FindsArcsThatArentATree) {
    // An arc between the east end's corners in place of the west hip: as many arcs as before,
    // but they close a cycle and leave a corner out.
    GabledRoof cycle;
    for (auto& arc : cycle.mSkeleton.mArcs) {
        if (arc.mFrom == 0) {
            arc = {.mFrom = 1, .mTo = 2};
        }
    }
    EXPECT_EQ(cycle.Check(), RoofFault::NotATree);
    // An arc to a node that isn't there.
    GabledRoof dangling;
    dangling.mSkeleton.mArcs.back().mTo = dangling.mSkeleton.mNodes.size();
    EXPECT_EQ(dangling.Check(), RoofFault::NotATree);
    // One arc too many.
    GabledRoof extra;
    extra.mSkeleton.mArcs.push_back({.mFrom = 0, .mTo = extra.mEast});
    EXPECT_EQ(extra.Check(), RoofFault::NotATree);
}

TEST(RoofCheck, FindsAFaceOffItsEdge) {
    // The ridge's west end raised, off the long sides' slopes.
    GabledRoof raised;
    raised.mSkeleton.mNodes[raised.mWest].mHeight += 0.1;
    EXPECT_EQ(raised.Check(), RoofFault::FaceOffItsEdge);
    // The ridge's east end moved past the east gable's line.
    GabledRoof moved;
    moved.mSkeleton.mNodes[moved.mEast].mEast += 0.1;
    EXPECT_EQ(moved.Check(), RoofFault::FaceOffItsEdge);
    // A gable taken for a Pitched edge: its face is vertical, not at the pitch.
    GabledRoof pitched;
    pitched.mShape.mSpeeds[1] = EdgeSpeed::Pitched;
    EXPECT_EQ(pitched.Check(), RoofFault::FaceOffItsEdge);
    // A face that doesn't start with its own edge.
    GabledRoof turned;
    turned.mSkeleton.mFaces[0] = {1, turned.mEast, turned.mWest, 0};
    EXPECT_EQ(turned.Check(), RoofFault::FaceOffItsEdge);
    // Fewer faces than edges, and fewer speeds.
    GabledRoof fewerFaces;
    fewerFaces.mSkeleton.mFaces.pop_back();
    EXPECT_EQ(fewerFaces.Check(), RoofFault::FaceOffItsEdge);
    GabledRoof fewerSpeeds;
    fewerSpeeds.mShape.mSpeeds.pop_back();
    EXPECT_EQ(fewerSpeeds.Check(), RoofFault::FaceOffItsEdge);
}

TEST(RoofCheck, FindsAFaceThatIsntSimple) {
    // The ridge's ends swapped in a long side's face: it crosses itself, in its own plane.
    GabledRoof swapped;
    std::swap(swapped.mSkeleton.mFaces[0][2], swapped.mSkeleton.mFaces[0][3]);
    EXPECT_EQ(swapped.Check(), RoofFault::FaceNotSimple);
    // A gable with only its edge.
    GabledRoof flat;
    flat.mSkeleton.mFaces[1].pop_back();
    EXPECT_EQ(flat.Check(), RoofFault::FaceNotSimple);
}

TEST(RoofCheck, FindsASurfaceThatIsntClosed) {
    // A long side's face without the ridge's west end: a triangle in its plane, whose side from
    // the ridge's east end down to the corner isn't an arc.
    GabledRoof open;
    open.mSkeleton.mFaces[0] = {0, 1, open.mEast};
    EXPECT_EQ(open.Check(), RoofFault::NotClosed);
}

TEST(RoofCheck, TakesTheSteepRoofAsMade) {
    SteepRoof roof;
    ASSERT_EQ(roof.mRoof.mPieces.size(), 6U);
    EXPECT_EQ(roof.Piece(0, RoofPart::SecondSlope).mNodes.size(), 4U);
    EXPECT_EQ(roof.Piece(2, RoofPart::Upright).mNodes.size(), 4U);
    EXPECT_EQ(roof.Check(), RoofFault::None);
}

TEST(RoofCheck, FindsProfilesThatArentOnePerUsableEdge) {
    SteepRoof fewer;
    fewer.mProfiles.pop_back();
    EXPECT_EQ(fewer.Check(), RoofFault::FaceOffItsEdge);
    SteepRoof flat;
    flat.mProfiles[2].mSlope = 0.0;
    EXPECT_EQ(flat.Check(), RoofFault::FaceOffItsEdge);
}

TEST(RoofCheck, FindsAPieceOfAPartItsEdgeHasnt) {
    // The street's face has no upright part.
    SteepRoof upright;
    upright.Piece(0, RoofPart::SecondSlope).mPart = RoofPart::Upright;
    EXPECT_EQ(upright.Check(), RoofFault::FaceOffItsEdge);
    // A wall taken for a roof face's slope: off the slope's plane.
    SteepRoof sloping;
    sloping.Piece(1, RoofPart::Wall).mPart = RoofPart::FirstSlope;
    EXPECT_EQ(sloping.Check(), RoofFault::FaceOffItsEdge);
}

TEST(RoofCheck, FindsAPieceOutsideItsPartsHeights) {
    // The street's face made with one slope, then checked as if that slope changed at 2 m to the
    // same slope: every node is in its plane, but the first slope's piece reaches above 2 m.
    SteepRoof roof;
    roof.mProfiles[0] =
        EdgeProfile{.mWall = false, .mUprightM = 0.0, .mSlope = 1.7, .mChange = std::nullopt};
    const std::optional<ProfiledRoof> once = MakeProfiledRoof(roof.mOutline, roof.mProfiles);
    ASSERT_TRUE(once.has_value());
    roof.mRoof = *once;
    EXPECT_EQ(roof.Check(), RoofFault::None);
    roof.mProfiles[0].mChange = SlopeChange{.mHeightM = 2.0, .mSlope = 1.7};
    EXPECT_EQ(roof.Check(), RoofFault::FaceOffItsEdge);
}

TEST(RoofCheck, FindsAnEdgeWithoutOneLowestPiece) {
    SteepRoof none;
    std::erase_if(none.mRoof.mPieces, [](const RoofPiece& piece) { return piece.mEdge == 1; });
    EXPECT_EQ(none.Check(), RoofFault::FaceOffItsEdge);
    SteepRoof two;
    two.mRoof.mPieces.push_back(two.Piece(1, RoofPart::Wall));
    EXPECT_EQ(two.Check(), RoofFault::FaceOffItsEdge);
}

TEST(RoofCheck, FindsAPieceThatDoesntStandOnAChangeLine) {
    // The change line under the street's second slope turned round.
    SteepRoof turned;
    for (ChangeLine& line : turned.mRoof.mChangeLines) {
        if (line.mEdge == 0) {
            std::swap(line.mFrom, line.mTo);
        }
    }
    EXPECT_EQ(turned.Check(), RoofFault::FaceOffItsEdge);
    // Taken for a change line of another edge.
    SteepRoof moved;
    for (ChangeLine& line : moved.mRoof.mChangeLines) {
        if (line.mEdge == 0) {
            line.mEdge = 1;
        }
    }
    EXPECT_EQ(moved.Check(), RoofFault::FaceOffItsEdge);
}

TEST(RoofCheck, FindsAChangeLineWithoutTwoEnds) {
    SteepRoof point;
    point.mRoof.mChangeLines.front().mTo = point.mRoof.mChangeLines.front().mFrom;
    EXPECT_EQ(point.Check(), RoofFault::FaceOffItsEdge);
    SteepRoof corner;
    corner.mRoof.mChangeLines.front().mTo = 2;
    EXPECT_EQ(corner.Check(), RoofFault::FaceOffItsEdge);
    SteepRoof dangling;
    dangling.mRoof.mChangeLines.front().mTo = dangling.mRoof.mNodes.size();
    EXPECT_EQ(dangling.Check(), RoofFault::FaceOffItsEdge);
}

TEST(RoofCheck, FindsAProfiledPieceThatIsntSimple) {
    // The top of the back's upright part crossed over, in its own vertical plane.
    SteepRoof crossed;
    std::vector<std::size_t>& nodes = crossed.Piece(2, RoofPart::Upright).mNodes;
    std::swap(nodes[2], nodes[3]);
    EXPECT_EQ(crossed.Check(), RoofFault::FaceNotSimple);
}

TEST(RoofCheck, FindsAProfiledSurfaceThatIsntClosed) {
    // A change line that no piece has as a side.
    SteepRoof extra;
    const ChangeLine back =
        *std::find_if(extra.mRoof.mChangeLines.begin(), extra.mRoof.mChangeLines.end(),
                      [](const ChangeLine& line) { return line.mEdge == 2; });
    const ChangeLine street =
        *std::find_if(extra.mRoof.mChangeLines.begin(), extra.mRoof.mChangeLines.end(),
                      [](const ChangeLine& line) { return line.mEdge == 0; });
    extra.mRoof.mChangeLines.push_back({.mFrom = back.mFrom, .mTo = street.mTo, .mEdge = 2});
    EXPECT_EQ(extra.Check(), RoofFault::NotClosed);
    // The street's second slope left out, so its change line and arcs have one side each.
    SteepRoof open;
    std::erase_if(open.mRoof.mPieces,
                  [](const RoofPiece& piece) { return piece.mPart == RoofPart::SecondSlope; });
    EXPECT_EQ(open.Check(), RoofFault::NotClosed);
}

TEST(RoofCheck, FindsAChangeLineTakenForAnArc) {
    SteepRoof cycle;
    const ChangeLine& line = cycle.mRoof.mChangeLines.front();
    cycle.mRoof.mArcs.push_back({.mFrom = line.mFrom, .mTo = line.mTo});
    EXPECT_EQ(cycle.Check(), RoofFault::NotATree);
}

TEST(RoofCheck, TakesAChangeOfSlopeWithinItsToleranceAndNoFurther) {
    // The street's face made with a slope of 1.7 that changes at 2.9 m to 1.7: both pieces lie in
    // one plane, so moving the height of the change in the profile moves only the heights its
    // pieces must keep to. Heights are checked within 1e-10 of the outline's extent of 18 m, plus
    // about 2e-13 m for its distance from the origin, times the steepest slope: about 3.06e-9 m.
    SteepRoof roof;
    roof.mProfiles[0].mChange = SlopeChange{.mHeightM = 2.9, .mSlope = 1.7};
    const std::optional<ProfiledRoof> made = MakeProfiledRoof(roof.mOutline, roof.mProfiles);
    ASSERT_TRUE(made.has_value());
    roof.mRoof = *made;
    ASSERT_EQ(roof.Check(), RoofFault::None);
    const auto checkedWithChangeAt = [&roof](double heightM) {
        SteepRoof moved = roof;
        moved.mProfiles[0].mChange->mHeightM = heightM;
        return moved.Check();
    };
    // Lower: the first slope's piece reaches above where its part ends. Higher: the second slope's
    // piece starts below where its part begins.
    EXPECT_EQ(checkedWithChangeAt(2.9 - 1.5e-9), RoofFault::None);
    EXPECT_EQ(checkedWithChangeAt(2.9 + 1.5e-9), RoofFault::None);
    EXPECT_EQ(checkedWithChangeAt(2.9 - 6e-9), RoofFault::FaceOffItsEdge);
    EXPECT_EQ(checkedWithChangeAt(2.9 + 6e-9), RoofFault::FaceOffItsEdge);
}

TEST(RoofCheck, FindsAnUprightPieceOffItsPlane) {
    // The top of the back's upright part moved 0.1 m inwards, off the vertical plane of its edge.
    SteepRoof moved;
    const std::vector<std::size_t>& nodes = moved.Piece(2, RoofPart::Upright).mNodes;
    moved.mRoof.mNodes[nodes[2]].mNorth -= 0.1;
    EXPECT_EQ(moved.Check(), RoofFault::FaceOffItsEdge);
}
