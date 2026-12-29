#include "Facades/Bay.hpp"

#include "Facades/Facade.hpp"
#include "Geometry/Grid.hpp"
#include "Roofs/RoofProfiles.hpp"
#include "Rules/BuildingLook.hpp"
#include "Rules/Evaluation.hpp"
#include "Rules/RuleFile.hpp"
#include "unit/Facades/ExampleWalls.hpp"
#include "unit/Facades/FacadeChecks.hpp"

#include <CityGrammar/Result.hpp>

#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

using CityGrammar::Result;
using CityGrammar::Detail::AddBay;
using CityGrammar::Detail::BuildingLook;
using CityGrammar::Detail::EdgeSide;
using CityGrammar::Detail::FacadeMesh;
using CityGrammar::Detail::FacadePart;
using CityGrammar::Detail::FacadeWall;
using CityGrammar::Detail::FactValues;
using CityGrammar::Detail::FrameFace;
using CityGrammar::Detail::GridPoint;
using CityGrammar::Detail::LevelOfDetail;
using CityGrammar::Detail::MetresToGu;
using CityGrammar::Detail::RuleFile;
using CityGrammar::Detail::ShapePiece;
using CityGrammar::Detail::ShapeSettings;
using ExampleWalls::BuildingFacts;
using ExampleWalls::ColourIndex;
using ExampleWalls::Heights;
using ExampleWalls::Look;
using ExampleWalls::WallAlongEast;
using FacadeChecks::Distance;
using FacadeChecks::ReadBuildings;
using FacadeChecks::Turned;

namespace {

using Vector = std::array<double, 3>;

constexpr std::array<LevelOfDetail, 2> kLevels = {LevelOfDetail::Full, LevelOfDetail::Simpler};

// The rules of the ticket: a bay 3 m wide in the middle of the wall, above the ground floor.
constexpr std::string_view kTicketRules =
    "StreetWall = \"up { 4.8: Plain | rest: Upper }\"\n"
    "Upper = \"across { rest: Plain | 3: Bay | rest: Plain }\"";

// The building of the ticket: 4 storeys, eaves at 15.3 m, windows of 1.15 x 2.1 m with a sill of
// 0.75 m.
BuildingLook TicketLook() {
    return Look("white_frame", 1.15, 2.1, 0.75);
}

// What MakeFacade makes of a wall at the street `lengthM` long, with its eaves on the top storey
// of `heights`, failing the test on a mistake or a fault of the mesh.
FacadeMesh Made(std::string_view rules, LevelOfDetail detail, const Heights& heights = {},
                double lengthM = 12.0, EdgeSide side = EdgeSide::Street,
                std::optional<double> eavesM = std::nullopt) {
    const std::optional<RuleFile> file = ReadBuildings(rules);
    if (!file.has_value()) {
        return {};
    }
    Result<FacadeMesh> made =
        ExampleWalls::FacadeOf(*file, WallAlongEast(lengthM, eavesM.value_or(heights.TopM()), side),
                               BuildingFacts(heights), TicketLook(), detail);
    if (!made.has_value()) {
        ADD_FAILURE() << made.error().mMessage;
        return {};
    }
    EXPECT_EQ(FacadeChecks::FaultOf(made.value()), "");
    return std::move(made).value();
}

// A face of a mesh: its corners in metres, x east, y up and z south, and its normal.
struct Face {
    std::size_t mColour = 0;
    std::vector<Vector> mCorners;
    Vector mNormal{};
};

Vector ToVector(const std::array<float, 3>& value) {
    return {static_cast<double>(value[0]), static_cast<double>(value[1]),
            static_cast<double>(value[2])};
}

// The faces of `mesh`: each a fan of triangles from its first point, with points of its own.
std::vector<Face> FacesOf(const FacadeMesh& mesh) {
    std::vector<Face> faces;
    for (const FacadePart& part : mesh.mParts) {
        std::size_t t = part.mFirstTriangle;
        const std::size_t end = part.mFirstTriangle + part.mTriangleCount;
        while (t < end) {
            const std::uint32_t first = mesh.mTriangles[t][0];
            std::uint32_t last = first;
            while (t < end && mesh.mTriangles[t][0] == first) {
                last = std::max(last, mesh.mTriangles[t][2]);
                ++t;
            }
            Face face{.mColour = part.mColour,
                      .mCorners = {},
                      .mNormal = ToVector(mesh.mPoints[first].mNormal)};
            for (std::uint32_t p = first; p <= last; ++p) {
                face.mCorners.push_back(ToVector(mesh.mPoints[p].mPosition));
            }
            faces.push_back(face);
        }
    }
    return faces;
}

// The faces of `mesh` in the colour called `colour` with `corners` corners, or any number with 0.
std::vector<Face> FacesOf(const FacadeMesh& mesh, std::string_view colour,
                          std::size_t corners = 0) {
    std::vector<Face> faces;
    for (Face& face : FacesOf(mesh)) {
        if (face.mColour == ColourIndex(colour) &&
            (corners == 0 || face.mCorners.size() == corners)) {
            faces.push_back(std::move(face));
        }
    }
    return faces;
}

// The box around `faces`: the least and the most of each axis.
struct Box {
    Vector mLeast{1e9, 1e9, 1e9};
    Vector mMost{-1e9, -1e9, -1e9};
};

Box BoxOf(const std::vector<Face>& faces) {
    Box box;
    for (const Face& face : faces) {
        for (const Vector& corner : face.mCorners) {
            for (std::size_t axis = 0; axis < 3; ++axis) {
                box.mLeast[axis] = std::min(box.mLeast[axis], corner[axis]);
                box.mMost[axis] = std::max(box.mMost[axis], corner[axis]);
            }
        }
    }
    return box;
}

double DistanceBetween(const Vector& a, const Vector& b) {
    const double x = a[0] - b[0];
    const double y = a[1] - b[1];
    const double z = a[2] - b[2];
    return std::sqrt((x * x) + (y * y) + (z * z));
}

Vector Middle(const Face& face) {
    Vector sum{};
    for (const Vector& corner : face.mCorners) {
        for (std::size_t axis = 0; axis < 3; ++axis) {
            sum[axis] += corner[axis] / static_cast<double>(face.mCorners.size());
        }
    }
    return sum;
}

void ExpectNear(const Vector& actual, const Vector& expected, double tolerance = 1e-4) {
    for (std::size_t axis = 0; axis < 3; ++axis) {
        EXPECT_NEAR(actual[axis], expected[axis], tolerance) << "axis " << axis;
    }
}

// The window frames of `mesh`, white ones, by whether they look straight out: the frames in the
// front of a bay, and those in its sides.
std::pair<std::vector<Face>, std::vector<Face>> FramesOf(const FacadeMesh& mesh) {
    std::pair<std::vector<Face>, std::vector<Face>> frames;
    for (Face& face : FacesOf(mesh, "white_frame")) {
        (face.mNormal[2] > 0.999 ? frames.first : frames.second).push_back(std::move(face));
    }
    return frames;
}

// How many faces of `faces` begin at each height, in millimetres.
std::map<long, std::size_t> Rows(const std::vector<Face>& faces) {
    std::map<long, std::size_t> rows;
    for (const Face& face : faces) {
        ++rows[std::lround(BoxOf({face}).mLeast[1] * 1000.0)];
    }
    return rows;
}

// The corners of the bay of the ticket seen from above, east and south, from its left corner on
// the wall round to its right one, its outline grown by `byM`.
std::array<std::array<double, 2>, 4> TicketOutline(double byM) {
    // The left side runs from (4.55, 0) by 0.35 along for each metre out, grown by `byM` along its
    // normal (-1, 0.35) over `side`. The right one is its mirror image, about 6 m.
    const double side = std::sqrt((0.35 * 0.35) + 1.0);
    const auto leftAt = [&](double outM) {
        const double t = outM - (0.35 * byM / side);
        return 4.55 - (byM / side) + (0.35 * t);
    };
    const double frontM = 1.0 + byM;
    return {{{leftAt(0.0), 0.0},
             {leftAt(frontM), frontM},
             {12.0 - leftAt(frontM), frontM},
             {12.0 - leftAt(0.0), 0.0}}};
}

// Whether `face` has a corner within 0.1 mm of `point`.
bool HasCorner(const Face& face, const Vector& point) {
    return std::ranges::any_of(
        face.mCorners, [&](const Vector& corner) { return DistanceBetween(corner, point) < 1e-4; });
}

// ---- Seeing inside

// Whether the segment from `from` to `to` crosses the triangle `a`, `b`, `c`, and how far along
// it, as a share of its length.
std::optional<double> Crossing(const Vector& from, const Vector& to, const Vector& a,
                               const Vector& b, const Vector& c) {
    const auto minus = [](const Vector& p, const Vector& q) {
        return Vector{p[0] - q[0], p[1] - q[1], p[2] - q[2]};
    };
    const auto cross = [](const Vector& p, const Vector& q) {
        return Vector{(p[1] * q[2]) - (p[2] * q[1]), (p[2] * q[0]) - (p[0] * q[2]),
                      (p[0] * q[1]) - (p[1] * q[0])};
    };
    const auto dot = [](const Vector& p, const Vector& q) {
        return (p[0] * q[0]) + (p[1] * q[1]) + (p[2] * q[2]);
    };
    const Vector direction = minus(to, from);
    const Vector ab = minus(b, a);
    const Vector ac = minus(c, a);
    const Vector p = cross(direction, ac);
    const double determinant = dot(ab, p);
    if (std::fabs(determinant) < 1e-12) {
        return std::nullopt;
    }
    const Vector s = minus(from, a);
    const double u = dot(s, p) / determinant;
    const Vector q = cross(s, ab);
    const double v = dot(direction, q) / determinant;
    const double t = dot(ac, q) / determinant;
    if (u < 0.0 || v < 0.0 || u + v > 1.0 || t <= 0.0 || t >= 1.0) {
        return std::nullopt;
    }
    return t;
}

// Whether `viewpoint` sees an outer face of the bay first on its way to `inside`, among the faces
// of `shell`: the nearest face it crosses looks towards it.
bool SeesOuterFaceFirst(const std::vector<Face>& shell, const Vector& viewpoint,
                        const Vector& inside) {
    double nearest = 2.0;
    const Face* seen = nullptr;
    for (const Face& face : shell) {
        for (std::size_t i = 1; i + 1 < face.mCorners.size(); ++i) {
            const std::optional<double> t = Crossing(viewpoint, inside, face.mCorners[0],
                                                     face.mCorners[i], face.mCorners[i + 1]);
            if (t.has_value() && *t < nearest) {
                nearest = *t;
                seen = &face;
            }
        }
    }
    if (seen == nullptr) {
        return false;
    }
    const Vector direction = {inside[0] - viewpoint[0], inside[1] - viewpoint[1],
                              inside[2] - viewpoint[2]};
    return (direction[0] * seen->mNormal[0]) + (direction[1] * seen->mNormal[1]) +
               (direction[2] * seen->mNormal[2]) <
           0.0;
}

} // namespace

// ---- The bay of the ticket

TEST(Bay, StandsInTheMiddleOfTheWallWithItsWallsRoofFootAndNineWindows) {
    for (const LevelOfDetail detail : kLevels) {
        const FacadeMesh mesh = Made(kTicketRules, detail);
        const Box walls = BoxOf(FacesOf(mesh, "cream"));
        // 2.9 m wide and 1 m deep, in the middle of the wall.
        EXPECT_NEAR(walls.mLeast[0], 4.55, 1e-4);
        EXPECT_NEAR(walls.mMost[0], 7.45, 1e-4);
        EXPECT_NEAR(walls.mLeast[2], 0.0, 1e-4);
        EXPECT_NEAR(walls.mMost[2], 1.0, 1e-4);
        // Its walls reach from 4.8 to 14.8 m, its roof ends at 15.3 m and its foot at 4.4 m.
        EXPECT_NEAR(walls.mLeast[1], 4.8, 1e-3);
        EXPECT_NEAR(walls.mMost[1], 14.8, 1e-4);
        EXPECT_NEAR(BoxOf(FacesOf(mesh, "red")).mMost[1], 15.3, 1e-4);
        EXPECT_NEAR(BoxOf(FacesOf(mesh, "light_trim")).mLeast[1], 4.4, 1e-3);
        // 9 windows, 3 in each storey above the ground floor: those in the front 1.7 m wide,
        // those in the sides 0.82 m, inside their frames 0.07 m wide.
        const auto [front, sides] = FramesOf(mesh);
        EXPECT_EQ(front.size(), 3U);
        EXPECT_EQ(sides.size(), 6U);
        for (const Face& frame : front) {
            EXPECT_NEAR(DistanceBetween(frame.mCorners[0], frame.mCorners[1]) - 0.14, 1.7, 1e-4);
        }
        for (const Face& frame : sides) {
            EXPECT_NEAR(DistanceBetween(frame.mCorners[0], frame.mCorners[1]) - 0.14, 0.82, 1e-3);
        }
        std::vector<Face> all = front;
        all.insert(all.end(), sides.begin(), sides.end());
        const std::map<long, std::size_t> rows = Rows(all);
        // The frames begin 0.07 m below the sills, 0.75 m above the floors of 4.8, 8.3 and 11.8 m.
        EXPECT_EQ(rows, (std::map<long, std::size_t>{{5480, 3}, {8980, 3}, {12480, 3}}));
    }
}

TEST(Bay, GivesNothingInWallsAndRoofs) {
    EXPECT_TRUE(Made(kTicketRules, LevelOfDetail::WallsAndRoofs).mTriangles.empty());
}

TEST(Bay, IsTheSameWhenItIsTheWholeHeightOfTheWall) {
    for (const LevelOfDetail detail : kLevels) {
        const FacadeMesh above = Made(kTicketRules, detail);
        const FacadeMesh whole =
            Made("StreetWall = \"across { rest: Plain | 3: Bay | rest: Plain }\"", detail);
        ASSERT_FALSE(whole.mTriangles.empty());
        EXPECT_LT(Distance(whole, above), 0.001);
    }
}

TEST(Bay, LeavesOutTheWindowsOfAStoreyWhereTheyDoNotFit) {
    // Storeys of 3 m: the windows of the top storey would end at 13.65 m, above 0.15 m below the
    // end of the walls at 13.3 m.
    const Heights heights{.mStoreyM = 3.0};
    ASSERT_NEAR(heights.TopM(), 13.8, 1e-9);
    for (const LevelOfDetail detail : kLevels) {
        const auto [front, sides] = FramesOf(Made(kTicketRules, detail, heights));
        std::vector<Face> all = front;
        all.insert(all.end(), sides.begin(), sides.end());
        EXPECT_EQ(Rows(all), (std::map<long, std::size_t>{{5480, 3}, {8480, 3}}));
    }
}

TEST(Bay, LeavesOutAWindowThatOnlyJustDoesNotFit) {
    // With the eaves at 15.3 m the top windows end exactly 0.15 m below the walls; 1 mm lower,
    // they don't fit.
    const auto [front, sides] =
        FramesOf(Made(kTicketRules, LevelOfDetail::Full, {}, 12.0, EdgeSide::Street, 15.299));
    EXPECT_EQ(front.size(), 2U);
    EXPECT_EQ(sides.size(), 4U);
}

// The faces of the frames of the windows that AddBay makes in a piece from `leftM` to `rightM`
// and from `bottomM` to `topM` of the building of the ticket, at the street, in `full`; and
// whether it makes a bay at all.
std::pair<std::size_t, bool> FramesOfAddBay(double leftM, double rightM, double bottomM,
                                            double topM) {
    const std::array<double, 3> upperFloorsM = {4.8, 8.3, 11.8};
    const ShapeSettings settings{.mDetail = LevelOfDetail::Full,
                                 .mAtStreet = true,
                                 .mLook = TicketLook(),
                                 .mGroundFloorHeightM = 3.9};
    std::vector<FrameFace> faces;
    AddBay(ShapePiece{.mLeftM = leftM,
                      .mRightM = rightM,
                      .mBottomM = bottomM,
                      .mTopM = topM,
                      .mFloorM = bottomM,
                      .mStorey = 2},
           upperFloorsM, settings, CityGrammar::Detail::BayRoof::Pointed, faces);
    const auto frames = static_cast<std::size_t>(std::ranges::count_if(
        faces, [](const FrameFace& face) { return face.mColour == ColourIndex("white_frame"); }));
    return {frames, !faces.empty()};
}

TEST(Bay, AllowsForTheRoundingOfADoubleAtItsNarrowestWidthAndNoMore) {
    // kLimitRoundingM is 1e-6 m.
    EXPECT_TRUE(FramesOfAddBay(5.0, 6.6, 4.8, 15.3).second);
    EXPECT_TRUE(FramesOfAddBay(5.0, 6.6 - 0.5e-6, 4.8, 15.3).second);
    EXPECT_FALSE(FramesOfAddBay(5.0, 6.6 - 2e-6, 4.8, 15.3).second);
}

TEST(Bay, AllowsForTheRoundingOfADoubleWhereAWindowMeetsTheEndOfTheWallsAndNoMore) {
    // With the top at 15.3 m, the windows of the top storey end exactly 0.15 m below the walls.
    const std::size_t all = FramesOfAddBay(4.5, 7.5, 4.8, 15.3).first;
    ASSERT_GT(all, 0U);
    EXPECT_EQ(FramesOfAddBay(4.5, 7.5, 4.8, 15.3 - 0.5e-6).first, all);
    const std::size_t without = FramesOfAddBay(4.5, 7.5, 4.8, 15.3 - 2e-6).first;
    EXPECT_GT(without, 0U);
    EXPECT_LT(without, all);
}

TEST(Bay, AllowsForTheRoundingOfADoubleWhereAWindowMeetsTheStartOfTheWallsAndNoMore) {
    // The windows of the second storey begin at 4.8 + 0.75 = 5.55 m.
    const std::size_t all = FramesOfAddBay(4.5, 7.5, 5.55, 15.3).first;
    ASSERT_GT(all, 0U);
    EXPECT_EQ(FramesOfAddBay(4.5, 7.5, 5.55 + 0.5e-6, 15.3).first, all);
    const std::size_t without = FramesOfAddBay(4.5, 7.5, 5.55 + 2e-6, 15.3).first;
    EXPECT_GT(without, 0U);
    EXPECT_LT(without, all);
}

TEST(Bay, NeedsAPieceAtLeast1Point6MetresWideAboveTheGroundFloorOfABuildingWithStoreys) {
    const auto rules = [](std::string_view width) {
        return "StreetWall = \"up { 4.8: Plain | rest: Upper }\"\nUpper = \"across { rest: Plain "
               "| " +
               std::string(width) + ": Bay | rest: Plain }\"";
    };
    for (const LevelOfDetail detail : kLevels) {
        EXPECT_TRUE(Made(rules("1.5"), detail).mTriangles.empty());
        EXPECT_TRUE(Made(rules("1.59"), detail).mTriangles.empty());
        const FacadeMesh narrowest = Made(rules("1.6"), detail);
        const Box walls = BoxOf(FacesOf(narrowest, "cream"));
        EXPECT_NEAR(walls.mMost[0] - walls.mLeast[0], 1.6, 1e-3);
        EXPECT_EQ(FramesOf(narrowest).first.size(), 3U);
        // In the ground floor alone.
        EXPECT_TRUE(Made("StreetWall = \"up { 4.8: Ground | rest: Plain }\"\n"
                         "Ground = \"across { rest: Plain | 3: Bay | rest: Plain }\"",
                         detail)
                        .mTriangles.empty());
        // A building of one storey, with 2 m of wall above it.
        EXPECT_TRUE(Made("StreetWall = \"across { rest: Plain | 3: Bay | rest: Plain }\"", detail,
                         {.mStoreys = 1.0}, 12.0, EdgeSide::Street, 6.8)
                        .mTriangles.empty());
    }
}

TEST(Bay, LeavesOutABayWithoutAWindowInItsFront) {
    // Walls from 4.8 to 7.7 m: the window of the second storey would end at 7.65 m, above 7.55 m.
    EXPECT_TRUE(Made("StreetWall = \"up { 4.8: Plain | 3.4: Upper | rest: Plain }\"\n"
                     "Upper = \"across { rest: Plain | 3: Bay | rest: Plain }\"",
                     LevelOfDetail::Full)
                    .mTriangles.empty());
    EXPECT_FALSE(Made("StreetWall = \"up { 4.8: Plain | 3.5: Upper | rest: Plain }\"\n"
                      "Upper = \"across { rest: Plain | 3: Bay | rest: Plain }\"",
                      LevelOfDetail::Full)
                     .mTriangles.empty());
}

TEST(Bay, HasTheWindowsOfACourtyardAtACourtyard) {
    const std::string rules = std::string(kTicketRules) + "\nCourtyardWall = \"StreetWall\"";
    const FacadeMesh courtyard = Made(rules, LevelOfDetail::Simpler, {}, 12.0, EdgeSide::Other);
    EXPECT_TRUE(FacesOf(courtyard, "white_frame").empty());
    EXPECT_EQ(FacesOf(courtyard, "glass").size(), 9U);
    EXPECT_FALSE(FacesOf(courtyard, "cream").empty());
    const FacadeMesh street = Made(rules, LevelOfDetail::Simpler);
    EXPECT_EQ(FacesOf(street, "white_frame").size(), 9U);
    EXPECT_EQ(FacesOf(street, "glass").size(), 9U);
}

TEST(Bay, LeavesTheShapesBesideAboveAndBelowItAsTheyAreWithoutIt) {
    const std::string withBays = "StreetWall = \"up { 4.8: Ground | 7.2: Upper | rest: Top }\"\n"
                                 "Ground = \"across { repeat 3: Window }\"\n"
                                 "Upper = \"across { 3: Bay | rest: Middle | 3: Bay }\"\n"
                                 "Middle = \"across { repeat 3: Window }\"\n"
                                 "Top = \"across { repeat 3: ShutteredWindow }\"";
    std::string withoutBays = withBays;
    for (std::size_t at = withoutBays.find("Bay"); at != std::string::npos;
         at = withoutBays.find("Bay")) {
        withoutBays.replace(at, 3, "Plain");
    }
    for (const LevelOfDetail detail : kLevels) {
        const FacadeMesh with = Made(withBays, detail);
        const FacadeMesh without = Made(withoutBays, detail);
        // Two bays, each with a window in both sides in two storeys.
        EXPECT_EQ(FramesOf(with).second.size(), 2U * 4U);
        // Each part of the wall without bays begins the part of its colour with them.
        std::size_t checked = 0;
        for (const FacadePart& part : without.mParts) {
            const auto found = std::ranges::find(with.mParts, part.mColour, &FacadePart::mColour);
            ASSERT_NE(found, with.mParts.end());
            ASSERT_GE(found->mPointCount, part.mPointCount);
            for (std::size_t p = 0; p < part.mPointCount; ++p) {
                const auto& a = without.mPoints[part.mFirstPoint + p];
                const auto& b = with.mPoints[found->mFirstPoint + p];
                EXPECT_EQ(a.mPosition, b.mPosition);
                EXPECT_EQ(a.mNormal, b.mNormal);
            }
            for (std::size_t t = 0; t < part.mTriangleCount; ++t) {
                for (std::size_t k = 0; k < 3; ++k) {
                    EXPECT_EQ(without.mTriangles[part.mFirstTriangle + t][k] - part.mFirstPoint,
                              with.mTriangles[found->mFirstTriangle + t][k] - found->mFirstPoint);
                }
            }
            ++checked;
        }
        // Frames, glass, and in `full` shutters.
        EXPECT_GE(checked, 2U);
    }
}

// ---- Its parts

TEST(Bay, HasItsWallsInTheWallColour) {
    for (const LevelOfDetail detail : kLevels) {
        const std::vector<Face> walls = FacesOf(Made(kTicketRules, detail), "cream");
        ASSERT_EQ(walls.size(), 3U);
        const std::array<std::array<double, 2>, 4> corners = TicketOutline(0.0);
        for (std::size_t i = 0; i < 3; ++i) {
            const Box box = BoxOf({walls[i]});
            EXPECT_NEAR(box.mLeast[0], corners.at(i)[0], 1e-4);
            EXPECT_NEAR(box.mMost[0], corners.at(i + 1)[0], 1e-4);
            EXPECT_NEAR(box.mLeast[1], 4.8, 1e-3);
            EXPECT_NEAR(box.mMost[1], 14.8, 1e-4);
            // Each looks out, away from the bay.
            const double side = std::sqrt((0.35 * 0.35) + 1.0);
            const std::array<Vector, 3> normals = {Vector{-1.0 / side, 0.0, 0.35 / side},
                                                   Vector{0.0, 0.0, 1.0},
                                                   Vector{1.0 / side, 0.0, 0.35 / side}};
            ExpectNear(walls[i].mNormal, normals.at(i), 1e-6);
        }
    }
}

TEST(Bay, HasARoofOfThreeTrianglesThatMeetOnTheWallAtTheTopOfThePiece) {
    for (const LevelOfDetail detail : kLevels) {
        const std::vector<Face> roof = FacesOf(Made(kTicketRules, detail), "red");
        ASSERT_EQ(roof.size(), 3U);
        // From the walls, or in `full` from the outer edge of the upper strip, 0.12 m out.
        const std::array<std::array<double, 2>, 4> outline =
            TicketOutline(detail == LevelOfDetail::Full ? 0.12 : 0.0);
        for (std::size_t i = 0; i < 3; ++i) {
            ASSERT_EQ(roof[i].mCorners.size(), 3U);
            EXPECT_TRUE(HasCorner(roof[i], {6.0, 15.3, 0.0}));
            for (std::size_t k = 0; k < 2; ++k) {
                const auto& corner = outline.at(i + k);
                EXPECT_TRUE(HasCorner(roof[i], {corner[0], 14.8, corner[1]}))
                    << i << ": " << corner[0] << ", " << corner[1];
            }
            EXPECT_GT(roof[i].mNormal[1], 0.0);
        }
    }
}

TEST(Bay, HasAFootOfThreeTrianglesThatMeetOnTheWallBelowIt) {
    for (const LevelOfDetail detail : kLevels) {
        std::vector<Face> foot = FacesOf(Made(kTicketRules, detail), "light_trim", 3);
        ASSERT_EQ(foot.size(), 3U);
        // From the walls, or in `full` from the outer edge of the lower strip, 0.08 m out.
        const std::array<std::array<double, 2>, 4> outline =
            TicketOutline(detail == LevelOfDetail::Full ? 0.08 : 0.0);
        for (std::size_t i = 0; i < 3; ++i) {
            const auto tip = std::ranges::find_if(foot[i].mCorners, [](const Vector& corner) {
                return std::fabs(corner[1] - 4.4) < 1e-3;
            });
            ASSERT_NE(tip, foot[i].mCorners.end());
            ExpectNear(*tip, {6.0, 4.4, 0.0}, 1e-3);
            const Box box = BoxOf({foot[i]});
            EXPECT_NEAR(box.mLeast[0], std::min(outline.at(i)[0], 6.0), 1e-4);
            EXPECT_NEAR(box.mMost[0], std::max(outline.at(i + 1)[0], 6.0), 1e-4);
            EXPECT_NEAR(box.mMost[1], 4.8, 1e-3);
            EXPECT_NEAR(box.mMost[2], std::max(outline.at(i)[1], outline.at(i + 1)[1]), 1e-4);
            EXPECT_LT(foot[i].mNormal[1], 0.0);
        }
    }
}

TEST(Bay, HasTwoStripsRoundItsWallsOnlyInFull) {
    EXPECT_TRUE(FacesOf(Made(kTicketRules, LevelOfDetail::Simpler), "light_trim", 4).empty());
    const std::vector<Face> strips =
        FacesOf(Made(kTicketRules, LevelOfDetail::Full), "light_trim", 4);
    // Each strip has an outer face on each wall, and the upper one a bottom, the lower one a top.
    ASSERT_EQ(strips.size(), 12U);
    std::vector<Face> upper;
    std::vector<Face> lower;
    for (const Face& face : strips) {
        (Middle(face)[1] > 10.0 ? upper : lower).push_back(face);
    }
    ASSERT_EQ(upper.size(), 6U);
    ASSERT_EQ(lower.size(), 6U);
    const Box upperBox = BoxOf(upper);
    EXPECT_NEAR(upperBox.mLeast[1], 14.65, 1e-4);
    EXPECT_NEAR(upperBox.mMost[1], 14.8, 1e-4);
    EXPECT_NEAR(upperBox.mMost[2], 1.12, 1e-4);
    EXPECT_NEAR(upperBox.mLeast[0], TicketOutline(0.12)[0][0], 1e-4);
    EXPECT_NEAR(upperBox.mMost[0], TicketOutline(0.12)[3][0], 1e-4);
    const Box lowerBox = BoxOf(lower);
    EXPECT_NEAR(lowerBox.mLeast[1], 4.8, 1e-3);
    EXPECT_NEAR(lowerBox.mMost[1], 4.95, 1e-3);
    EXPECT_NEAR(lowerBox.mMost[2], 1.08, 1e-4);
    std::size_t bottoms = 0;
    for (const Face& face : upper) {
        bottoms += face.mNormal[1] < -0.999 ? 1U : 0U;
    }
    std::size_t tops = 0;
    for (const Face& face : lower) {
        tops += face.mNormal[1] > 0.999 ? 1U : 0U;
    }
    EXPECT_EQ(bottoms, 3U);
    EXPECT_EQ(tops, 3U);
}

TEST(Bay, HasItsWindowsInTheMiddleOfEachWallInFrontOfIt) {
    for (const LevelOfDetail detail : kLevels) {
        const FacadeMesh mesh = Made(kTicketRules, detail);
        const auto [front, sides] = FramesOf(mesh);
        ASSERT_EQ(front.size(), 3U);
        ASSERT_EQ(sides.size(), 6U);
        for (const Face& frame : front) {
            const Box box = BoxOf({frame});
            EXPECT_NEAR(box.mLeast[0], 6.0 - 0.85 - 0.07, 1e-4);
            EXPECT_NEAR(box.mMost[0], 6.0 + 0.85 + 0.07, 1e-4);
            EXPECT_NEAR(box.mMost[1] - box.mLeast[1], 2.1 + 0.14, 1e-4);
            EXPECT_NEAR(box.mLeast[2], 1.06, 1e-4);
        }
        const double side = std::sqrt((0.35 * 0.35) + 1.0);
        for (const Face& frame : sides) {
            const Vector middle = Middle(frame);
            const bool left = middle[0] < 6.0;
            // In the middle of its side, 0.06 m in front of it.
            const double alongM = left ? 4.55 + 0.175 : 7.45 - 0.175;
            const Vector out = {(left ? -1.0 : 1.0) / side, 0.0, 0.35 / side};
            EXPECT_NEAR(middle[0], alongM + (0.06 * out[0]), 1e-4);
            EXPECT_NEAR(middle[2], 0.5 + (0.06 * out[2]), 1e-4);
            ExpectNear(frame.mNormal, out, 1e-6);
        }
        // The panes, 0.09 m in front of their walls: in `full` two or four for each window.
        const std::vector<Face> glass = FacesOf(mesh, "glass");
        EXPECT_EQ(glass.size(), detail == LevelOfDetail::Full ? 9U * 4U : 9U);
        for (const Face& pane : glass) {
            if (pane.mNormal[2] > 0.999) {
                EXPECT_NEAR(BoxOf({pane}).mLeast[2], 1.09, 1e-4);
            }
        }
    }
}

// ---- As a whole

TEST(Bay, IsClosedButAtTheWallSoThatNobodyInFrontOfItLooksInside) {
    std::size_t checked = 0;
    for (const LevelOfDetail detail : kLevels) {
        const FacadeMesh mesh = Made(kTicketRules, detail);
        std::vector<Face> shell;
        for (const std::string_view colour : {"cream", "red", "light_trim"}) {
            const std::vector<Face> faces = FacesOf(mesh, colour);
            shell.insert(shell.end(), faces.begin(), faces.end());
        }
        // Points inside the bay, at odd places so that no ray meets an edge exactly.
        std::vector<Vector> insides;
        for (const double outM : {0.013, 0.37, 0.71, 0.987}) {
            // Inside the sides, which come in 0.35 m on 1 m out.
            const double halfM = 1.45 - (0.35 * outM) - 0.011;
            for (const double share : {-0.97, -0.43, 0.29, 0.93}) {
                for (const double upM : {4.817, 7.31, 11.93, 14.79}) {
                    insides.push_back({6.0 + (share * halfM), upM, outM});
                }
            }
        }
        // Under its roof and above its foot, and in `full` inside its strips, which the roof and
        // the foot begin at.
        for (const Vector& inside : {Vector{5.3, 14.9, 0.31}, Vector{6.7, 14.92, 0.2},
                                     Vector{6.2, 4.62, 0.27}, Vector{5.2, 4.75, 0.2}}) {
            insides.push_back(inside);
        }
        if (detail == LevelOfDetail::Full) {
            for (const Vector& inside : {Vector{6.03, 14.81, 1.05}, Vector{5.13, 14.71, 1.07},
                                         Vector{6.17, 4.85, 1.04}, Vector{7.01, 4.93, 1.03}}) {
                insides.push_back(inside);
            }
        }
        // Points in front of the wall, near it and far, beside the bay, above and below it.
        std::vector<Vector> viewpoints;
        for (const double eastM : {-20.3, 1.07, 4.03, 6.11, 7.93, 10.9, 31.7}) {
            for (const double upM : {0.31, 4.21, 9.7, 15.61, 40.3}) {
                for (const double southM : {0.07, 0.53, 1.9, 13.3, 60.1}) {
                    // Not inside the box round the bay, its roof and its foot.
                    const bool inBox =
                        eastM > 4.3 && eastM < 7.7 && upM > 4.3 && upM < 15.4 && southM < 1.2;
                    if (!inBox) {
                        viewpoints.push_back({eastM, upM, southM});
                    }
                }
            }
        }
        for (const Vector& viewpoint : viewpoints) {
            for (const Vector& inside : insides) {
                EXPECT_TRUE(SeesOuterFaceFirst(shell, viewpoint, inside))
                    << "from " << viewpoint[0] << ", " << viewpoint[1] << ", " << viewpoint[2]
                    << " to " << inside[0] << ", " << inside[1] << ", " << inside[2];
                ++checked;
            }
        }
    }
    // 7 x 5 x 5 viewpoints, but the 2 in the box, to 64 + 4 points inside, and 4 more in `full`.
    EXPECT_EQ(checked, (175U - 2U) * ((68U + 4U) + 68U));
}

TEST(Bay, GivesAWallAt45DegreesAndOneFarFromTheZeroPointTheMeshOfOneAlongTheGrid) {
    const ExampleWalls::Example example = ExampleWalls::TenementWithBays();
    const std::optional<RuleFile> file = ReadBuildings(example.mBuildings);
    ASSERT_TRUE(file.has_value());
    const FactValues facts = BuildingFacts(example.mHeights);
    const std::int64_t sideGu =
        std::llround(static_cast<double>(MetresToGu(example.mLengthM)) / std::sqrt(2.0));
    const double lengthM = CityGrammar::Detail::GuToMetres(sideGu) * std::sqrt(2.0);
    for (const LevelOfDetail detail : kLevels) {
        const auto made = [&](const FacadeWall& wall) {
            Result<FacadeMesh> mesh =
                ExampleWalls::FacadeOf(*file, wall, facts, example.mLook, detail);
            if (!mesh.has_value()) {
                ADD_FAILURE() << mesh.error().mMessage;
                return FacadeMesh{};
            }
            EXPECT_EQ(FacadeChecks::FaultOf(mesh.value()), "");
            return std::move(mesh).value();
        };
        const FacadeMesh along = made(WallAlongEast(lengthM, example.mEavesM));
        EXPECT_EQ(FacesOf(along, "red").size(), 6U);
        const FacadeWall slanted{.mStart = GridPoint{},
                                 .mEnd = GridPoint{.mEast = sideGu, .mNorth = sideGu},
                                 .mZero = GridPoint{},
                                 .mEavesM = example.mEavesM,
                                 .mSide = EdgeSide::Street};
        const double half = std::sqrt(0.5);
        EXPECT_LT(Distance(made(slanted), Turned(along, half, half, 0.0, 0.0)), 0.001);
        const GridPoint start{.mEast = MetresToGu(1500.0), .mNorth = MetresToGu(-900.0)};
        const FacadeWall far{
            .mStart = start,
            .mEnd = GridPoint{.mEast = start.mEast - MetresToGu(lengthM), .mNorth = start.mNorth},
            .mZero = GridPoint{},
            .mEavesM = example.mEavesM,
            .mSide = EdgeSide::Street};
        EXPECT_LT(Distance(made(far), Turned(along, -1.0, 0.0, 1500.0, -900.0)), 0.001);
    }
}

TEST(Bay, GivesAGoodMeshForManyPiecesAndBuildings) {
    // Made checks the mesh: triangles with an area, normals of unit length, facing their way. With
    // 1 m of wall above the top storey, a window fits into it.
    std::size_t bays = 0;
    for (const double widthM : {1.6, 1.9, 2.4, 2.9, 3.0, 4.5}) {
        for (const double storeyM : {2.6, 3.0, 3.5}) {
            for (const double storeys : {2.0, 3.0, 6.0}) {
                const Heights heights{.mStoreyM = storeyM, .mStoreys = storeys};
                for (const LevelOfDetail detail : kLevels) {
                    const FacadeMesh mesh =
                        Made("StreetWall = \"across { rest: Plain | " + std::to_string(widthM) +
                                 ": Bay | rest: Plain }\"",
                             detail, heights, 12.0, EdgeSide::Street, heights.TopM() + 1.0);
                    bays += FacesOf(mesh, "red").size() == 3 ? 1U : 0U;
                }
            }
        }
    }
    EXPECT_EQ(bays, 6U * 3U * 3U * 2U);
}

// ---- A flat bay

namespace {

// The rules of the ticket with a flat bay under a cornice 0.35 m high, at the eaves of 15.3 m.
constexpr std::string_view kUnderCornice =
    "StreetWall = \"up { 4.8: Plain | rest: Upper }\"\n"
    "Upper = \"across { rest: Columns | 3: BayColumn | rest: Columns }\"\n"
    "Columns = \"up { rest: Plain | 0.35: Cornice }\"\n"
    "BayColumn = \"up { rest: FlatBay | 0.35: Cornice }\"";

} // namespace

TEST(Bay, EndsAFlatBayAtTheTopOfItsPieceWithAFlatRoofThatLooksUp) {
    for (const LevelOfDetail detail : kLevels) {
        const FacadeMesh mesh = Made(kUnderCornice, detail);
        const Box walls = BoxOf(FacesOf(mesh, "cream"));
        EXPECT_NEAR(walls.mLeast[1], 4.8, 1e-3);
        EXPECT_NEAR(walls.mMost[1], 14.95, 1e-4);
        const std::vector<Face> roof = FacesOf(mesh, "red");
        ASSERT_EQ(roof.size(), 1U);
        ASSERT_EQ(roof[0].mCorners.size(), 4U);
        ExpectNear(roof[0].mNormal, {0.0, 1.0, 0.0}, 1e-6);
        // Over the walls, or in `full` over the upper strip, back to the wall.
        const std::array<std::array<double, 2>, 4> outline =
            TicketOutline(detail == LevelOfDetail::Full ? 0.12 : 0.0);
        for (const auto& corner : outline) {
            EXPECT_TRUE(HasCorner(roof[0], {corner[0], 14.95, corner[1]}))
                << corner[0] << ", " << corner[1];
        }
    }
}

TEST(Bay, KeepsTheWindowOfTheTopStoreyInAFlatBayUnderACorniceWhereAPointedOneLosesIt) {
    // The windows of the top storey end at 11.8 + 0.75 + 2.1 = 14.65 m. The walls of a flat bay end
    // at 14.95 m, under the cornice, and those of a pointed one 0.5 m lower, at 14.45 m.
    std::string pointed(kUnderCornice);
    pointed.replace(pointed.find("FlatBay"), 7, "Bay");
    for (const LevelOfDetail detail : kLevels) {
        const auto [flatFront, flatSides] = FramesOf(Made(kUnderCornice, detail));
        std::vector<Face> flat = flatFront;
        flat.insert(flat.end(), flatSides.begin(), flatSides.end());
        EXPECT_EQ(Rows(flat), (std::map<long, std::size_t>{{5480, 3}, {8980, 3}, {12480, 3}}));
        const auto [pointedFront, pointedSides] = FramesOf(Made(pointed, detail));
        EXPECT_EQ(pointedFront.size(), 2U);
        EXPECT_EQ(pointedSides.size(), 4U);
    }
}

TEST(Bay, LeavesTheCorniceAboveAFlatBayAsLongAsTheWall) {
    for (const LevelOfDetail detail : kLevels) {
        const FacadeMesh mesh = Made(kUnderCornice, detail);
        // The fronts of the cornice, 0.35 m in front of the wall from 14.95 m to 15.3 m.
        double lengthM = 0.0;
        for (const Face& face : FacesOf(mesh, "light_trim", 4)) {
            const Box box = BoxOf({face});
            if (face.mNormal[2] > 0.999 && std::fabs(box.mLeast[2] - 0.35) < 1e-4 &&
                std::fabs(box.mLeast[1] - 14.95) < 1e-4 && std::fabs(box.mMost[1] - 15.3) < 1e-4) {
                lengthM += box.mMost[0] - box.mLeast[0];
            }
        }
        EXPECT_NEAR(lengthM, 12.0, 1e-4);
    }
}

TEST(Bay, GivesAGoodMeshForManyFlatBays) {
    // Made checks the mesh: triangles with an area, normals of unit length, facing their way.
    std::size_t bays = 0;
    for (const double widthM : {1.6, 2.4, 2.9, 4.5}) {
        for (const double storeyM : {3.0, 3.5}) {
            for (const double storeys : {2.0, 3.0, 6.0}) {
                const Heights heights{.mStoreyM = storeyM, .mStoreys = storeys};
                for (const LevelOfDetail detail : kLevels) {
                    const FacadeMesh mesh =
                        Made("StreetWall = \"across { rest: Plain | " + std::to_string(widthM) +
                                 ": FlatBay | rest: Plain }\"",
                             detail, heights, 12.0, EdgeSide::Street, heights.TopM() + 0.5);
                    bays += FacesOf(mesh, "red").size() == 1 ? 1U : 0U;
                }
            }
        }
    }
    EXPECT_EQ(bays, 4U * 2U * 3U * 2U);
}

TEST(Bay, ClosesAFlatBayWithItsRoofSoThatNobodyInFrontOfItLooksInside) {
    std::size_t checked = 0;
    for (const LevelOfDetail detail : kLevels) {
        const FacadeMesh mesh = Made(
            "StreetWall = \"up { 4.8: Plain | rest: Upper }\"\nUpper = \"across { rest: Plain | 3: "
            "FlatBay | rest: Plain }\"",
            detail);
        std::vector<Face> shell;
        for (const std::string_view colour : {"cream", "red", "light_trim"}) {
            const std::vector<Face> faces = FacesOf(mesh, colour);
            shell.insert(shell.end(), faces.begin(), faces.end());
        }
        // Inside the walls, which end at 15.3 m, at odd places so that no ray meets an edge.
        std::vector<Vector> insides;
        for (const double outM : {0.013, 0.37, 0.987}) {
            const double halfM = 1.45 - (0.35 * outM) - 0.011;
            for (const double share : {-0.93, 0.29}) {
                for (const double upM : {5.31, 11.93, 15.29}) {
                    insides.push_back({6.0 + (share * halfM), upM, outM});
                }
            }
        }
        // Above it, in front of it and beside it, out of the box round it.
        for (const Vector& viewpoint :
             {Vector{6.11, 40.3, 0.53}, Vector{6.11, 40.3, 13.3}, Vector{1.07, 15.61, 1.9},
              Vector{10.9, 16.7, 0.07}, Vector{4.03, 9.7, 60.1}, Vector{31.7, 15.9, 0.53}}) {
            for (const Vector& inside : insides) {
                EXPECT_TRUE(SeesOuterFaceFirst(shell, viewpoint, inside))
                    << "from " << viewpoint[0] << ", " << viewpoint[1] << ", " << viewpoint[2]
                    << " to " << inside[0] << ", " << inside[1] << ", " << inside[2];
                ++checked;
            }
        }
    }
    EXPECT_EQ(checked, 2U * 6U * 18U);
}
