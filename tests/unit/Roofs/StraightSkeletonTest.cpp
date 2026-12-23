#include "Roofs/StraightSkeleton.hpp"

#include "Geometry/Grid.hpp"
#include "SkeletonChecks.hpp"
#include "SkeletonOutlines.hpp"

#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <utility>
#include <vector>

using CityGrammar::Detail::EdgeSpeed;
using CityGrammar::Detail::GridPoint;
using CityGrammar::Detail::GuToMetres;
using CityGrammar::Detail::kGridLimitGu;
using CityGrammar::Detail::kGridUnitsPerMetre;
using CityGrammar::Detail::MakeStraightSkeleton;
using CityGrammar::Detail::Ring;
using CityGrammar::Detail::SkeletonArc;
using CityGrammar::Detail::SkeletonNode;
using CityGrammar::Detail::StraightSkeleton;
using SkeletonChecks::Describe;
using SkeletonOutlines::At;
using SkeletonOutlines::LShape;
using SkeletonOutlines::OutlineWithSpeeds;
using SkeletonOutlines::Rectangle;
using SkeletonOutlines::TShape;
using SkeletonOutlines::UShape;
using SkeletonOutlines::WithVertical;

namespace {

// Positions and heights that rounding touches are compared within this, in metres. The shapes
// span at most about a hundred metres.
constexpr double kToleranceM = 1e-9;

// Nodes of the corpus's skeletons lie further apart than this, relative to the outline's extent,
// unless one event's nodes were split by rounding.
constexpr double kApartRelative = 1e-9;

// Checks that a skeleton is sound (SkeletonChecks::FaultOf) and that no two of its nodes are
// nearly at one place, as events at one time and place share one node.
void ExpectSound(const Ring& outline, const StraightSkeleton& skeleton, double pitch) {
    EXPECT_EQ(SkeletonChecks::FaultOf(outline, skeleton, pitch), "") << Describe(outline);
    EXPECT_EQ(SkeletonChecks::CloseNodes(outline, skeleton, kApartRelative), "")
        << Describe(outline);
}

// The skeleton of an outline, checked sound.
StraightSkeleton SoundSkeleton(const Ring& outline, double pitch) {
    const std::optional<StraightSkeleton> skeleton = MakeStraightSkeleton(outline, pitch);
    EXPECT_TRUE(skeleton.has_value()) << Describe(outline);
    if (!skeleton) {
        return {};
    }
    ExpectSound(outline, *skeleton, pitch);
    return *skeleton;
}

// The skeleton of an outline with its edges' speeds, checked sound.
StraightSkeleton SoundRoof(const OutlineWithSpeeds& shape, double pitch) {
    const std::optional<StraightSkeleton> skeleton =
        MakeStraightSkeleton(shape.mOutline, pitch, shape.mSpeeds);
    EXPECT_TRUE(skeleton.has_value()) << Describe(shape.mOutline, shape.mSpeeds);
    if (!skeleton) {
        return {};
    }
    EXPECT_EQ(SkeletonChecks::FaultOf(shape.mOutline, *skeleton, pitch, shape.mSpeeds), "")
        << Describe(shape.mOutline, shape.mSpeeds);
    EXPECT_EQ(SkeletonChecks::CloseNodes(shape.mOutline, *skeleton, kApartRelative), "")
        << Describe(shape.mOutline, shape.mSpeeds);
    return *skeleton;
}

// The nodes that the events made, past the outline's points.
std::vector<SkeletonNode> InnerNodes(const StraightSkeleton& skeleton, std::size_t count) {
    return {skeleton.mNodes.begin() + static_cast<std::ptrdiff_t>(count), skeleton.mNodes.end()};
}

// How many arcs end at or leave the node.
std::size_t Degree(const StraightSkeleton& skeleton, std::size_t node) {
    return static_cast<std::size_t>(
        std::count_if(skeleton.mArcs.begin(), skeleton.mArcs.end(), [node](const SkeletonArc& arc) {
            return arc.mFrom == node || arc.mTo == node;
        }));
}

// The index of the node at a place and height, which must exist exactly.
std::size_t NodeAt(const StraightSkeleton& skeleton, double eastM, double northM, double heightM) {
    for (std::size_t i = 0; i < skeleton.mNodes.size(); ++i) {
        const SkeletonNode& node = skeleton.mNodes[i];
        if (node.mEast == eastM && node.mNorth == northM && node.mHeight == heightM) {
            return i;
        }
    }
    ADD_FAILURE() << "no node at (" << eastM << ", " << northM << ", " << heightM << ")";
    return skeleton.mNodes.size();
}

bool HasArc(const StraightSkeleton& skeleton, std::size_t a, std::size_t b) {
    return std::any_of(
        skeleton.mArcs.begin(), skeleton.mArcs.end(), [a, b](const SkeletonArc& arc) {
            return (arc.mFrom == a && arc.mTo == b) || (arc.mFrom == b && arc.mTo == a);
        });
}

// Checks that the skeleton's nodes made by events are exactly these, in any order.
void ExpectInnerNodes(const StraightSkeleton& skeleton, std::size_t count,
                      std::vector<SkeletonNode> expected) {
    std::vector<SkeletonNode> actual = InnerNodes(skeleton, count);
    const auto byPlace = [](const SkeletonNode& a, const SkeletonNode& b) {
        if (a.mEast != b.mEast) {
            return a.mEast < b.mEast;
        }
        if (a.mNorth != b.mNorth) {
            return a.mNorth < b.mNorth;
        }
        return a.mHeight < b.mHeight;
    };
    std::sort(actual.begin(), actual.end(), byPlace);
    std::sort(expected.begin(), expected.end(), byPlace);
    ASSERT_EQ(actual.size(), expected.size());
    for (std::size_t i = 0; i < actual.size(); ++i) {
        EXPECT_EQ(actual[i].mEast, expected[i].mEast) << "node " << i;
        EXPECT_EQ(actual[i].mNorth, expected[i].mNorth) << "node " << i;
        EXPECT_EQ(actual[i].mHeight, expected[i].mHeight) << "node " << i;
    }
}

// Checks that every node of one skeleton lies within the tolerance of a node of the other, both
// ways, after the first is moved by `toOther`: the same roof, whatever tiny arcs either has.
template <typename Transform>
void ExpectSameNodes(const StraightSkeleton& skeleton, const StraightSkeleton& other,
                     Transform toOther, double tolerance) {
    std::vector<SkeletonNode> moved;
    for (const SkeletonNode& node : skeleton.mNodes) {
        moved.push_back(toOther(node));
    }
    const auto near = [tolerance](const SkeletonNode& a, const SkeletonNode& b) {
        return std::fabs(a.mEast - b.mEast) <= tolerance &&
               std::fabs(a.mNorth - b.mNorth) <= tolerance &&
               std::fabs(a.mHeight - b.mHeight) <= tolerance;
    };
    for (const SkeletonNode& node : moved) {
        EXPECT_TRUE(std::any_of(other.mNodes.begin(), other.mNodes.end(),
                                [&](const SkeletonNode& o) { return near(node, o); }))
            << "(" << node.mEast << ", " << node.mNorth << ", " << node.mHeight << ")";
    }
    for (const SkeletonNode& node : other.mNodes) {
        EXPECT_TRUE(std::any_of(moved.begin(), moved.end(),
                                [&](const SkeletonNode& m) { return near(node, m); }))
            << "(" << node.mEast << ", " << node.mNorth << ", " << node.mHeight << ")";
    }
}

// A node turned a quarter turn anticlockwise, as SkeletonOutlines::Turned(outline, 0, 1) turns
// an outline.
SkeletonNode QuarterTurned(const SkeletonNode& node) {
    return {.mEast = -node.mNorth, .mNorth = node.mEast, .mHeight = node.mHeight};
}

// A node mirrored east to west, as SkeletonOutlines::Mirrored mirrors an outline.
SkeletonNode MirroredNode(const SkeletonNode& node) {
    return {.mEast = -node.mEast, .mNorth = node.mNorth, .mHeight = node.mHeight};
}

// A node turned by the angle of (a, b) and scaled by its length, as SkeletonOutlines::Turned
// turns an outline; heights scale with the outline.
SkeletonNode TurnedNode(const SkeletonNode& node, std::int64_t a, std::int64_t b) {
    const double length = std::sqrt(static_cast<double>((a * a) + (b * b)));
    return {.mEast = (static_cast<double>(a) * node.mEast) - (static_cast<double>(b) * node.mNorth),
            .mNorth =
                (static_cast<double>(b) * node.mEast) + (static_cast<double>(a) * node.mNorth),
            .mHeight = node.mHeight * length};
}

// Checks that two skeletons are the same, bit for bit.
void ExpectIdentical(const StraightSkeleton& first, const StraightSkeleton& second) {
    ASSERT_EQ(first.mNodes.size(), second.mNodes.size());
    for (std::size_t i = 0; i < first.mNodes.size(); ++i) {
        EXPECT_EQ(first.mNodes[i].mEast, second.mNodes[i].mEast);
        EXPECT_EQ(first.mNodes[i].mNorth, second.mNodes[i].mNorth);
        EXPECT_EQ(first.mNodes[i].mHeight, second.mNodes[i].mHeight);
    }
    ASSERT_EQ(first.mArcs.size(), second.mArcs.size());
    for (std::size_t i = 0; i < first.mArcs.size(); ++i) {
        EXPECT_EQ(first.mArcs[i].mFrom, second.mArcs[i].mFrom);
        EXPECT_EQ(first.mArcs[i].mTo, second.mArcs[i].mTo);
    }
    EXPECT_EQ(first.mFaces, second.mFaces);
}

// Turns by the angles of (4, 3) and (12, 5), which keep right angles exact on the grid although
// their unit vectors aren't exact.
const std::vector<std::pair<std::int64_t, std::int64_t>> kPythagoreanTurns{{4, 3}, {12, 5}};

} // namespace

TEST(StraightSkeleton, RectangleHasItsRidgeOnItsCentreLine) {
    const double pitch = 0.75;
    const Ring outline = Rectangle(100, -50, 20, 8);
    const StraightSkeleton skeleton = SoundSkeleton(outline, pitch);
    // The ridge runs along the centre line, half the depth in from each end, at half the depth
    // times the pitch.
    ExpectInnerNodes(
        skeleton, 4,
        {{.mEast = 104, .mNorth = -46, .mHeight = 3}, {.mEast = 116, .mNorth = -46, .mHeight = 3}});
    const std::size_t west = NodeAt(skeleton, 104, -46, 3);
    const std::size_t east = NodeAt(skeleton, 116, -46, 3);
    EXPECT_TRUE(HasArc(skeleton, west, east));
    EXPECT_TRUE(HasArc(skeleton, 0, west));
    EXPECT_TRUE(HasArc(skeleton, 3, west));
    EXPECT_TRUE(HasArc(skeleton, 1, east));
    EXPECT_TRUE(HasArc(skeleton, 2, east));
    // The long sides carry trapezoids and the short ones hips.
    EXPECT_EQ(skeleton.mFaces[0], (std::vector<std::size_t>{0, 1, east, west}));
    EXPECT_EQ(skeleton.mFaces[1], (std::vector<std::size_t>{1, 2, east}));
    EXPECT_EQ(skeleton.mFaces[2], (std::vector<std::size_t>{2, 3, west, east}));
    EXPECT_EQ(skeleton.mFaces[3], (std::vector<std::size_t>{3, 0, west}));
}

TEST(StraightSkeleton, SquareMeetsInOneNode) {
    const StraightSkeleton skeleton = SoundSkeleton(Rectangle(0, 0, 10, 10), 1.0);
    ExpectInnerNodes(skeleton, 4, {{.mEast = 5, .mNorth = 5, .mHeight = 5}});
    EXPECT_EQ(Degree(skeleton, 4), 4U);
    for (const std::vector<std::size_t>& face : skeleton.mFaces) {
        EXPECT_EQ(face.size(), 3U);
        EXPECT_EQ(face[2], 4U);
    }
}

TEST(StraightSkeleton, TurnedRectangleHasItsRidgeOnItsCentreLine) {
    // A rectangle 10 m long and 5 m deep along (0.8, 0.6), whose right angles are exact on the
    // grid although its unit vectors aren't exact in binary.
    const double pitch = 0.5;
    const Ring outline{At(0, 0), At(8, 6), At(5, 10), At(-3, 4)};
    const StraightSkeleton skeleton = SoundSkeleton(outline, pitch);
    // The ridge's ends lie 2.5 m in from three sides: (0.5, 3.5) and (4.5, 6.5).
    const std::vector<SkeletonNode> inner = InnerNodes(skeleton, outline.size());
    ASSERT_EQ(inner.size(), 2U);
    const auto isNear = [](const SkeletonNode& node, double eastM, double northM) {
        return std::fabs(node.mEast - eastM) <= kToleranceM &&
               std::fabs(node.mNorth - northM) <= kToleranceM &&
               std::fabs(node.mHeight - 1.25) <= kToleranceM;
    };
    EXPECT_TRUE(std::any_of(inner.begin(), inner.end(),
                            [&](const SkeletonNode& node) { return isNear(node, 0.5, 3.5); }));
    EXPECT_TRUE(std::any_of(inner.begin(), inner.end(),
                            [&](const SkeletonNode& node) { return isNear(node, 4.5, 6.5); }));
    EXPECT_TRUE(HasArc(skeleton, 4, 5));
}

TEST(StraightSkeleton, LShapeWithEqualArmsMeetsAtItsInnerCorner) {
    const StraightSkeleton skeleton =
        SoundSkeleton({At(0, 0), At(20, 0), At(20, 10), At(10, 10), At(10, 20), At(0, 20)}, 1.0);
    ExpectInnerNodes(skeleton, 6,
                     {{.mEast = 15, .mNorth = 5, .mHeight = 5},
                      {.mEast = 5, .mNorth = 5, .mHeight = 5},
                      {.mEast = 5, .mNorth = 15, .mHeight = 5}});
    // The reflex corner's valley, the outer corner's hip and both ridges meet in one node.
    const std::size_t corner = NodeAt(skeleton, 5, 5, 5);
    EXPECT_EQ(Degree(skeleton, corner), 4U);
    EXPECT_TRUE(HasArc(skeleton, 3, corner));
    EXPECT_TRUE(HasArc(skeleton, 0, corner));
}

TEST(StraightSkeleton, LShapeWithUnequalArmsSteps) {
    // The 8 m arm's ridge ends where the 12 m arm's eaves meet it, and that arm's ridge rises on.
    const StraightSkeleton skeleton = SoundSkeleton(LShape(8, 12), 1.0);
    ExpectInnerNodes(skeleton, 6,
                     {{.mEast = 26, .mNorth = 4, .mHeight = 4},
                      {.mEast = 8, .mNorth = 4, .mHeight = 4},
                      {.mEast = 6, .mNorth = 6, .mHeight = 6},
                      {.mEast = 6, .mNorth = 14, .mHeight = 6}});
    EXPECT_TRUE(HasArc(skeleton, NodeAt(skeleton, 8, 4, 4), 3));
    EXPECT_TRUE(HasArc(skeleton, NodeAt(skeleton, 8, 4, 4), NodeAt(skeleton, 6, 6, 6)));
}

TEST(StraightSkeleton, TShapeWithEqualWidthsMeetsInOneJunction) {
    const StraightSkeleton skeleton = SoundSkeleton(TShape(10, 20), 1.0);
    ExpectInnerNodes(skeleton, 8,
                     {{.mEast = 15, .mNorth = 5, .mHeight = 5},
                      {.mEast = 15, .mNorth = 25, .mHeight = 5},
                      {.mEast = 25, .mNorth = 25, .mHeight = 5},
                      {.mEast = 5, .mNorth = 25, .mHeight = 5}});
    // The stem's ridge, both valleys and both halves of the bar's ridge.
    EXPECT_EQ(Degree(skeleton, NodeAt(skeleton, 15, 25, 5)), 5U);
}

TEST(StraightSkeleton, TShapeWithANarrowStemRisesBetweenItsValleys) {
    // The 6 m stem's ridge reaches the valleys at 3 m; above them, the two halves of the bar's
    // lower eaves meet along a line up to the bar's ridge at 5 m.
    const StraightSkeleton skeleton = SoundSkeleton(TShape(12, 18), 1.0);
    ExpectInnerNodes(skeleton, 8,
                     {{.mEast = 15, .mNorth = 3, .mHeight = 3},
                      {.mEast = 15, .mNorth = 23, .mHeight = 3},
                      {.mEast = 15, .mNorth = 25, .mHeight = 5},
                      {.mEast = 25, .mNorth = 25, .mHeight = 5},
                      {.mEast = 5, .mNorth = 25, .mHeight = 5}});
    EXPECT_TRUE(HasArc(skeleton, NodeAt(skeleton, 15, 23, 3), NodeAt(skeleton, 15, 25, 5)));
}

TEST(StraightSkeleton, UShapeJoinsBothArmsAlongItsBase) {
    const StraightSkeleton skeleton = SoundSkeleton(UShape(10, 10), 1.0);
    ExpectInnerNodes(skeleton, 8,
                     {{.mEast = 5, .mNorth = 5, .mHeight = 5},
                      {.mEast = 25, .mNorth = 5, .mHeight = 5},
                      {.mEast = 5, .mNorth = 15, .mHeight = 5},
                      {.mEast = 25, .mNorth = 15, .mHeight = 5}});
    const std::size_t west = NodeAt(skeleton, 5, 5, 5);
    const std::size_t east = NodeAt(skeleton, 25, 5, 5);
    EXPECT_TRUE(HasArc(skeleton, west, east));
    EXPECT_EQ(Degree(skeleton, west), 4U);
    EXPECT_EQ(Degree(skeleton, east), 4U);
}

TEST(StraightSkeleton, TriangleMeetsAtItsIncentre) {
    // The 30-40-50 triangle's incircle has radius 10 m, centred 10 m in from both legs.
    const double pitch = 0.6;
    const StraightSkeleton skeleton = SoundSkeleton({At(0, 0), At(40, 0), At(0, 30)}, pitch);
    ASSERT_EQ(skeleton.mNodes.size(), 4U);
    EXPECT_NEAR(skeleton.mNodes[3].mEast, 10.0, kToleranceM);
    EXPECT_NEAR(skeleton.mNodes[3].mNorth, 10.0, kToleranceM);
    EXPECT_NEAR(skeleton.mNodes[3].mHeight, 10.0 * pitch, kToleranceM);
}

TEST(StraightSkeleton, SharpForkMeetsAtItsIncentre) {
    const Ring outline{At(0, 0), At(100, 0), At(100, 6)};
    const StraightSkeleton skeleton = SoundSkeleton(outline, 1.0);
    ASSERT_EQ(skeleton.mNodes.size(), 4U);
    // The incentre weights each corner by the length of the side opposite it.
    const double hypotenuseM = std::sqrt(100.0 * 100.0 + 6.0 * 6.0);
    const double perimeterM = 100.0 + 6.0 + hypotenuseM;
    EXPECT_NEAR(skeleton.mNodes[3].mEast,
                (6.0 * 0.0 + hypotenuseM * 100.0 + 100.0 * 100.0) / perimeterM, kToleranceM);
    EXPECT_NEAR(skeleton.mNodes[3].mNorth, (100.0 * 6.0) / perimeterM, kToleranceM);
    EXPECT_NEAR(skeleton.mNodes[3].mHeight, 2.0 * 300.0 / perimeterM, kToleranceM);
}

TEST(StraightSkeleton, ConvexPolygonsBranchOncePerEvent) {
    // A convex outline has only edge events, each joining two vertices into one, so where no two
    // coincide it has two nodes fewer than points, each where three arcs meet.
    for (const Ring& outline :
         {Ring{At(0, 0), At(20, 0), At(26, 9), At(12, 18), At(-3, 10)},
          Ring{At(0, 0), At(14, -2), At(25, 4), At(27, 15), At(15, 22), At(2, 17)}}) {
        const StraightSkeleton skeleton = SoundSkeleton(outline, 1.0);
        ASSERT_EQ(skeleton.mNodes.size(), 2 * outline.size() - 2);
        for (std::size_t node = outline.size(); node < skeleton.mNodes.size(); ++node) {
            EXPECT_EQ(Degree(skeleton, node), 3U);
        }
    }
}

TEST(StraightSkeleton, QuadrilateralsAlongACurveHaveOneRidge) {
    for (const Ring& outline : {Ring{At(0, 0), At(20, -3), At(22, 9), At(2, 10)},
                                Ring{At(0, 0), At(12, 1.5), At(11, 13), At(-1, 11)},
                                Ring{At(0, 0), At(9, -0.5), At(10.5, 14), At(0.5, 12.5)}}) {
        const StraightSkeleton skeleton = SoundSkeleton(outline, 1.0);
        ASSERT_EQ(skeleton.mNodes.size(), 6U);
        EXPECT_TRUE(HasArc(skeleton, 4, 5));
    }
}

TEST(StraightSkeleton, PlusSignMeetsInOneCentreNode) {
    // Each arm's ridge and the four valleys from the centre square's reflex corners all reach the
    // centre at once.
    const StraightSkeleton skeleton = SoundSkeleton(SkeletonOutlines::Plus(10, 10), 1.0);
    ExpectInnerNodes(skeleton, 12,
                     {{.mEast = 15, .mNorth = 5, .mHeight = 5},
                      {.mEast = 25, .mNorth = 15, .mHeight = 5},
                      {.mEast = 15, .mNorth = 25, .mHeight = 5},
                      {.mEast = 5, .mNorth = 15, .mHeight = 5},
                      {.mEast = 15, .mNorth = 15, .mHeight = 5}});
    EXPECT_EQ(Degree(skeleton, NodeAt(skeleton, 15, 15, 5)), 8U);
}

TEST(StraightSkeleton, HShapeJoinsItsBarToBothPosts) {
    // Where the bar meets a post as wide as it, the post's ridge, its two valleys and the bar's
    // ridge meet in one junction, and the bar's ridge joins the two junctions.
    const StraightSkeleton skeleton = SoundSkeleton(SkeletonOutlines::HShape(8, 8), 1.0);
    ExpectInnerNodes(skeleton, 12,
                     {{.mEast = 4, .mNorth = 4, .mHeight = 4},
                      {.mEast = 4, .mNorth = 15, .mHeight = 4},
                      {.mEast = 4, .mNorth = 26, .mHeight = 4},
                      {.mEast = 26, .mNorth = 4, .mHeight = 4},
                      {.mEast = 26, .mNorth = 15, .mHeight = 4},
                      {.mEast = 26, .mNorth = 26, .mHeight = 4}});
    const std::size_t west = NodeAt(skeleton, 4, 15, 4);
    const std::size_t east = NodeAt(skeleton, 26, 15, 4);
    EXPECT_EQ(Degree(skeleton, west), 5U);
    EXPECT_EQ(Degree(skeleton, east), 5U);
    EXPECT_TRUE(HasArc(skeleton, west, east));
}

TEST(StraightSkeleton, OctagonMeetsInOneCentreNode) {
    // The sides along the axes go first, which leaves a square on its corner, whose four sides
    // all reach the centre at once: 7 / sqrt(2) m in from each.
    const double pitch = 0.8;
    const StraightSkeleton skeleton = SoundSkeleton(SkeletonOutlines::Octagon(), pitch);
    ASSERT_EQ(InnerNodes(skeleton, 8).size(), 5U);
    const std::size_t centre = skeleton.mNodes.size() - 1;
    EXPECT_NEAR(skeleton.mNodes[centre].mEast, 5.0, kToleranceM);
    EXPECT_NEAR(skeleton.mNodes[centre].mNorth, 5.0, kToleranceM);
    EXPECT_NEAR(skeleton.mNodes[centre].mHeight, 7.0 / std::sqrt(2.0) * pitch, kToleranceM);
    EXPECT_EQ(Degree(skeleton, centre), 4U);
}

TEST(StraightSkeleton, ReflexCornersMeetHeadOn) {
    // The notches' reflex corners run towards each other and meet in the centre, 3 / sqrt(2) m
    // in from the notches' sides, where the wavefront splits into a west and an east half.
    const StraightSkeleton skeleton = SoundSkeleton(SkeletonOutlines::Notched(), 1.0);
    const std::vector<SkeletonNode> inner = InnerNodes(skeleton, 10);
    const auto centre = std::find_if(inner.begin(), inner.end(), [](const SkeletonNode& node) {
        return std::fabs(node.mEast - 10.0) <= kToleranceM &&
               std::fabs(node.mNorth - 5.0) <= kToleranceM &&
               std::fabs(node.mHeight - 3.0 / std::sqrt(2.0)) <= kToleranceM;
    });
    ASSERT_NE(centre, inner.end());
    const std::size_t node = 10 + static_cast<std::size_t>(centre - inner.begin());
    EXPECT_EQ(Degree(skeleton, node), 4U);
    EXPECT_TRUE(HasArc(skeleton, 2, node));
    EXPECT_TRUE(HasArc(skeleton, 7, node));
}

TEST(StraightSkeleton, CorpusIsSound) {
    for (const Ring& outline : SkeletonOutlines::RightAngledCorpus()) {
        SoundSkeleton(outline, 1.0);
    }
    for (const Ring& outline : SkeletonOutlines::OtherCorpus()) {
        SoundSkeleton(outline, 0.8);
    }
}

TEST(StraightSkeleton, NearlyParallelEdgesAreSound) {
    // Bends of 10 degrees, 1 degree and the least the grid allows, either way, and forks and a
    // spike whose edges are nearly antiparallel.
    for (const Ring& outline : SkeletonOutlines::NearParallelCorpus()) {
        SoundSkeleton(outline, 1.0);
    }
}

TEST(StraightSkeleton, NearlyParallelEdgesBendTheRidgeEnd) {
    // A bend in the south side moves the west end of the ridge, which lies where the bent edges'
    // bisector meets the west side's: by less than the bend, and towards it.
    for (const std::int64_t riseGu : {1, 179, 1806}) {
        for (const std::int64_t sign : {1, -1}) {
            const Ring outline{At(0, 0),
                               {.mEast = 10 * kGridUnitsPerMetre, .mNorth = sign * riseGu},
                               At(20, 0),
                               At(20, 10),
                               At(0, 10)};
            const StraightSkeleton skeleton = SoundSkeleton(outline, 1.0);
            ASSERT_EQ(skeleton.mFaces.size(), 5U);
            // The west side's face is a triangle whose apex is the ridge's west end.
            ASSERT_EQ(skeleton.mFaces[4].size(), 3U);
            const SkeletonNode& apex = skeleton.mNodes[skeleton.mFaces[4][2]];
            const double bendM = GuToMetres(riseGu);
            EXPECT_GT(apex.mNorth * static_cast<double>(sign), 5.0 * static_cast<double>(sign));
            EXPECT_LT(std::fabs(apex.mNorth - 5.0), bendM);
        }
    }
}

TEST(StraightSkeleton, PointsAlongOneLineAreAllowed) {
    // A point in the middle of the long side moves straight in, to the ridge's end.
    const StraightSkeleton skeleton =
        SoundSkeleton({At(0, 0), At(5, 0), At(20, 0), At(20, 10), At(0, 10)}, 1.0);
    ExpectInnerNodes(
        skeleton, 5,
        {{.mEast = 5, .mNorth = 5, .mHeight = 5}, {.mEast = 15, .mNorth = 5, .mHeight = 5}});
    EXPECT_TRUE(HasArc(skeleton, 1, NodeAt(skeleton, 5, 5, 5)));
}

TEST(StraightSkeleton, HeightsScaleWithThePitch) {
    const Ring outline = LShape(8, 12);
    const StraightSkeleton flat = SoundSkeleton(outline, 0.25);
    const StraightSkeleton steep = SoundSkeleton(outline, 2.0);
    ASSERT_EQ(flat.mNodes.size(), steep.mNodes.size());
    for (std::size_t i = 0; i < flat.mNodes.size(); ++i) {
        EXPECT_EQ(flat.mNodes[i].mEast, steep.mNodes[i].mEast);
        EXPECT_EQ(flat.mNodes[i].mNorth, steep.mNodes[i].mNorth);
        EXPECT_EQ(flat.mNodes[i].mHeight * 8.0, steep.mNodes[i].mHeight);
    }
}

TEST(StraightSkeleton, IsTheSameEveryRun) {
    for (const Ring& outline : SkeletonOutlines::Corpus()) {
        SCOPED_TRACE(Describe(outline));
        const std::optional<StraightSkeleton> first = MakeStraightSkeleton(outline, 0.7);
        const std::optional<StraightSkeleton> second = MakeStraightSkeleton(outline, 0.7);
        ASSERT_TRUE(first && second);
        ExpectIdentical(*first, *second);
    }
    for (const OutlineWithSpeeds& shape : SkeletonOutlines::VerticalCorpus()) {
        SCOPED_TRACE(Describe(shape.mOutline, shape.mSpeeds));
        const std::optional<StraightSkeleton> first =
            MakeStraightSkeleton(shape.mOutline, 0.7, shape.mSpeeds);
        const std::optional<StraightSkeleton> second =
            MakeStraightSkeleton(shape.mOutline, 0.7, shape.mSpeeds);
        ASSERT_TRUE(first && second);
        ExpectIdentical(*first, *second);
    }
}

TEST(StraightSkeleton, EveryEdgePitchedIsTheHipRoof) {
    // With every speed given as Pitched, the skeleton is the hip roof's, bit for bit.
    for (const Ring& outline : SkeletonOutlines::Corpus()) {
        SCOPED_TRACE(Describe(outline));
        const std::vector<EdgeSpeed> pitched(outline.size(), EdgeSpeed::Pitched);
        const std::optional<StraightSkeleton> hip = MakeStraightSkeleton(outline, 0.7);
        const std::optional<StraightSkeleton> speeds = MakeStraightSkeleton(outline, 0.7, pitched);
        ASSERT_TRUE(hip && speeds);
        ExpectIdentical(*hip, *speeds);
    }
}

TEST(StraightSkeleton, MovingTheOutlineMovesTheSkeleton) {
    // Positions are computed from the outline's first point, so a building anywhere on the grid
    // gets the same skeleton, with the same heights bit for bit.
    constexpr std::int64_t kEastGu = 123'456'789;
    constexpr std::int64_t kNorthGu = -98'765'432;
    for (const Ring& outline : SkeletonOutlines::Corpus()) {
        SCOPED_TRACE(Describe(outline));
        const StraightSkeleton here = SoundSkeleton(outline, 1.0);
        const std::optional<StraightSkeleton> moved =
            MakeStraightSkeleton(SkeletonOutlines::Moved(outline, kEastGu, kNorthGu), 1.0);
        ASSERT_TRUE(moved.has_value());
        const StraightSkeleton& there = *moved;
        ASSERT_EQ(here.mNodes.size(), there.mNodes.size());
        for (std::size_t i = 0; i < here.mNodes.size(); ++i) {
            EXPECT_NEAR(here.mNodes[i].mEast + GuToMetres(kEastGu), there.mNodes[i].mEast, 1e-7);
            EXPECT_NEAR(here.mNodes[i].mNorth + GuToMetres(kNorthGu), there.mNodes[i].mNorth, 1e-7);
            EXPECT_EQ(here.mNodes[i].mHeight, there.mNodes[i].mHeight);
        }
        EXPECT_EQ(here.mFaces, there.mFaces);
    }
    for (const OutlineWithSpeeds& shape : SkeletonOutlines::VerticalCorpus()) {
        SCOPED_TRACE(Describe(shape.mOutline, shape.mSpeeds));
        const StraightSkeleton here = SoundRoof(shape, 1.0);
        const std::optional<StraightSkeleton> moved = MakeStraightSkeleton(
            SkeletonOutlines::Moved(shape.mOutline, kEastGu, kNorthGu), 1.0, shape.mSpeeds);
        ASSERT_TRUE(moved.has_value());
        const StraightSkeleton& there = *moved;
        ASSERT_EQ(here.mNodes.size(), there.mNodes.size());
        for (std::size_t i = 0; i < here.mNodes.size(); ++i) {
            EXPECT_NEAR(here.mNodes[i].mEast + GuToMetres(kEastGu), there.mNodes[i].mEast, 1e-7);
            EXPECT_NEAR(here.mNodes[i].mNorth + GuToMetres(kNorthGu), there.mNodes[i].mNorth, 1e-7);
            EXPECT_EQ(here.mNodes[i].mHeight, there.mNodes[i].mHeight);
        }
        EXPECT_EQ(here.mFaces, there.mFaces);
    }
}

TEST(StraightSkeleton, RightAngledShapesGiveTheSameRoofTurnedMirroredOrStartedElsewhere) {
    // Turned by quarter turns, mirrored or started at another point, the axis-aligned shapes keep
    // every value exact, so their nodes are the same ones, however the events' order changes.
    for (const Ring& outline : SkeletonOutlines::RightAngledCorpus()) {
        SCOPED_TRACE(Describe(outline));
        const StraightSkeleton skeleton = SoundSkeleton(outline, 1.0);
        const StraightSkeleton turned = SoundSkeleton(SkeletonOutlines::Turned(outline, 0, 1), 1.0);
        ExpectSameNodes(skeleton, turned, QuarterTurned, 0.0);
        EXPECT_EQ(turned.mNodes.size(), skeleton.mNodes.size());
        const StraightSkeleton mirrored = SoundSkeleton(SkeletonOutlines::Mirrored(outline), 1.0);
        ExpectSameNodes(skeleton, mirrored, MirroredNode, 0.0);
        EXPECT_EQ(mirrored.mNodes.size(), skeleton.mNodes.size());
        for (std::size_t first = 1; first < outline.size(); ++first) {
            const StraightSkeleton started =
                SoundSkeleton(SkeletonOutlines::StartingAt(outline, first), 1.0);
            ExpectSameNodes(skeleton, started, [](const SkeletonNode& node) { return node; }, 0.0);
            EXPECT_EQ(started.mNodes.size(), skeleton.mNodes.size());
        }
    }
}

TEST(StraightSkeleton, RightAngledShapesTurnedOffTheAxesGiveTheSameRoof) {
    // Turned by the angles of (4, 3) and (12, 5), and scaled by 5 and 13 to stay on the grid,
    // right angles stay exact but unit vectors don't. Events that coincide still coincide
    // exactly, so the roof has the same nodes, each within rounding of where it was.
    for (const Ring& outline : SkeletonOutlines::RightAngledCorpus()) {
        SCOPED_TRACE(Describe(outline));
        const StraightSkeleton skeleton = SoundSkeleton(outline, 1.0);
        for (const auto& [a, b] : kPythagoreanTurns) {
            const StraightSkeleton turned =
                SoundSkeleton(SkeletonOutlines::Turned(outline, a, b), 1.0);
            EXPECT_EQ(turned.mNodes.size(), skeleton.mNodes.size());
            ExpectSameNodes(
                skeleton, turned,
                [a, b](const SkeletonNode& node) { return TurnedNode(node, a, b); }, 1e-7);
        }
    }
}

TEST(StraightSkeleton, RefusesOutlinesItCantTake) {
    // Too few or too many points.
    EXPECT_FALSE(MakeStraightSkeleton({At(0, 0), At(10, 0)}, 1.0));
    Ring thirteen;
    for (int i = 0; i < 12; ++i) {
        thirteen.push_back(At(i, i * i));
    }
    thirteen.push_back(At(-1, 200));
    EXPECT_FALSE(MakeStraightSkeleton(thirteen, 1.0));
    // Clockwise.
    EXPECT_FALSE(MakeStraightSkeleton({At(0, 0), At(0, 10), At(10, 10), At(10, 0)}, 1.0));
    // A repeated point.
    EXPECT_FALSE(MakeStraightSkeleton({At(0, 0), At(10, 0), At(10, 0), At(10, 10)}, 1.0));
    // Edges that cross: a bow tie whose loops cancel out, and one whose loops don't.
    EXPECT_FALSE(MakeStraightSkeleton({At(0, 0), At(10, 10), At(10, 0), At(0, 10)}, 1.0));
    EXPECT_FALSE(
        MakeStraightSkeleton({At(0, 0), At(20, 0), At(20, 10), At(15, -5), At(5, 10)}, 1.0));
    // An edge that doubles back over the one before it.
    EXPECT_FALSE(
        MakeStraightSkeleton({At(0, 0), At(10, 0), At(10, 10), At(10, 5), At(0, 10)}, 1.0));
    // A point that touches another edge.
    EXPECT_FALSE(
        MakeStraightSkeleton({At(0, 0), At(20, 0), At(20, 10), At(10, 0), At(0, 10)}, 1.0));
    // A point beyond the grid limit.
    EXPECT_FALSE(MakeStraightSkeleton({GridPoint{.mEast = 0, .mNorth = 0},
                                       GridPoint{.mEast = kGridLimitGu + 1, .mNorth = 0},
                                       GridPoint{.mEast = 0, .mNorth = 1024}},
                                      1.0));
}

TEST(StraightSkeleton, GablesRunTheRidgeFromEndToEnd) {
    // Vertical ends: the ridge runs the whole length, and each end's face is a gable, a vertical
    // triangle up to the ridge.
    const double pitch = 0.75;
    const StraightSkeleton skeleton =
        SoundRoof(WithVertical(Rectangle(100, -50, 20, 8), {1, 3}), pitch);
    ExpectInnerNodes(
        skeleton, 4,
        {{.mEast = 100, .mNorth = -46, .mHeight = 3}, {.mEast = 120, .mNorth = -46, .mHeight = 3}});
    const std::size_t west = NodeAt(skeleton, 100, -46, 3);
    const std::size_t east = NodeAt(skeleton, 120, -46, 3);
    EXPECT_TRUE(HasArc(skeleton, west, east));
    EXPECT_TRUE(HasArc(skeleton, 0, west));
    EXPECT_TRUE(HasArc(skeleton, 3, west));
    EXPECT_TRUE(HasArc(skeleton, 1, east));
    EXPECT_TRUE(HasArc(skeleton, 2, east));
    EXPECT_EQ(skeleton.mFaces[0], (std::vector<std::size_t>{0, 1, east, west}));
    EXPECT_EQ(skeleton.mFaces[1], (std::vector<std::size_t>{1, 2, east}));
    EXPECT_EQ(skeleton.mFaces[2], (std::vector<std::size_t>{2, 3, west, east}));
    EXPECT_EQ(skeleton.mFaces[3], (std::vector<std::size_t>{3, 0, west}));
}

TEST(StraightSkeleton, AHalfHipHasAGableAtOneEnd) {
    const StraightSkeleton skeleton =
        SoundRoof(WithVertical(Rectangle(100, -50, 20, 8), {1}), 0.75);
    ExpectInnerNodes(
        skeleton, 4,
        {{.mEast = 104, .mNorth = -46, .mHeight = 3}, {.mEast = 120, .mNorth = -46, .mHeight = 3}});
    const std::size_t west = NodeAt(skeleton, 104, -46, 3);
    const std::size_t east = NodeAt(skeleton, 120, -46, 3);
    EXPECT_EQ(skeleton.mFaces[1], (std::vector<std::size_t>{1, 2, east}));
    EXPECT_EQ(skeleton.mFaces[3], (std::vector<std::size_t>{3, 0, west}));
}

TEST(StraightSkeleton, ALeanToRisesToTheTopOfTheWallOpposite) {
    // Walls on three sides: the one sloping face rises across the whole depth to the top of the
    // wall opposite, and the corners between walls rise straight up.
    const StraightSkeleton skeleton =
        SoundRoof(WithVertical(Rectangle(100, -50, 20, 8), {1, 2, 3}), 0.75);
    ExpectInnerNodes(
        skeleton, 4,
        {{.mEast = 100, .mNorth = -42, .mHeight = 6}, {.mEast = 120, .mNorth = -42, .mHeight = 6}});
    const std::size_t west = NodeAt(skeleton, 100, -42, 6);
    const std::size_t east = NodeAt(skeleton, 120, -42, 6);
    EXPECT_TRUE(HasArc(skeleton, 2, east));
    EXPECT_TRUE(HasArc(skeleton, 3, west));
    EXPECT_EQ(skeleton.mFaces[0], (std::vector<std::size_t>{0, 1, east, west}));
    EXPECT_EQ(skeleton.mFaces[2], (std::vector<std::size_t>{2, 3, west, east}));
}

TEST(StraightSkeleton, ACornerHouseRisesToTheCornerBetweenItsWalls) {
    // Shared walls on the south and east sides: the roof rises from the other two to one node over
    // the corner between the walls, whose arc rises straight up.
    const StraightSkeleton skeleton = SoundRoof(WithVertical(Rectangle(0, 0, 10, 10), {0, 1}), 0.5);
    ExpectInnerNodes(skeleton, 4, {{.mEast = 10, .mNorth = 0, .mHeight = 5}});
    EXPECT_TRUE(HasArc(skeleton, 1, 4));
    EXPECT_EQ(Degree(skeleton, 4), 4U);
}

TEST(StraightSkeleton, GablesOnLTAndUShapesEndTheirRidges) {
    // Each gabled end carries its ridge out to the end's middle; the valleys from the reflex
    // corners meet the ridges where they did on the hip roofs.
    const StraightSkeleton l = SoundRoof(WithVertical(LShape(10, 10), {1, 4}), 1.0);
    ExpectInnerNodes(l, 6,
                     {{.mEast = 30, .mNorth = 5, .mHeight = 5},
                      {.mEast = 5, .mNorth = 5, .mHeight = 5},
                      {.mEast = 5, .mNorth = 20, .mHeight = 5}});
    EXPECT_TRUE(HasArc(l, 3, NodeAt(l, 5, 5, 5)));
    const StraightSkeleton t = SoundRoof(WithVertical(TShape(10, 20), {0, 3, 5}), 1.0);
    ExpectInnerNodes(t, 8,
                     {{.mEast = 15, .mNorth = 0, .mHeight = 5},
                      {.mEast = 15, .mNorth = 25, .mHeight = 5},
                      {.mEast = 0, .mNorth = 25, .mHeight = 5},
                      {.mEast = 30, .mNorth = 25, .mHeight = 5}});
    EXPECT_EQ(Degree(t, NodeAt(t, 15, 25, 5)), 5U);
    const StraightSkeleton u = SoundRoof(WithVertical(UShape(10, 10), {2, 6}), 1.0);
    ExpectInnerNodes(u, 8,
                     {{.mEast = 5, .mNorth = 5, .mHeight = 5},
                      {.mEast = 25, .mNorth = 5, .mHeight = 5},
                      {.mEast = 5, .mNorth = 20, .mHeight = 5},
                      {.mEast = 25, .mNorth = 20, .mHeight = 5}});
}

TEST(StraightSkeleton, ARoofGoesOnPastTheTopOfAWallItReaches) {
    // Walls on both sides of an L's reflex corner. The arm's east face reaches the stem's wall,
    // along its own line, 8 m in, at 6 m: the wall's top ends there, 2 m long, and the face goes
    // on past it to the ridge, as the lowest of the roof's planes does.
    const StraightSkeleton skeleton = SoundRoof(WithVertical(LShape(10, 22), {2, 3}), 0.75);
    ExpectInnerNodes(skeleton, 6,
                     {{.mEast = 22, .mNorth = 10, .mHeight = 6},
                      {.mEast = 22, .mNorth = 12, .mHeight = 6},
                      {.mEast = 10, .mNorth = 10, .mHeight = 7.5},
                      {.mEast = 20, .mNorth = 10, .mHeight = 7.5}});
    const std::size_t corner = NodeAt(skeleton, 22, 10, 6);
    const std::size_t top = NodeAt(skeleton, 22, 12, 6);
    const std::size_t west = NodeAt(skeleton, 10, 10, 7.5);
    const std::size_t east = NodeAt(skeleton, 20, 10, 7.5);
    // The corner between the walls rises straight up, and the wall's top is level.
    EXPECT_TRUE(HasArc(skeleton, 3, corner));
    EXPECT_TRUE(HasArc(skeleton, corner, top));
    EXPECT_EQ(skeleton.mFaces[1], (std::vector<std::size_t>{1, 2, corner, top, east}));
    EXPECT_EQ(skeleton.mFaces[2], (std::vector<std::size_t>{2, 3, corner}));
    EXPECT_EQ(skeleton.mFaces[3], (std::vector<std::size_t>{3, 4, top, corner}));
    EXPECT_EQ(skeleton.mFaces[4], (std::vector<std::size_t>{4, 5, west, east, top}));
}

TEST(StraightSkeleton, ARoofThatEndsAtAWallLeavesTheWallToGoOn) {
    // The arm's hip reaches the reflex corner between the walls just as its eaves reach the
    // main part, so the arm's roof ends there, and the main part's wall goes on, its top rising to
    // the main part's ridge.
    const StraightSkeleton skeleton =
        SoundRoof(WithVertical(SkeletonOutlines::ArmOnAMainPart(), {3, 4}), 0.5);
    ExpectInnerNodes(skeleton, 6,
                     {{.mEast = 8, .mNorth = 10, .mHeight = 3},
                      {.mEast = 7, .mNorth = 7, .mHeight = 3.5},
                      {.mEast = 7, .mNorth = 10, .mHeight = 3.5}});
    const std::size_t corner = NodeAt(skeleton, 8, 10, 3);
    EXPECT_EQ(skeleton.mFaces[2], (std::vector<std::size_t>{2, 3, corner}));
    EXPECT_EQ(skeleton.mFaces[3], (std::vector<std::size_t>{3, 4, corner}));
    EXPECT_EQ(skeleton.mFaces[4],
              (std::vector<std::size_t>{4, 5, NodeAt(skeleton, 7, 10, 3.5), corner}));
}

TEST(StraightSkeleton, VerticalCorpusIsSound) {
    for (const OutlineWithSpeeds& shape : SkeletonOutlines::VerticalCorpus()) {
        SoundRoof(shape, 0.8);
    }
}

TEST(StraightSkeleton, VerticalEdgesGiveTheSameRoofTurnedMirroredOrStartedElsewhere) {
    // As for the hip roofs: axis-aligned shapes keep every value exact, so their nodes are the
    // same ones, and turned off the axes, each lies within rounding of where it was.
    for (const OutlineWithSpeeds& shape : SkeletonOutlines::RightAngledVerticalCorpus()) {
        SCOPED_TRACE(Describe(shape.mOutline, shape.mSpeeds));
        const StraightSkeleton skeleton = SoundRoof(shape, 1.0);
        const StraightSkeleton turned = SoundRoof(SkeletonOutlines::Turned(shape, 0, 1), 1.0);
        ExpectSameNodes(skeleton, turned, QuarterTurned, 0.0);
        EXPECT_EQ(turned.mNodes.size(), skeleton.mNodes.size());
        const StraightSkeleton mirrored = SoundRoof(SkeletonOutlines::Mirrored(shape), 1.0);
        ExpectSameNodes(skeleton, mirrored, MirroredNode, 0.0);
        EXPECT_EQ(mirrored.mNodes.size(), skeleton.mNodes.size());
        for (std::size_t first = 1; first < shape.mOutline.size(); ++first) {
            const StraightSkeleton started =
                SoundRoof(SkeletonOutlines::StartingAt(shape, first), 1.0);
            ExpectSameNodes(skeleton, started, [](const SkeletonNode& node) { return node; }, 0.0);
            EXPECT_EQ(started.mNodes.size(), skeleton.mNodes.size());
        }
        for (const auto& [a, b] : kPythagoreanTurns) {
            const StraightSkeleton offAxes = SoundRoof(SkeletonOutlines::Turned(shape, a, b), 1.0);
            EXPECT_EQ(offAxes.mNodes.size(), skeleton.mNodes.size());
            ExpectSameNodes(
                skeleton, offAxes,
                [a, b](const SkeletonNode& node) { return TurnedNode(node, a, b); }, 1e-7);
        }
    }
}

TEST(StraightSkeleton, RefusesSpeedsItCantTake) {
    // Every edge Vertical: there is no roof.
    EXPECT_FALSE(MakeStraightSkeleton(Rectangle(0, 0, 10, 10), 1.0,
                                      std::vector<EdgeSpeed>(4, EdgeSpeed::Vertical)));
    // Two edges along one line at different speeds.
    const OutlineWithSpeeds mixed =
        WithVertical({At(0, 0), At(10, 0), At(20, 0), At(20, 10), At(0, 10)}, {0});
    EXPECT_FALSE(MakeStraightSkeleton(mixed.mOutline, 1.0, mixed.mSpeeds));
}

TEST(StraightSkeleton, WallsAllRoundAPartLeaveItNoRoof) {
    // The arm's reflex corner carries the main part's north wall on across it, so walls close the
    // main part off on every side, and no sloping face reaches it.
    const OutlineWithSpeeds shape = WithVertical(
        {At(0, 0), At(14, 0), At(14, 24), At(8, 24), At(8, 18), At(0, 18)}, {0, 1, 4, 5});
    EXPECT_FALSE(MakeStraightSkeleton(shape.mOutline, 1.0, shape.mSpeeds));
}

TEST(StraightSkeleton, TakesTwelvePoints) {
    // A comb with three teeth: twelve points, four of them reflex.
    const StraightSkeleton skeleton =
        SoundSkeleton({At(0, 0), At(30, 0), At(30, 20), At(26, 20), At(26, 8), At(18, 8),
                       At(18, 20), At(12, 20), At(12, 8), At(4, 8), At(4, 20), At(0, 20)},
                      1.0);
    EXPECT_EQ(skeleton.mFaces.size(), 12U);
}
