#include "Objects/Platforms.hpp"

#include "Facades/Facade.hpp"
#include "Facades/FaceMesh.hpp"
#include "Facades/Solids.hpp"
#include "Geometry/Grid.hpp"
#include "Layout/Layout.hpp"
#include "Layout/Passages.hpp"
#include "Objects/GroundObjects.hpp"
#include "Objects/LineBeside.hpp"
#include "Objects/LinesObjects.hpp"
#include "Rules/Colours.hpp"
#include "unit/Facades/ChurchChecks.hpp"
#include "unit/Facades/FacadeChecks.hpp"
#include "unit/Objects/LinesLayouts.hpp"

#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <format>
#include <limits>
#include <optional>
#include <string_view>
#include <utility>
#include <vector>

namespace {

using CityGrammar::Detail::ChurchBody;
using CityGrammar::Detail::ColourIndex;
using CityGrammar::Detail::FacadeMesh;
using CityGrammar::Detail::FacadePart;
using CityGrammar::Detail::GridPoint;
using CityGrammar::Detail::GroundObjects;
using CityGrammar::Detail::GuToMetres;
using CityGrammar::Detail::kEmbankmentHighM;
using CityGrammar::Detail::kPlatformFromM;
using CityGrammar::Detail::kPlatformHighM;
using CityGrammar::Detail::kPlatformLongM;
using CityGrammar::Detail::kPlatformToM;
using CityGrammar::Detail::Layout;
using CityGrammar::Detail::MakePlatforms;
using CityGrammar::Detail::Path;
using CityGrammar::Detail::Ring;
using CityGrammar::Detail::SolidFace;
using CityGrammar::Detail::SpacePoint;
using LinesLayouts::At;
using LinesLayouts::Rectangle;

// How far from where it should be a point of a platform may lie, in metres: its lines are rounded
// to the grid, whose units are 1/1024 m.
constexpr double kNearM = 0.002;

// A point on the ground, in metres east and north of the zero point.
struct Flat {
    double mEast = 0.0;
    double mNorth = 0.0;
};

std::vector<Flat> FlatOf(const Path& line) {
    std::vector<Flat> flat;
    for (const GridPoint& point : line) {
        flat.push_back({.mEast = GuToMetres(point.mEast), .mNorth = GuToMetres(point.mNorth)});
    }
    return flat;
}

// Where a point lies beside a line: how far along the line its nearest point is, and how far to
// the right of the line it lies, negative to its left, both in metres.
struct Beside {
    double mAlongM = 0.0;
    double mRightM = 0.0;
};

// Where `point` lies beside `line`, by its nearest point on the line, the first of equally near.
Beside BesideOf(const std::vector<Flat>& line, const Flat& point) {
    Beside best;
    double bestM = std::numeric_limits<double>::infinity();
    double alongM = 0.0;
    for (std::size_t i = 0; i + 1 < line.size(); ++i) {
        const double east = line[i + 1].mEast - line[i].mEast;
        const double north = line[i + 1].mNorth - line[i].mNorth;
        const double lengthM = std::sqrt((east * east) + (north * north));
        const double toEast = point.mEast - line[i].mEast;
        const double toNorth = point.mNorth - line[i].mNorth;
        const double share =
            std::clamp(((toEast * east) + (toNorth * north)) / (lengthM * lengthM), 0.0, 1.0);
        const double awayEast = toEast - (share * east);
        const double awayNorth = toNorth - (share * north);
        const double awayM = std::sqrt((awayEast * awayEast) + (awayNorth * awayNorth));
        if (awayM < bestM) {
            bestM = awayM;
            const double cross = (east * toNorth) - (north * toEast);
            best = {.mAlongM = alongM + (share * lengthM), .mRightM = cross > 0.0 ? -awayM : awayM};
        }
        alongM += lengthM;
    }
    return best;
}

// Whether `point` lies `awayM` from the line through a segment of `line`, to kNearM, beside the
// segment or at most 10 m beyond its ends: a point of a line beside it, whose corners are mitred,
// lies so from the lines of the two segments at its corner, and further from the corner itself on
// the outside of a turn.
bool BesideALine(const std::vector<Flat>& line, const Flat& point, double awayM) {
    constexpr double kBeyondM = 10.0;
    for (std::size_t i = 0; i + 1 < line.size(); ++i) {
        const double east = line[i + 1].mEast - line[i].mEast;
        const double north = line[i + 1].mNorth - line[i].mNorth;
        const double lengthM = std::sqrt((east * east) + (north * north));
        const double toEast = point.mEast - line[i].mEast;
        const double toNorth = point.mNorth - line[i].mNorth;
        const double alongM = ((toEast * east) + (toNorth * north)) / lengthM;
        const double acrossM = std::abs((east * toNorth) - (north * toEast)) / lengthM;
        if (alongM > -kBeyondM && alongM < lengthM + kBeyondM &&
            std::abs(acrossM - awayM) < kNearM) {
            return true;
        }
    }
    return false;
}

Flat GroundOf(const SpacePoint& point) {
    return {.mEast = point.mEast, .mNorth = point.mNorth};
}

// The two platforms of `mesh` along `line`: the faces whose middle lies to the left of the line,
// and those to its right, each a body, in metres east, north and up.
std::array<ChurchBody, 2> PlatformsOf(const FacadeMesh& mesh, const std::vector<Flat>& line) {
    std::array<ChurchBody, 2> platforms;
    for (SolidFace& face : ChurchChecks::BodyOfMesh(mesh).mFaces) {
        Flat middle;
        for (const SpacePoint& point : face.mPoints) {
            middle.mEast += point.mEast / 3.0;
            middle.mNorth += point.mNorth / 3.0;
        }
        platforms.at(BesideOf(line, middle).mRightM > 0.0 ? 1 : 0)
            .mFaces.push_back(std::move(face));
    }
    return platforms;
}

// Expects the platforms of `line`, whose middle should lie `middleM` along it, to keep their
// distance from it, to be kPlatformLongM long along it, as high as they should be on `baseM`, and
// closed but at their bottom.
void ExpectPlatforms(const Path& line, const GridPoint& nearest, double middleM, double baseM) {
    const FacadeMesh mesh = MakePlatforms(line, nearest, baseM, GridPoint{});
    EXPECT_EQ(FacadeChecks::FaultOf(mesh), "");
    ASSERT_EQ(mesh.mParts.size(), 1U);
    EXPECT_EQ(mesh.mParts[0].mColour, ColourIndex("concrete"));
    const std::vector<Flat> flat = FlatOf(line);
    const std::array<ChurchBody, 2> platforms = PlatformsOf(mesh, flat);
    for (std::size_t side = 0; side < 2; ++side) {
        SCOPED_TRACE(side == 0 ? "left" : "right");
        const ChurchBody& platform = platforms.at(side);
        ASSERT_FALSE(platform.mFaces.empty());
        EXPECT_EQ(ChurchChecks::ClosedFaultOf(platform), "");
        double fromM = std::numeric_limits<double>::infinity();
        double toM = -std::numeric_limits<double>::infinity();
        std::size_t inner = 0;
        std::size_t outer = 0;
        std::vector<Beside> atInnerEdge;
        std::vector<Beside> atOuterEdge;
        for (const SolidFace& face : platform.mFaces) {
            for (const SpacePoint& point : face.mPoints) {
                const Beside beside = BesideOf(flat, GroundOf(point));
                // Never nearer to the tracks than the inner edge.
                EXPECT_GT(std::abs(beside.mRightM), kPlatformFromM - kNearM)
                    << beside.mAlongM << " m along";
                const bool atInner = BesideALine(flat, GroundOf(point), kPlatformFromM);
                const bool atOuter = BesideALine(flat, GroundOf(point), kPlatformToM);
                EXPECT_TRUE(atInner || atOuter)
                    << std::abs(beside.mRightM) << " m from the middle, " << beside.mAlongM
                    << " m along";
                inner += atInner ? 1U : 0U;
                outer += atOuter ? 1U : 0U;
                (atInner ? atInnerEdge : atOuterEdge).push_back(beside);
                fromM = std::min(fromM, beside.mAlongM);
                toM = std::max(toM, beside.mAlongM);
                EXPECT_TRUE(std::abs(point.mUp - baseM) < 1e-6 ||
                            std::abs(point.mUp - (baseM + kPlatformHighM)) < 1e-6)
                    << point.mUp;
            }
        }
        EXPECT_GT(inner, 0U);
        EXPECT_GT(outer, 0U);
        EXPECT_NEAR(toM - fromM, kPlatformLongM, kNearM);
        // Straight ends at right angles to the line: both edges reach each end.
        for (const double endM : {fromM, toM}) {
            const auto atEnd = [endM](const Beside& beside) {
                return std::abs(beside.mAlongM - endM) < kNearM;
            };
            EXPECT_TRUE(std::ranges::any_of(atInnerEdge, atEnd)) << "inner edge, " << endM;
            EXPECT_TRUE(std::ranges::any_of(atOuterEdge, atEnd)) << "outer edge, " << endM;
        }
        EXPECT_NEAR((fromM + toM) / 2.0, middleM, kNearM);
    }
}

// A line from the west to the east that bends to the north-east at (0, 0), and again to the east.
Path Bent() {
    return {At(-300.0, 0.0), At(0.0, 0.0), At(30.0, 10.0), At(60.0, 30.0), At(400.0, 30.0)};
}

// How far along Bent() the point (0, 0) lies.
constexpr double kBendM = 300.0;

TEST(Platforms, KeepTheirDistanceAlongAStraightLine) {
    const Path line{At(-500.0, 20.0), At(500.0, 20.0)};
    ExpectPlatforms(line, At(12.5, -40.0), 512.5, 0.0);
    ExpectPlatforms(line, At(12.5, 80.0), 512.5, kEmbankmentHighM);
}

TEST(Platforms, KeepTheirDistanceAlongABentLine) {
    ExpectPlatforms(Bent(), At(0.0, 0.0), kBendM, 0.0);
    // 20 m on, nearer to the bend at (30, 10) than any other: it lies sqrt(1000) m along.
    const double secondM = kBendM + std::sqrt(1000.0);
    ExpectPlatforms(Bent(), At(30.0, 10.0), secondM, kEmbankmentHighM);
    // Turned the other way round.
    Path back = Bent();
    std::ranges::reverse(back);
    const double lengthM = kBendM + std::sqrt(1000.0) + std::sqrt(1300.0) + 340.0;
    ExpectPlatforms(back, At(0.0, 0.0), lengthM - kBendM, 0.0);
}

TEST(Platforms, EndAtRightAnglesBesideAPointOfTheLineNearTheirEnd) {
    // The point of the line at (99.98, 0) lies 2 cm inside the east end of the platforms, at 100 m:
    // it is left out, so the platforms reach straight from -40 m to 100 m, and end there at right
    // angles, instead of 2 cm short at the point that LineBeside would keep.
    const Path line{At(-500.0, 0.0), At(100.0 - 0.02, 0.0), At(500.0, 40.0)};
    const FacadeMesh mesh = MakePlatforms(line, At(30.0, -20.0), 0.0, GridPoint{});
    EXPECT_EQ(FacadeChecks::FaultOf(mesh), "");
    std::size_t west = 0;
    std::size_t east = 0;
    for (const auto& point : mesh.mPoints) {
        const double eastM = static_cast<double>(point.mPosition[0]);
        const bool atWest = std::abs(eastM + 40.0) < kNearM;
        const bool atEast = std::abs(eastM - 100.0) < kNearM;
        EXPECT_TRUE(atWest || atEast) << eastM;
        west += atWest ? 1U : 0U;
        east += atEast ? 1U : 0U;
    }
    EXPECT_GT(west, 0U);
    EXPECT_GT(east, 0U);
}

TEST(Platforms, KeepAPointOfTheLineMoreThanAShortEdgeFromTheirEnd) {
    // The point of the line at (99.94, 0) lies 6 cm inside the east end, more than kShortEdgeM: it
    // is kept, so the platforms turn there with the line and end at right angles to its second
    // segment, whose normal leans 0.76 m to the east 7.6 m from the line.
    static_assert(CityGrammar::Detail::kShortEdgeM < 0.06);
    const Path line{At(-500.0, 0.0), At(100.0 - 0.06, 0.0), At(500.0, 40.0)};
    const FacadeMesh mesh = MakePlatforms(line, At(30.0, -20.0), 0.0, GridPoint{});
    EXPECT_EQ(FacadeChecks::FaultOf(mesh), "");
    std::size_t beyond = 0;
    for (const auto& point : mesh.mPoints) {
        beyond += static_cast<double>(point.mPosition[0]) > 100.0 + 0.5 ? 1U : 0U;
    }
    EXPECT_GT(beyond, 0U);
}

TEST(Platforms, AreShorterAtTheEndOfTheLine) {
    const Path line{At(0.0, 0.0), At(100.0, 0.0)};
    const FacadeMesh mesh = MakePlatforms(line, At(20.0, 5.0), 0.0, GridPoint{});
    double westM = 1e9;
    double eastM = -1e9;
    for (const auto& point : mesh.mPoints) {
        westM = std::min(westM, static_cast<double>(point.mPosition[0]));
        eastM = std::max(eastM, static_cast<double>(point.mPosition[0]));
    }
    EXPECT_NEAR(westM, 0.0, kNearM);
    EXPECT_NEAR(eastM, 90.0, kNearM);
}

// The distance from `point` to the triangle `a`, `b`, `c`, seen from above: 0 inside it.
double DistanceToTriangle(const Flat& point, const std::array<Flat, 3>& corners) {
    const auto cross = [](const Flat& from, const Flat& to, const Flat& p) {
        return ((to.mEast - from.mEast) * (p.mNorth - from.mNorth)) -
               ((to.mNorth - from.mNorth) * (p.mEast - from.mEast));
    };
    const double ab = cross(corners[0], corners[1], point);
    const double bc = cross(corners[1], corners[2], point);
    const double ca = cross(corners[2], corners[0], point);
    if ((ab >= 0.0 && bc >= 0.0 && ca >= 0.0) || (ab <= 0.0 && bc <= 0.0 && ca <= 0.0)) {
        return 0.0;
    }
    double nearestM = std::numeric_limits<double>::infinity();
    for (std::size_t k = 0; k < 3; ++k) {
        const Flat& from = corners.at(k);
        const Flat& to = corners.at((k + 1) % 3);
        const double east = to.mEast - from.mEast;
        const double north = to.mNorth - from.mNorth;
        const double squared = (east * east) + (north * north);
        const double share = squared > 0.0 ? std::clamp((((point.mEast - from.mEast) * east) +
                                                         ((point.mNorth - from.mNorth) * north)) /
                                                            squared,
                                                        0.0, 1.0)
                                           : 0.0;
        const double awayEast = point.mEast - (from.mEast + (share * east));
        const double awayNorth = point.mNorth - (from.mNorth + (share * north));
        nearestM = std::min(nearestM, std::sqrt((awayEast * awayEast) + (awayNorth * awayNorth)));
    }
    return nearestM;
}

// The triangles of the part of `colour` of `mesh`, or of all of it, on the ground.
std::vector<std::array<Flat, 3>> GroundTrianglesOf(const FacadeMesh& mesh,
                                                   std::optional<std::size_t> colour) {
    std::vector<std::array<Flat, 3>> triangles;
    for (const FacadePart& part : mesh.mParts) {
        if (colour.has_value() && part.mColour != *colour) {
            continue;
        }
        for (std::size_t t = part.mFirstTriangle; t < part.mFirstTriangle + part.mTriangleCount;
             ++t) {
            std::array<Flat, 3> corners{};
            for (std::size_t k = 0; k < 3; ++k) {
                const auto& position = mesh.mPoints[mesh.mTriangles[t].at(k)].mPosition;
                corners.at(k) = {.mEast = static_cast<double>(position[0]),
                                 .mNorth = -static_cast<double>(position[2])};
            }
            triangles.push_back(corners);
        }
    }
    return triangles;
}

TEST(Platforms, DoNotTouchTheRailsOnTheGroundOrOnAnEmbankment) {
    // The rails' outer edges lie 3.02 m from the middle of the railway, the platforms' inner edges
    // 4.1 m.
    constexpr double kGapM = 1.0;
    for (const std::string_view rank : {LinesLayouts::kVillage, LinesLayouts::kBigCity}) {
        SCOPED_TRACE(rank);
        Layout layout =
            LinesLayouts::Empty(rank, {LinesLayouts::Rectangle(-100.0, -100.0, 100.0, 100.0)});
        const Path line{At(-4600.0, 200.0), At(0.0, 200.0), At(4600.0, 1120.0)};
        LinesLayouts::AddRailway(layout, line);
        const bool embankment = CityGrammar::Detail::LookOfLines(layout).mEmbankment;
        EXPECT_EQ(embankment, rank == LinesLayouts::kBigCity);
        const GroundObjects objects =
            CityGrammar::Detail::MakeGroundObjects(layout, nullptr, nullptr).value();
        const FacadeMesh platforms =
            MakePlatforms(line, At(0.0, 200.0), embankment ? kEmbankmentHighM : 0.0, GridPoint{});
        const std::vector<std::array<Flat, 3>> rails =
            GroundTrianglesOf(objects.mRailway, ColourIndex("dark_frame"));
        const std::vector<std::array<Flat, 3>> platformTriangles =
            GroundTrianglesOf(platforms, std::nullopt);
        // Two triangles apart are nearest at a corner of one of them, so each corner of either is
        // measured against each triangle of the other.
        std::size_t near = 0;
        for (const auto& platform : platformTriangles) {
            for (const auto& rail : rails) {
                for (std::size_t k = 0; k < 3; ++k) {
                    const double railAwayM = DistanceToTriangle(rail.at(k), platform);
                    const double platformAwayM = DistanceToTriangle(platform.at(k), rail);
                    ASSERT_GT(railAwayM, kGapM) << rail.at(k).mEast << ", " << rail.at(k).mNorth;
                    ASSERT_GT(platformAwayM, kGapM)
                        << platform.at(k).mEast << ", " << platform.at(k).mNorth;
                    near += std::min(railAwayM, platformAwayM) < 2.0 ? 1U : 0U;
                }
            }
        }
        // The rails run beside the platforms all along them.
        EXPECT_GT(near, 0U);
        EXPECT_GT(std::ranges::count_if(rails,
                                        [](const std::array<Flat, 3>& rail) {
                                            return std::abs(rail[0].mEast) < kPlatformLongM / 2.0;
                                        }),
                  0);
    }
}

TEST(Platforms, EndWhereTheLandTheyMayLieInEndsAndAreClosedThere) {
    // As the edge of the fields cuts them off: only the land east of 0 m is theirs, so they reach
    // from 0 m to 70 m, and walls close them where they are cut.
    const Path line{At(-300.0, 0.0), At(300.0, 0.0)};
    const std::vector<Ring> within{Rectangle(0.0, -50.0, 200.0, 50.0)};
    const FacadeMesh mesh = CityGrammar::Detail::MeshOf(CityGrammar::Detail::PlatformFaces(
        line, At(0.0, 20.0), 0.0, GridPoint{}, {.mWithin = within}));
    EXPECT_EQ(FacadeChecks::FaultOf(mesh), "");
    for (const ChurchBody& platform : PlatformsOf(mesh, FlatOf(line))) {
        ASSERT_FALSE(platform.mFaces.empty());
        EXPECT_EQ(ChurchChecks::ClosedFaultOf(platform), "");
    }
    double westM = std::numeric_limits<double>::infinity();
    double eastM = -std::numeric_limits<double>::infinity();
    for (const auto& point : mesh.mPoints) {
        westM = std::min(westM, static_cast<double>(point.mPosition[0]));
        eastM = std::max(eastM, static_cast<double>(point.mPosition[0]));
    }
    EXPECT_NEAR(westM, 0.0, kNearM);
    EXPECT_NEAR(eastM, kPlatformLongM / 2.0, kNearM);
}

// The top of the embankment of a straight line from -300 m to 300 m with a point at `pointM` east,
// for platforms from -70 m to 70 m: widening from -80 m, as wide as along the platforms from
// -70 m to 70 m, and narrowing again up to 80 m.
CityGrammar::Detail::EmbankmentTop TopWithPointAt(double pointM) {
    const Path line{At(-300.0, 0.0), At(pointM, 0.0), At(300.0, 0.0)};
    const GridPoint nearest = At(0.0, 20.0);
    return CityGrammar::Detail::EmbankmentTopOf(line, &nearest);
}

TEST(Platforms, TheTopOfTheEmbankmentIsWiderAlongThemAndNarrowsBeyondTheirEnds) {
    const CityGrammar::Detail::EmbankmentTop top = TopWithPointAt(0.0);
    // The line, with a point where each of the four pieces begins or ends.
    ASSERT_EQ(top.mLine.size(), 7U);
    constexpr double kNarrowM = CityGrammar::Detail::kEmbankmentTopWideM / 2.0;
    constexpr double kWideM = CityGrammar::Detail::kTopAtPlatformsWideM / 2.0;
    const std::array<std::pair<double, double>, 7> expected{{{-300.0, kNarrowM},
                                                             {-80.0, kNarrowM},
                                                             {-70.0, kWideM},
                                                             {0.0, kWideM},
                                                             {70.0, kWideM},
                                                             {80.0, kNarrowM},
                                                             {300.0, kNarrowM}}};
    for (std::size_t i = 0; i < expected.size(); ++i) {
        const auto [eastM, halfM] = expected.at(i);
        SCOPED_TRACE(eastM);
        EXPECT_NEAR(GuToMetres(top.mLine[i].mEast), eastM, kNearM);
        EXPECT_NEAR(GuToMetres(top.mLine[i].mNorth), 0.0, kNearM);
        // The line runs east, so its left edge lies to the north.
        EXPECT_NEAR(GuToMetres(top.mLeft[i].mNorth), halfM, kNearM);
        EXPECT_NEAR(GuToMetres(top.mRight[i].mNorth), -halfM, kNearM);
        EXPECT_NEAR(GuToMetres(top.mLeft[i].mEast), eastM, kNearM);
    }
}

TEST(Platforms, TheTopOfTheEmbankmentAddsNoPointWithinAShortEdgeOfOneOfTheLine) {
    static_assert(CityGrammar::Detail::kShortEdgeM > 0.04 &&
                  CityGrammar::Detail::kShortEdgeM < 0.06);
    // A point of the line 4 cm inside the east end of the platforms, at 70 m, is where the top
    // stops being as wide: no point is added at 70 m.
    const CityGrammar::Detail::EmbankmentTop near = TopWithPointAt(70.0 - 0.04);
    EXPECT_EQ(near.mLine.size(), 6U);
    EXPECT_EQ(std::ranges::find(near.mLine, At(70.0, 0.0)), near.mLine.end());
    // 6 cm inside, one is.
    const CityGrammar::Detail::EmbankmentTop far = TopWithPointAt(70.0 - 0.06);
    EXPECT_EQ(far.mLine.size(), 7U);
    EXPECT_NE(std::ranges::find(far.mLine, At(70.0, 0.0)), far.mLine.end());
}

TEST(Platforms, AreTheSameOnEverySystem) {
    // Pinned on Linux, again when the platforms became a sheet that can be cut (#384); Debug and
    // Release, and Windows, must give the same. Positions count to a millimetre, because meshes
    // only have to match to about that on every system (ADR 0001).
    const std::uint64_t hash =
        FacadeChecks::HashToMillimetre(MakePlatforms(Bent(), At(10.0, 3.0), 0.0, At(5.0, 5.0)));
    EXPECT_EQ(hash, 0x9b4ed61e77f6b848U) << std::format("{:#x}", hash);
}

} // namespace
