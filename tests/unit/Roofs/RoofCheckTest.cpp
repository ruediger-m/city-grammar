#include "Roofs/RoofCheck.hpp"

#include "Roofs/StraightSkeleton.hpp"
#include "SkeletonChecks.hpp"
#include "SkeletonOutlines.hpp"

#include <gtest/gtest.h>

#include <cstddef>
#include <optional>
#include <utility>
#include <vector>

using CityGrammar::Detail::CheckRoof;
using CityGrammar::Detail::EdgeSpeed;
using CityGrammar::Detail::MakeStraightSkeleton;
using CityGrammar::Detail::Ring;
using CityGrammar::Detail::RoofFault;
using CityGrammar::Detail::SkeletonNode;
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
