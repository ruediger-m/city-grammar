#include "Basics/Hash.hpp"
#include "Geometry/Grid.hpp"
#include "Geometry/Predicates.hpp"
#include "Roofs/RoofCheck.hpp"
#include "Roofs/RoofProfiles.hpp"
#include "Roofs/StraightSkeleton.hpp"
#include "SkeletonChecks.hpp"
#include "SkeletonOutlines.hpp"

#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <optional>
#include <span>
#include <string>
#include <utility>
#include <vector>

using CityGrammar::Detail::ChangeLine;
using CityGrammar::Detail::CheckRoof;
using CityGrammar::Detail::EdgeProfile;
using CityGrammar::Detail::EdgeSide;
using CityGrammar::Detail::GridPoint;
using CityGrammar::Detail::GuToMetres;
using CityGrammar::Detail::kGridUnitsPerMetre;
using CityGrammar::Detail::kMansardFace;
using CityGrammar::Detail::kSteepBackFace;
using CityGrammar::Detail::kSteepStreetFace;
using CityGrammar::Detail::kWallFace;
using CityGrammar::Detail::MakeProfiledRoof;
using CityGrammar::Detail::MansardProfiles;
using CityGrammar::Detail::MixBits;
using CityGrammar::Detail::Orientation;
using CityGrammar::Detail::ProfiledRoof;
using CityGrammar::Detail::Ring;
using CityGrammar::Detail::RoofFault;
using CityGrammar::Detail::RoofPart;
using CityGrammar::Detail::RoofPiece;
using CityGrammar::Detail::SkeletonArc;
using CityGrammar::Detail::SkeletonNode;
using CityGrammar::Detail::SlopeChange;
using CityGrammar::Detail::SteepToStreetProfiles;
using SkeletonChecks::Describe;
using SkeletonOutlines::At;
using SkeletonOutlines::Family;
using SkeletonOutlines::Rectangle;

// Tests of the profiled roofs: the mansard and the roof steep at the street on the buildings of
// the pictures, the L, T and U shapes, a roof's sameness however its outline is given, and random
// outlines of every family with both roofs and with random profiles.

namespace {

// Heights and positions that rounding touches are compared within this, in metres.
constexpr double kToleranceM = 1e-9;

// The measures of the ticket, given to the millimetre.
constexpr double kMillimetre = 5e-4;

// The seeds tried for each family, as for the hip roofs.
constexpr std::uint64_t kSeeds = 1000;

// A free mansard stands on at least this many of a family's outlines.
constexpr int kLeastFreeMansards = 900;

// The failures reported for a family before its test stops.
constexpr int kMostFailures = 5;

// The sides of a rectangle's edges, south, east, north and west, as on a row house: the street to
// the south, shared walls to the east and west, and a yard to the north.
const std::vector<EdgeSide> kRowHouse{EdgeSide::Street, EdgeSide::SharedWall, EdgeSide::Other,
                                      EdgeSide::SharedWall};

// Every edge free and away from the street.
std::vector<EdgeSide> FreeSides(std::size_t count) {
    return std::vector<EdgeSide>(count, EdgeSide::Other);
}

// The profiles' description for a failure's message.
std::string Describe(const Ring& outline, std::span<const EdgeProfile> profiles) {
    std::string text = SkeletonChecks::Describe(outline) + ", walls {";
    bool first = true;
    for (std::size_t edge = 0; edge < profiles.size(); ++edge) {
        if (profiles[edge].mWall) {
            text += (first ? "" : ", ") + std::to_string(edge);
            first = false;
        }
    }
    return text + "}";
}

// The roof of an outline with its profiles, checked sound by the tests' own check and by
// CheckRoof.
ProfiledRoof SoundRoof(const Ring& outline, std::span<const EdgeProfile> profiles) {
    const std::optional<ProfiledRoof> roof = MakeProfiledRoof(outline, profiles);
    EXPECT_TRUE(roof.has_value()) << Describe(outline, profiles);
    if (!roof) {
        return {};
    }
    EXPECT_EQ(SkeletonChecks::FaultOf(outline, *roof, profiles), "") << Describe(outline, profiles);
    EXPECT_EQ(CheckRoof(outline, profiles, *roof), RoofFault::None) << Describe(outline, profiles);
    return *roof;
}

std::size_t PiecesOf(const ProfiledRoof& roof, RoofPart part) {
    return static_cast<std::size_t>(
        std::count_if(roof.mPieces.begin(), roof.mPieces.end(),
                      [part](const RoofPiece& piece) { return piece.mPart == part; }));
}

std::size_t PiecesOf(const ProfiledRoof& roof, std::size_t edge, RoofPart part) {
    return static_cast<std::size_t>(std::count_if(
        roof.mPieces.begin(), roof.mPieces.end(), [edge, part](const RoofPiece& piece) {
            return piece.mEdge == edge && piece.mPart == part;
        }));
}

// The highest height of the roof's nodes.
double TopOf(const ProfiledRoof& roof) {
    double top = 0.0;
    for (const SkeletonNode& node : roof.mNodes) {
        top = std::max(top, node.mHeight);
    }
    return top;
}

// The nodes within kToleranceM of the roof's top.
std::vector<SkeletonNode> TopNodes(const ProfiledRoof& roof) {
    const double top = TopOf(roof);
    std::vector<SkeletonNode> nodes;
    for (const SkeletonNode& node : roof.mNodes) {
        if (node.mHeight >= top - kToleranceM) {
            nodes.push_back(node);
        }
    }
    return nodes;
}

// The nodes of the change lines of an edge.
std::vector<SkeletonNode> ChangeNodes(const ProfiledRoof& roof, std::size_t edge) {
    std::vector<SkeletonNode> nodes;
    for (const ChangeLine& line : roof.mChangeLines) {
        if (line.mEdge == edge) {
            nodes.push_back(roof.mNodes[line.mFrom]);
            nodes.push_back(roof.mNodes[line.mTo]);
        }
    }
    return nodes;
}

// The height of the roof's surface above a point in plan, within the outline: that of the sloping
// piece over it, from its edge's profile, or nothing where no piece is over it.
std::optional<double> SurfaceAt(const Ring& outline, const ProfiledRoof& roof,
                                std::span<const EdgeProfile> profiles, double eastM,
                                double northM) {
    for (const RoofPiece& piece : roof.mPieces) {
        if (piece.mPart != RoofPart::FirstSlope && piece.mPart != RoofPart::SecondSlope) {
            continue;
        }
        // Whether the point is inside the piece in plan, by the crossings of a ray to the east.
        bool inside = false;
        const std::size_t count = piece.mNodes.size();
        for (std::size_t i = 0; i < count; ++i) {
            const SkeletonNode& a = roof.mNodes[piece.mNodes[i]];
            const SkeletonNode& b = roof.mNodes[piece.mNodes[(i + 1) % count]];
            if ((a.mNorth > northM) != (b.mNorth > northM) &&
                eastM <
                    a.mEast + (northM - a.mNorth) * (b.mEast - a.mEast) / (b.mNorth - a.mNorth)) {
                inside = !inside;
            }
        }
        if (!inside) {
            continue;
        }
        const EdgeProfile& profile = profiles[piece.mEdge];
        const GridPoint& from = outline[piece.mEdge];
        const GridPoint& to = outline[(piece.mEdge + 1) % outline.size()];
        const double alongEastM = GuToMetres(to.mEast - from.mEast);
        const double alongNorthM = GuToMetres(to.mNorth - from.mNorth);
        const double distanceM = (alongEastM * (northM - GuToMetres(from.mNorth)) -
                                  alongNorthM * (eastM - GuToMetres(from.mEast))) /
                                 std::sqrt(alongEastM * alongEastM + alongNorthM * alongNorthM);
        const double firstM = profile.mUprightM + profile.mSlope * distanceM;
        if (piece.mPart == RoofPart::FirstSlope) {
            return firstM;
        }
        const double changeAtM = (profile.mChange->mHeightM - profile.mUprightM) / profile.mSlope;
        return profile.mChange->mHeightM + profile.mChange->mSlope * (distanceM - changeAtM);
    }
    return std::nullopt;
}

// Checks that every node of one roof lies within the tolerance of a node of the other, both ways,
// after the first is moved by `toOther`, and that they have as many nodes and pieces of each part.
template <typename Transform>
void ExpectSameRoof(const ProfiledRoof& roof, const ProfiledRoof& other, Transform toOther) {
    EXPECT_EQ(roof.mNodes.size(), other.mNodes.size());
    for (const RoofPart part :
         {RoofPart::Wall, RoofPart::Upright, RoofPart::FirstSlope, RoofPart::SecondSlope}) {
        EXPECT_EQ(PiecesOf(roof, part), PiecesOf(other, part));
    }
    std::vector<SkeletonNode> moved;
    for (const SkeletonNode& node : roof.mNodes) {
        moved.push_back(toOther(node));
    }
    const auto near = [](const SkeletonNode& a, const SkeletonNode& b) {
        return std::fabs(a.mEast - b.mEast) <= kToleranceM &&
               std::fabs(a.mNorth - b.mNorth) <= kToleranceM &&
               std::fabs(a.mHeight - b.mHeight) <= kToleranceM;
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

// An outline with where each of its edges stands.
struct OutlineWithSides {
    Ring mOutline;
    std::vector<EdgeSide> mSides;
};

// Mirrored with its sides: its edge i is the outline's edge count - 2 - i, reversed.
OutlineWithSides Mirrored(const OutlineWithSides& shape) {
    const std::size_t count = shape.mSides.size();
    std::vector<EdgeSide> sides;
    for (std::size_t edge = 0; edge < count; ++edge) {
        sides.push_back(shape.mSides[(2 * count - 2 - edge) % count]);
    }
    return {.mOutline = SkeletonOutlines::Mirrored(shape.mOutline), .mSides = std::move(sides)};
}

// Started at another point with its sides: its edge i is the outline's edge first + i.
OutlineWithSides StartingAt(const OutlineWithSides& shape, std::size_t first) {
    const std::size_t count = shape.mSides.size();
    std::vector<EdgeSide> sides;
    for (std::size_t edge = 0; edge < count; ++edge) {
        sides.push_back(shape.mSides[(first + edge) % count]);
    }
    return {.mOutline = SkeletonOutlines::StartingAt(shape.mOutline, first),
            .mSides = std::move(sides)};
}

// The right-angled shapes with walls of the hip roofs' corpus, as buildings: each Vertical edge a
// shared wall, and of the others, the first at the street with those along its line, and the
// rest free.
std::vector<OutlineWithSides> RightAngledBuildings() {
    std::vector<OutlineWithSides> buildings;
    for (const SkeletonOutlines::OutlineWithSpeeds& shape :
         SkeletonOutlines::RightAngledVerticalCorpus()) {
        std::vector<EdgeSide> sides;
        bool street = true;
        for (const CityGrammar::Detail::EdgeSpeed speed : shape.mSpeeds) {
            if (speed == CityGrammar::Detail::EdgeSpeed::Vertical) {
                sides.push_back(EdgeSide::SharedWall);
            } else {
                sides.push_back(street ? EdgeSide::Street : EdgeSide::Other);
                street = false;
            }
        }
        buildings.push_back({.mOutline = shape.mOutline, .mSides = std::move(sides)});
    }
    for (const Ring& outline : SkeletonOutlines::RightAngledCorpus()) {
        std::vector<EdgeSide> sides{EdgeSide::Street};
        sides.resize(outline.size(), EdgeSide::Other);
        buildings.push_back({.mOutline = outline, .mSides = std::move(sides)});
    }
    return buildings;
}

// A node mirrored east to west, as SkeletonOutlines::Mirrored mirrors an outline.
SkeletonNode MirroredNode(const SkeletonNode& node) {
    return {.mEast = -node.mEast, .mNorth = node.mNorth, .mHeight = node.mHeight};
}

// The roofs of a family's outline of a seed that the property tests make, each a name and the
// profiles.
std::vector<std::pair<std::string, std::vector<EdgeProfile>>>
RoofsOf(Family family, std::uint64_t seed, const Ring& outline) {
    const std::vector<EdgeSide> sides = SkeletonOutlines::RandomSides(family, seed, outline);
    return {{"free mansard", MansardProfiles(FreeSides(outline.size()))},
            {"mansard", MansardProfiles(sides)},
            {"steep at the street", SteepToStreetProfiles(sides)},
            {"random profiles", SkeletonOutlines::RandomProfiles(family, seed, outline)}};
}

// How many of a family's outlines get each roof of RoofsOf, in its order, as the pull request
// that brought the roofs says. Where walls close off a part that no sloping face reaches, or
// rounding spoils a roof, there is none.
struct Counts {
    Family mFamily;
    int mOutlines;
    std::array<int, 4> mRoofs;
};

constexpr std::array<Counts, 6> kCounts{{
    {.mFamily = Family::Star, .mOutlines = 951, .mRoofs = {951, 934, 927, 940}},
    {.mFamily = Family::CoarseStar, .mOutlines = 950, .mRoofs = {950, 935, 929, 937}},
    {.mFamily = Family::Cells, .mOutlines = 985, .mRoofs = {985, 979, 979, 982}},
    {.mFamily = Family::TurnedCells, .mOutlines = 981, .mRoofs = {981, 962, 969, 979}},
    {.mFamily = Family::RoundedCells, .mOutlines = 979, .mRoofs = {979, 973, 971, 975}},
    {.mFamily = Family::NearParallel, .mOutlines = 949, .mRoofs = {949, 925, 916, 929}},
}};

} // namespace

TEST(ProfiledRoof, AMansardWithSharedSidesChangesSlopeNearTheFrontAndTheBack) {
    const Ring outline = Rectangle(0, 0, 18, 12.5);
    const ProfiledRoof roof = SoundRoof(outline, MansardProfiles(kRowHouse));
    // The slope changes 2.92 / 2.6 = 1.123 m from the front and the back, at 2.92 m.
    const double changeAtM = 2.92 / 2.6;
    EXPECT_NEAR(changeAtM, 1.123, kMillimetre);
    ASSERT_EQ(roof.mChangeLines.size(), 2U);
    for (const auto& [edge, northM] :
         {std::pair{std::size_t{0}, changeAtM}, std::pair{std::size_t{2}, 12.5 - changeAtM}}) {
        const std::vector<SkeletonNode> nodes = ChangeNodes(roof, edge);
        ASSERT_EQ(nodes.size(), 2U);
        for (const SkeletonNode& node : nodes) {
            EXPECT_NEAR(node.mNorth, northM, kToleranceM);
            EXPECT_EQ(node.mHeight, 2.92);
        }
        EXPECT_EQ(std::fabs(nodes[0].mEast - nodes[1].mEast), 18.0);
    }
    // The ridge runs along the middle, from wall to wall, at 5.073 m.
    const double ridgeM = 2.92 + 0.42 * (6.25 - changeAtM);
    EXPECT_NEAR(ridgeM, 5.073, kMillimetre);
    const std::vector<SkeletonNode> ridge = TopNodes(roof);
    ASSERT_EQ(ridge.size(), 2U);
    for (const SkeletonNode& node : ridge) {
        EXPECT_NEAR(node.mNorth, 6.25, kToleranceM);
        EXPECT_NEAR(node.mHeight, ridgeM, kToleranceM);
    }
    EXPECT_NEAR(std::fabs(ridge[0].mEast - ridge[1].mEast), 18.0, kToleranceM);
    EXPECT_EQ(PiecesOf(roof, RoofPart::FirstSlope), 2U);
    EXPECT_EQ(PiecesOf(roof, RoofPart::SecondSlope), 2U);
    EXPECT_EQ(PiecesOf(roof, RoofPart::Wall), 2U);
}

TEST(ProfiledRoof, AFreeMansardHasAShortRidgeAndFourPiecesOfEachSlope) {
    const Ring outline = Rectangle(0, 0, 12, 10);
    const ProfiledRoof roof = SoundRoof(outline, MansardProfiles(FreeSides(4)));
    const double ridgeM = 2.92 + 0.42 * (5.0 - 2.92 / 2.6);
    EXPECT_NEAR(ridgeM, 4.548, kMillimetre);
    const std::vector<SkeletonNode> ridge = TopNodes(roof);
    ASSERT_EQ(ridge.size(), 2U);
    for (const SkeletonNode& node : ridge) {
        EXPECT_NEAR(node.mNorth, 5.0, kToleranceM);
        EXPECT_NEAR(node.mHeight, ridgeM, kToleranceM);
    }
    EXPECT_NEAR(std::fabs(ridge[0].mEast - ridge[1].mEast), 2.0, kToleranceM);
    EXPECT_EQ(PiecesOf(roof, RoofPart::FirstSlope), 4U);
    EXPECT_EQ(PiecesOf(roof, RoofPart::SecondSlope), 4U);
    EXPECT_EQ(roof.mChangeLines.size(), 4U);
}

TEST(ProfiledRoof, ANarrowMansardClosesBeforeItsSlopeChanges) {
    const Ring outline = Rectangle(0, 0, 18, 2);
    const ProfiledRoof roof = SoundRoof(outline, MansardProfiles(kRowHouse));
    // 1 m from the front and the back at a slope of 2.6, below the change at 2.92 m.
    const std::vector<SkeletonNode> ridge = TopNodes(roof);
    ASSERT_EQ(ridge.size(), 2U);
    for (const SkeletonNode& node : ridge) {
        EXPECT_NEAR(node.mNorth, 1.0, kToleranceM);
        EXPECT_NEAR(node.mHeight, 2.6, kToleranceM);
    }
    EXPECT_EQ(PiecesOf(roof, RoofPart::SecondSlope), 0U);
    EXPECT_TRUE(roof.mChangeLines.empty());
}

TEST(ProfiledRoof, ARoofThatClosesWhereItsSlopeChangesHasNoUpperPiece) {
    // The front and the back meet at half the depth, exactly where the slope changes. On about one
    // in ten of these houses, rounding puts the ridge just after the change.
    for (int depth = 2; depth <= 40; ++depth) {
        for (int slope = 1; slope <= 40; ++slope) {
            const double depthM = depth / 2.0;
            const double ridgeM = depth * slope / 40.0;
            const Ring outline = Rectangle(0, 0, 40, depthM);
            const EdgeProfile once{.mSlope = slope / 10.0, .mChange = std::nullopt};
            // Changed at the ridge, and a micrometre below it.
            for (const double changeM : {ridgeM, ridgeM - 1e-6}) {
                const EdgeProfile twice{.mSlope = slope / 10.0,
                                        .mChange = SlopeChange{.mHeightM = changeM, .mSlope = 0.3}};
                // With shared sides, free on all sides, and with a back that never changes, whose
                // roof runs with the height as its clock.
                for (const std::vector<EdgeProfile>& profiles :
                     {std::vector<EdgeProfile>{twice, kWallFace, twice, kWallFace},
                      std::vector<EdgeProfile>{twice, twice, twice, twice},
                      std::vector<EdgeProfile>{twice, kWallFace, once, kWallFace}}) {
                    const ProfiledRoof roof = SoundRoof(outline, profiles);
                    const bool changes = changeM < ridgeM;
                    // The upper piece is at most a few micrometres high.
                    EXPECT_NEAR(TopOf(roof), ridgeM, changes ? 1e-5 : kToleranceM);
                    EXPECT_EQ(PiecesOf(roof, RoofPart::SecondSlope) > 0, changes)
                        << depthM << " m deep at " << slope / 10.0;
                    EXPECT_EQ(roof.mChangeLines.empty(), !changes);
                }
            }
        }
    }
}

TEST(ProfiledRoof, ASteepRoofOnAShallowHouseMeetsTheBackBeforeItsSlopeChanges) {
    const Ring outline = Rectangle(0, 0, 18, 12.5);
    const ProfiledRoof roof = SoundRoof(outline, SteepToStreetProfiles(kRowHouse));
    // The street's slope of 1.7 meets the back's, 0.9 m upright and then 0.16, where
    // 1.7 x = 0.9 + 0.16 (12.5 - x).
    const double fromStreetM = 2.9 / 1.86;
    EXPECT_NEAR(fromStreetM, 1.559, kMillimetre);
    EXPECT_NEAR(1.7 * fromStreetM, 2.651, kMillimetre);
    const std::vector<SkeletonNode> top = TopNodes(roof);
    ASSERT_EQ(top.size(), 2U);
    for (const SkeletonNode& node : top) {
        EXPECT_NEAR(node.mNorth, fromStreetM, kToleranceM);
        EXPECT_NEAR(node.mHeight, 1.7 * fromStreetM, kToleranceM);
    }
    EXPECT_EQ(PiecesOf(roof, RoofPart::SecondSlope), 0U);
    // The back rises 0.9 m upright, then slopes.
    EXPECT_EQ(PiecesOf(roof, 2, RoofPart::Upright), 1U);
    EXPECT_EQ(PiecesOf(roof, 2, RoofPart::FirstSlope), 1U);
    const std::vector<SkeletonNode> back = ChangeNodes(roof, 2);
    ASSERT_EQ(back.size(), 2U);
    for (const SkeletonNode& node : back) {
        EXPECT_EQ(node.mNorth, 12.5);
        EXPECT_EQ(node.mHeight, 0.9);
    }
}

TEST(ProfiledRoof, ASteepRoofOnADeepHouseChangesSlopeBeforeItMeetsTheBack) {
    const Ring outline = Rectangle(0, 0, 18, 16);
    const ProfiledRoof roof = SoundRoof(outline, SteepToStreetProfiles(kRowHouse));
    const double changeAtM = 2.9 / 1.7;
    EXPECT_NEAR(changeAtM, 1.706, kMillimetre);
    const std::vector<SkeletonNode> change = ChangeNodes(roof, 0);
    ASSERT_EQ(change.size(), 2U);
    for (const SkeletonNode& node : change) {
        EXPECT_NEAR(node.mNorth, changeAtM, kToleranceM);
        EXPECT_EQ(node.mHeight, 2.9);
    }
    // 2.9 + 0.12 (x - 2.9 / 1.7) = 0.9 + 0.16 (16 - x).
    const double fromStreetM = (0.9 + 0.16 * 16 - 2.9 + 0.12 * changeAtM) / 0.28;
    const double topM = 0.9 + 0.16 * (16 - fromStreetM);
    EXPECT_NEAR(fromStreetM, 2.731, kMillimetre);
    EXPECT_NEAR(topM, 3.023, kMillimetre);
    const std::vector<SkeletonNode> top = TopNodes(roof);
    ASSERT_EQ(top.size(), 2U);
    for (const SkeletonNode& node : top) {
        EXPECT_NEAR(node.mNorth, fromStreetM, kToleranceM);
        EXPECT_NEAR(node.mHeight, topM, kToleranceM);
    }
    EXPECT_EQ(PiecesOf(roof, 0, RoofPart::FirstSlope), 1U);
    EXPECT_EQ(PiecesOf(roof, 0, RoofPart::SecondSlope), 1U);
}

TEST(ProfiledRoof, MansardsOnLTAndUShapesHaveValleysAtTheirInwardCorners) {
    std::size_t valleys = 0;
    for (const Ring& outline : SkeletonOutlines::RightAngledCorpus()) {
        SCOPED_TRACE(Describe(outline));
        const ProfiledRoof roof = SoundRoof(outline, MansardProfiles(FreeSides(outline.size())));
        const std::size_t count = outline.size();
        for (std::size_t corner = 0; corner < count; ++corner) {
            const GridPoint& before = outline[(corner + count - 1) % count];
            const GridPoint& after = outline[(corner + 1) % count];
            if (Orientation(before, outline[corner], after) >= 0) {
                continue;
            }
            // The valley rises from the inward corner between the faces of its two edges, which it
            // keeps at the same distance from, inside both.
            const auto arc =
                std::find_if(roof.mArcs.begin(), roof.mArcs.end(),
                             [corner](const SkeletonArc& a) { return a.mFrom == corner; });
            ASSERT_NE(arc, roof.mArcs.end());
            const SkeletonNode& top = roof.mNodes[arc->mTo];
            const auto distanceTo = [&](const GridPoint& from, const GridPoint& to) {
                const double eastM = GuToMetres(to.mEast - from.mEast);
                const double northM = GuToMetres(to.mNorth - from.mNorth);
                return (eastM * (top.mNorth - GuToMetres(from.mNorth)) -
                        northM * (top.mEast - GuToMetres(from.mEast))) /
                       std::sqrt(eastM * eastM + northM * northM);
            };
            const double toBeforeM = distanceTo(before, outline[corner]);
            const double toAfterM = distanceTo(outline[corner], after);
            EXPECT_GT(toBeforeM, 0.0);
            EXPECT_NEAR(toBeforeM, toAfterM, kToleranceM);
            ++valleys;
        }
    }
    // Of the L, T and U shapes, the plus signs and the H shapes.
    EXPECT_GE(valleys, 30U);
}

TEST(ProfiledRoof, ACornerHouseGetsBothRoofs) {
    // Two edges at the street, south and east, and two shared walls.
    const Ring outline = Rectangle(0, 0, 14, 12);
    const std::vector<EdgeSide> sides{EdgeSide::Street, EdgeSide::Street, EdgeSide::SharedWall,
                                      EdgeSide::SharedWall};
    const ProfiledRoof mansard = SoundRoof(outline, MansardProfiles(sides));
    EXPECT_EQ(PiecesOf(mansard, RoofPart::SecondSlope), 2U);
    const ProfiledRoof steep = SoundRoof(outline, SteepToStreetProfiles(sides));
    EXPECT_EQ(PiecesOf(steep, RoofPart::FirstSlope), 2U);
    EXPECT_EQ(PiecesOf(steep, RoofPart::SecondSlope), 2U);
    // The street's two faces meet in a hip from the corner between them.
    EXPECT_TRUE(std::any_of(steep.mArcs.begin(), steep.mArcs.end(),
                            [](const SkeletonArc& arc) { return arc.mFrom == 1; }));
}

TEST(ProfiledRoof, BothRoofsAreTheSameMirroredMovedOrStartedElsewhere) {
    constexpr std::int64_t kEastGu = 123'456'789;
    constexpr std::int64_t kNorthGu = -98'765'432;
    std::size_t checked = 0;
    for (const OutlineWithSides& building : RightAngledBuildings()) {
        SCOPED_TRACE(SkeletonChecks::Describe(building.mOutline));
        for (const auto make : {MansardProfiles, SteepToStreetProfiles}) {
            const std::optional<ProfiledRoof> roof =
                MakeProfiledRoof(building.mOutline, make(building.mSides));
            if (!roof) {
                continue;
            }
            ++checked;
            const OutlineWithSides mirrored = Mirrored(building);
            ExpectSameRoof(*roof, SoundRoof(mirrored.mOutline, make(mirrored.mSides)),
                           MirroredNode);
            const Ring moved = SkeletonOutlines::Moved(building.mOutline, kEastGu, kNorthGu);
            const std::optional<ProfiledRoof> there =
                MakeProfiledRoof(moved, make(building.mSides));
            ASSERT_TRUE(there.has_value());
            ASSERT_EQ(there->mNodes.size(), roof->mNodes.size());
            for (std::size_t i = 0; i < roof->mNodes.size(); ++i) {
                EXPECT_NEAR(roof->mNodes[i].mEast + GuToMetres(kEastGu), there->mNodes[i].mEast,
                            1e-7);
                EXPECT_NEAR(roof->mNodes[i].mNorth + GuToMetres(kNorthGu), there->mNodes[i].mNorth,
                            1e-7);
                EXPECT_EQ(roof->mNodes[i].mHeight, there->mNodes[i].mHeight);
            }
            for (std::size_t first = 1; first < building.mOutline.size(); ++first) {
                const OutlineWithSides started = StartingAt(building, first);
                ExpectSameRoof(*roof, SoundRoof(started.mOutline, make(started.mSides)),
                               [](const SkeletonNode& node) { return node; });
            }
        }
    }
    // Some shapes with walls all round a part have no roof.
    EXPECT_GE(checked, 80U);
}

TEST(ProfiledRoof, TheSameSlopeTwiceGivesTheSameSurfaceAsOneSlope) {
    // On the corpus's shapes with a steep face at the street and a flat one elsewhere, a change
    // of slope to the same slope leaves the surface as it was, within the check's tolerance, where
    // the roof only gains its change lines.
    EdgeProfile once{.mWall = false, .mUprightM = 0.0, .mSlope = 1.3, .mChange = std::nullopt};
    EdgeProfile twice = once;
    twice.mChange = SlopeChange{.mHeightM = 2.0, .mSlope = 1.3};
    std::size_t samples = 0;
    for (const OutlineWithSides& building : RightAngledBuildings()) {
        SCOPED_TRACE(SkeletonChecks::Describe(building.mOutline));
        std::vector<EdgeProfile> onceProfiles;
        std::vector<EdgeProfile> twiceProfiles;
        for (const EdgeSide side : building.mSides) {
            const EdgeProfile other{
                .mWall = false, .mUprightM = 0.5, .mSlope = 0.4, .mChange = std::nullopt};
            const bool wall = side == EdgeSide::SharedWall;
            const bool street = side == EdgeSide::Street;
            onceProfiles.push_back(wall ? kWallFace : (street ? once : other));
            twiceProfiles.push_back(wall ? kWallFace : (street ? twice : other));
        }
        const std::optional<ProfiledRoof> single =
            MakeProfiledRoof(building.mOutline, onceProfiles);
        if (!single) {
            continue;
        }
        const ProfiledRoof doubled = SoundRoof(building.mOutline, twiceProfiles);
        const double tolerance =
            SkeletonChecks::kRelativeTolerance * SkeletonChecks::ExtentM(building.mOutline) * 1.3;
        // Points on a grid of 0.37 m, off the outline's edges.
        for (int column = 0; column < 110; ++column) {
            for (int row = 0; row < 110; ++row) {
                const double eastM = -0.0137 + 0.37 * column;
                const double northM = 0.0213 + 0.37 * row;
                const std::optional<double> a =
                    SurfaceAt(building.mOutline, *single, onceProfiles, eastM, northM);
                const std::optional<double> b =
                    SurfaceAt(building.mOutline, doubled, twiceProfiles, eastM, northM);
                EXPECT_EQ(a.has_value(), b.has_value()) << eastM << ", " << northM;
                if (a && b) {
                    EXPECT_NEAR(*a, *b, tolerance) << eastM << ", " << northM;
                    ++samples;
                }
            }
        }
    }
    EXPECT_GT(samples, 50'000U);
}

TEST(ProfiledRoof, RefusesProfilesItCantTake) {
    const Ring outline = Rectangle(0, 0, 10, 8);
    // Not one profile per edge.
    EXPECT_FALSE(MakeProfiledRoof(outline, std::vector<EdgeProfile>(3, kMansardFace)));
    // Every edge a wall.
    EXPECT_FALSE(MakeProfiledRoof(outline, std::vector<EdgeProfile>(4, kWallFace)));
    // A slope of zero, one that isn't finite, a negative upright part, and a change of slope
    // within the upright part.
    for (const auto& spoil : std::initializer_list<void (*)(EdgeProfile&)>{
             [](EdgeProfile& profile) { profile.mSlope = 0.0; },
             [](EdgeProfile& profile) { profile.mSlope = std::nan(""); },
             [](EdgeProfile& profile) { profile.mUprightM = -0.1; },
             [](EdgeProfile& profile) {
                 profile.mUprightM = 3.0;
                 profile.mChange = SlopeChange{.mHeightM = 2.0, .mSlope = 0.5};
             },
             [](EdgeProfile& profile) {
                 profile.mChange = SlopeChange{.mHeightM = 2.0, .mSlope = -0.5};
             }}) {
        std::vector<EdgeProfile> profiles(4, kSteepBackFace);
        spoil(profiles[1]);
        EXPECT_FALSE(MakeProfiledRoof(outline, profiles));
    }
    // Edges along one line with different profiles.
    const Ring straight{At(0, 0), At(5, 0), At(10, 0), At(10, 8), At(0, 8)};
    std::vector<EdgeProfile> profiles(5, kMansardFace);
    profiles[1] = kSteepStreetFace;
    EXPECT_FALSE(MakeProfiledRoof(straight, profiles));
    profiles[1] = kMansardFace;
    SoundRoof(straight, profiles);
}

TEST(ProfiledRoof, TheTestsOwnCheckFindsKnownMistakes) {
    const Ring outline = Rectangle(0, 0, 18, 16);
    const std::vector<EdgeProfile> profiles = SteepToStreetProfiles(kRowHouse);
    const ProfiledRoof roof = SoundRoof(outline, profiles);
    // A node raised off its pieces' planes.
    ProfiledRoof raised = roof;
    raised.mNodes.back().mHeight += 0.01;
    EXPECT_NE(SkeletonChecks::FaultOf(outline, raised, profiles), "");
    // A change line left out.
    ProfiledRoof lineless = roof;
    lineless.mChangeLines.pop_back();
    EXPECT_NE(SkeletonChecks::FaultOf(outline, lineless, profiles), "");
    // A piece of a part its edge hasn't.
    ProfiledRoof wrongPart = roof;
    wrongPart.mPieces.front().mPart = RoofPart::Upright;
    EXPECT_NE(SkeletonChecks::FaultOf(outline, wrongPart, profiles), "");
    // A piece left out.
    ProfiledRoof open = roof;
    open.mPieces.pop_back();
    EXPECT_NE(SkeletonChecks::FaultOf(outline, open, profiles), "");
    // The change of slope at another height than the roof's.
    EdgeProfile lowerStreet = kSteepStreetFace;
    lowerStreet.mChange = SlopeChange{.mHeightM = 2.8, .mSlope = 0.12};
    const std::vector<EdgeProfile> lower{lowerStreet, kWallFace, kSteepBackFace, kWallFace};
    EXPECT_NE(SkeletonChecks::FaultOf(outline, roof, lower), "");
}

class ProfiledRoofProperties : public ::testing::TestWithParam<Family> {};

TEST_P(ProfiledRoofProperties, EveryRoofIsClosedOrFails) {
    // Every outline of the family with a free mansard, and with the mansard, the roof steep at the
    // street and random profiles on random sides. A roof that comes back passed CheckRoof and must
    // be closed by the tests' own check; one that doesn't is reported as failed, so its caller
    // takes a simpler roof.
    const Family family = GetParam();
    const auto expected =
        std::find_if(kCounts.begin(), kCounts.end(),
                     [family](const Counts& counts) { return counts.mFamily == family; });
    ASSERT_NE(expected, kCounts.end());
    int outlines = 0;
    std::array<int, 4> roofs{};
    int failures = 0;
    for (std::uint64_t seed = 0; seed < kSeeds && failures < kMostFailures; ++seed) {
        const std::optional<Ring> outline = SkeletonOutlines::RandomOutline(family, seed);
        if (!outline) {
            continue;
        }
        ++outlines;
        const auto kinds = RoofsOf(family, seed, *outline);
        for (std::size_t kind = 0; kind < kinds.size(); ++kind) {
            const auto& [name, profiles] = kinds[kind];
            const std::optional<ProfiledRoof> roof = MakeProfiledRoof(*outline, profiles);
            if (!roof) {
                continue;
            }
            ++roofs.at(kind);
            std::string fault = SkeletonChecks::FaultOf(*outline, *roof, profiles);
            if (fault.empty() && CheckRoof(*outline, profiles, *roof) != RoofFault::None) {
                fault = "fails CheckRoof";
            }
            if (!fault.empty()) {
                ++failures;
                ADD_FAILURE() << SkeletonOutlines::NameOf(family) << " seed " << seed << ", "
                              << name << ": " << fault << "\n  outline "
                              << Describe(*outline, profiles);
            }
        }
    }
    EXPECT_EQ(outlines, expected->mOutlines);
    EXPECT_EQ(roofs, expected->mRoofs);
    EXPECT_GE(roofs[0], kLeastFreeMansards);
}

TEST(ProfiledRoofOnEverySystem, GivesTheSameRoofsToTheLastBit) {
    // As for the hip roofs (ADR 0001): this hash of the property tests' roofs changes only when the
    // roofs or the outlines do. Then put the new value here, once every system gives it.
    std::uint64_t hash = 0;
    const auto add = [&hash](std::uint64_t value) {
        hash = MixBits(hash ^ value);
    };
    for (const Family family : SkeletonOutlines::kFamilies) {
        for (std::uint64_t seed = 0; seed < kSeeds; ++seed) {
            const std::optional<Ring> outline = SkeletonOutlines::RandomOutline(family, seed);
            if (!outline) {
                continue;
            }
            for (const auto& [name, profiles] : RoofsOf(family, seed, *outline)) {
                const std::optional<ProfiledRoof> roof = MakeProfiledRoof(*outline, profiles);
                add(roof ? roof->mNodes.size() : 0);
                if (!roof) {
                    continue;
                }
                for (const SkeletonNode& node : roof->mNodes) {
                    add(std::bit_cast<std::uint64_t>(node.mEast));
                    add(std::bit_cast<std::uint64_t>(node.mNorth));
                    add(std::bit_cast<std::uint64_t>(node.mHeight));
                }
                for (const RoofPiece& piece : roof->mPieces) {
                    add(piece.mEdge);
                    add(static_cast<std::uint64_t>(piece.mPart));
                    for (const std::size_t node : piece.mNodes) {
                        add(node);
                    }
                }
            }
        }
    }
    EXPECT_EQ(hash, 1433112916172643142U);
}

// The parameter isn't called info: the macro has one of that name, which GCC's -Wshadow flags.
INSTANTIATE_TEST_SUITE_P(Families, ProfiledRoofProperties,
                         ::testing::ValuesIn(SkeletonOutlines::kFamilies),
                         [](const ::testing::TestParamInfo<Family>& family) {
                             return std::string(SkeletonOutlines::NameOf(family.param));
                         });
