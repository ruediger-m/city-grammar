#include "Objects/SurroundingsObjects.hpp"

#include "Export/Glb.hpp"
#include "Export/SettlementGlb.hpp"
#include "Facades/Facade.hpp"
#include "Geometry/Grid.hpp"
#include "Geometry/Polygon.hpp"
#include "Ground/GroundMesh.hpp"
#include "Layout/Layout.hpp"
#include "Layout/StreetLand.hpp"
#include "Layout/Surroundings.hpp"
#include "Objects/GroundObjects.hpp"
#include "Plan/DrawLayout.hpp"
#include "Rules/Colours.hpp"
#include "fakes/FakeExecutors.hpp"
#include "unit/Export/GlbChecks.hpp"
#include "unit/Surroundings/SurroundingsLayouts.hpp"

#include <CityGrammar/Executor.hpp>
#include <CityGrammar/Plan.hpp>
#include <CityGrammar/Result.hpp>

#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <map>
#include <optional>
#include <set>
#include <span>
#include <string>
#include <utility>
#include <vector>

// The Surroundings of a Borough in 3D (#364): plain grey boxes on pale grey Blocks and streets,
// one object of the GLB file.

namespace {

using CityGrammar::ErrorCode;
using CityGrammar::Result;
using CityGrammar::Detail::BoxHighM;
using CityGrammar::Detail::ColourIndex;
using CityGrammar::Detail::FacadeMesh;
using CityGrammar::Detail::GlbScene;
using CityGrammar::Detail::GreyOf;
using CityGrammar::Detail::GridPoint;
using CityGrammar::Detail::GroundMesh;
using CityGrammar::Detail::GroundObjects;
using CityGrammar::Detail::Layout;
using CityGrammar::Detail::MakeBoxMesh;
using CityGrammar::Detail::MakeGroundObjects;
using CityGrammar::Detail::MakeSurroundingsObjects;
using CityGrammar::Detail::PalerGrey;
using CityGrammar::Detail::Ring;
using CityGrammar::Detail::Surroundings;
using CityGrammar::Testing::ShuffledExecutor;
using CityGrammar::Testing::StoppingExecutor;
using SurroundingsLayouts::At;
using SurroundingsLayouts::Rectangle;
using Position = std::array<float, 3>;

const Layout& TheBorough() {
    static const Layout sLayout = SurroundingsLayouts::Borough();
    return sLayout;
}

const Surroundings& TheSurroundings() {
    static const Surroundings sSurroundings = SurroundingsLayouts::AroundBorough();
    return sSurroundings;
}

CityGrammar::ThreadPool& Pool() {
    static CityGrammar::ThreadPool sPool(8);
    return sPool;
}

const GroundObjects& GroundWithSurroundings() {
    static const GroundObjects sObjects =
        MakeGroundObjects(TheBorough(), &Pool(), nullptr, nullptr, &TheSurroundings()).value();
    return sObjects;
}

std::size_t Grey(int number) {
    return ColourIndex("surroundings_" + std::to_string(number));
}

// How many sides of the triangles of `mesh` have no twin the other way round, by their positions;
// those that lie at the height `openUpM` are counted in `atHeight` instead.
std::size_t OpenSides(const GroundMesh& mesh, float openUpM, std::size_t& atHeight) {
    std::map<std::pair<Position, Position>, int> sides;
    for (const auto& triangle : mesh.mTriangles) {
        for (std::size_t i = 0; i < 3; ++i) {
            const Position from = mesh.mPoints[triangle[i]].mPosition;
            const Position to = mesh.mPoints[triangle[(i + 1) % 3]].mPosition;
            const auto twin = sides.find({to, from});
            if (twin != sides.end() && twin->second > 0) {
                --twin->second;
            } else {
                ++sides[{from, to}];
            }
        }
    }
    std::size_t open = 0;
    atHeight = 0;
    for (const auto& [side, count] : sides) {
        if (count == 0) {
            continue;
        }
        if (side.first[1] == openUpM && side.second[1] == openUpM) {
            atHeight += static_cast<std::size_t>(count);
        } else {
            open += static_cast<std::size_t>(count);
        }
    }
    return open;
}

// The part of `mesh` that point `index` belongs to, by its colour.
std::size_t ColourOfPoint(const FacadeMesh& mesh, std::size_t index) {
    for (const auto& part : mesh.mParts) {
        if (index >= part.mFirstPoint && index < part.mFirstPoint + part.mPointCount) {
            return part.mColour;
        }
    }
    ADD_FAILURE() << "point " << index << " is in no part";
    return 0;
}

bool SameMesh(const FacadeMesh& a, const FacadeMesh& b) {
    if (a.mParts.size() != b.mParts.size() || a.mPoints.size() != b.mPoints.size() ||
        a.mTriangles != b.mTriangles) {
        return false;
    }
    for (std::size_t i = 0; i < a.mParts.size(); ++i) {
        if (a.mParts[i].mColour != b.mParts[i].mColour ||
            a.mParts[i].mPointCount != b.mParts[i].mPointCount ||
            a.mParts[i].mTriangleCount != b.mParts[i].mTriangleCount) {
            return false;
        }
    }
    for (std::size_t i = 0; i < a.mPoints.size(); ++i) {
        if (a.mPoints[i].mPosition != b.mPoints[i].mPosition ||
            a.mPoints[i].mNormal != b.mPoints[i].mNormal) {
            return false;
        }
    }
    return true;
}

// The grid point under a position of the ground, in metres from `zero`.
GridPoint GridPointOf(const Position& position, const GridPoint& zero) {
    return {.mEast = zero.mEast + CityGrammar::Detail::MetresToGu(static_cast<double>(position[0])),
            .mNorth =
                zero.mNorth - CityGrammar::Detail::MetresToGu(static_cast<double>(position[2]))};
}

bool InsideAny(std::span<const Ring> rings, const GridPoint& point) {
    return std::ranges::any_of(rings, [&](const Ring& ring) {
        return CityGrammar::Detail::Locate(ring, point) == CityGrammar::Detail::RingSide::Inside;
    });
}

} // namespace

TEST(SurroundingsObjects, TakeFourGreysByStrength) {
    EXPECT_EQ(GreyOf(1.0), Grey(1));
    EXPECT_EQ(GreyOf(0.76), Grey(1));
    EXPECT_EQ(GreyOf(0.75), Grey(2));
    EXPECT_EQ(GreyOf(0.51), Grey(2));
    EXPECT_EQ(GreyOf(0.5), Grey(3));
    EXPECT_EQ(GreyOf(0.26), Grey(3));
    EXPECT_EQ(GreyOf(0.25), Grey(4));
    EXPECT_EQ(GreyOf(0.01), Grey(4));
    EXPECT_EQ(PalerGrey(Grey(1)), Grey(2));
    EXPECT_EQ(PalerGrey(Grey(2)), Grey(3));
    EXPECT_EQ(PalerGrey(Grey(3)), Grey(4));
    EXPECT_EQ(PalerGrey(Grey(4)), Grey(4));
    // They are the colours of the spec, at the end of the list, so no colour got another number.
    const auto colours = CityGrammar::Detail::Colours();
    EXPECT_EQ(Grey(1), colours.size() - 4);
    EXPECT_EQ(colours[Grey(1)].mRgb, CityGrammar::Detail::HexColour(0xc2bcb0));
    EXPECT_EQ(colours[Grey(2)].mRgb, CityGrammar::Detail::HexColour(0xccc7bc));
    EXPECT_EQ(colours[Grey(3)].mRgb, CityGrammar::Detail::HexColour(0xd5d2c8));
    EXPECT_EQ(colours[Grey(4)].mRgb, CityGrammar::Detail::HexColour(0xdfddd4));
    EXPECT_EQ(ColourIndex("trunk"), colours.size() - 5);
}

TEST(SurroundingsObjects, MakeBoxesClosedButForTheirBottom) {
    EXPECT_DOUBLE_EQ(BoxHighM(1), 6.2);
    EXPECT_DOUBLE_EQ(BoxHighM(4), (3.2 * 4.0) + 3.0);
    const GridPoint zero = At(100.0, -50.0);
    // A rectangle, one with a point in the middle of a side, and an L.
    const std::vector<Ring> outlines{
        Rectangle(110.0, -40.0, 124.0, -30.0),
        {At(110.0, -40.0), At(117.0, -40.0), At(124.0, -40.0), At(124.0, -30.0), At(110.0, -30.0)},
        {At(0.0, 0.0), At(20.0, 0.0), At(20.0, 8.0), At(8.0, 8.0), At(8.0, 20.0), At(0.0, 20.0)}};
    for (std::size_t i = 0; i < outlines.size(); ++i) {
        SCOPED_TRACE(i);
        const double highM = BoxHighM(3);
        const std::optional<GroundMesh> box = MakeBoxMesh(outlines[i], highM, zero);
        ASSERT_TRUE(box.has_value());
        std::size_t bottom = 0;
        EXPECT_EQ(OpenSides(*box, 0.0F, bottom), 0U);
        // The outline's sides without the point in the middle of a side.
        EXPECT_EQ(bottom, i == 2 ? 6U : 4U);
        float lowest = 1e9F;
        float highest = -1e9F;
        for (const auto& point : box->mPoints) {
            lowest = std::min(lowest, point.mPosition[1]);
            highest = std::max(highest, point.mPosition[1]);
        }
        EXPECT_EQ(lowest, 0.0F);
        EXPECT_EQ(highest, static_cast<float>(highM));
        // Each triangle turns the way its normal points, and that is out of the box: up for the
        // top, and away from the outline's inside for a wall.
        for (const auto& triangle : box->mTriangles) {
            const Position a = box->mPoints[triangle[0]].mPosition;
            const Position b = box->mPoints[triangle[1]].mPosition;
            const Position c = box->mPoints[triangle[2]].mPosition;
            const std::array<float, 3> u{b[0] - a[0], b[1] - a[1], b[2] - a[2]};
            const std::array<float, 3> v{c[0] - a[0], c[1] - a[1], c[2] - a[2]};
            const std::array<float, 3> cross{(u[1] * v[2]) - (u[2] * v[1]),
                                             (u[2] * v[0]) - (u[0] * v[2]),
                                             (u[0] * v[1]) - (u[1] * v[0])};
            const Position normal = box->mPoints[triangle[0]].mNormal;
            EXPECT_GT((cross[0] * normal[0]) + (cross[1] * normal[1]) + (cross[2] * normal[2]),
                      0.0F);
            if (normal[1] == 0.0F) {
                const Position middle{(a[0] + b[0] + c[0]) / 3.0F, 0.0F,
                                      (a[2] + b[2] + c[2]) / 3.0F};
                const GridPoint inside = GridPointOf(
                    {middle[0] - (normal[0] * 0.5F), 0.0F, middle[2] - (normal[2] * 0.5F)}, zero);
                EXPECT_EQ(CityGrammar::Detail::Locate(outlines[i], inside),
                          CityGrammar::Detail::RingSide::Inside);
            }
        }
    }
    EXPECT_FALSE(MakeBoxMesh({At(0.0, 0.0), At(5.0, 0.0), At(10.0, 0.0)}, 6.2, zero).has_value());
}

TEST(SurroundingsObjects, GiveEachBoxTheHeightAndTheGreyOfItsBuilding) {
    const GroundObjects& objects = GroundWithSurroundings();
    ASSERT_TRUE(objects.mSurroundings.has_value());
    const FacadeMesh& mesh = *objects.mSurroundings;
    const Surroundings& surroundings = TheSurroundings();
    const std::vector<double> strengths =
        CityGrammar::Detail::StrengthsOf(TheBorough(), surroundings).mStrengthOfEachBuilding;
    std::map<Position, std::size_t> pointAt;
    for (std::size_t i = 0; i < mesh.mPoints.size(); ++i) {
        pointAt.emplace(mesh.mPoints[i].mPosition, i);
    }
    std::set<std::size_t> greys;
    std::size_t checked = 0;
    for (std::size_t i = 0; i < surroundings.mBuildings.size(); ++i) {
        const auto& building = surroundings.mBuildings[i];
        const auto highM = static_cast<float>(BoxHighM(building.mStoreys));
        const GridPoint& corner = building.mOutline.front();
        const Position top{
            static_cast<float>(CityGrammar::Detail::GuToMetres(corner.mEast - objects.mZero.mEast)),
            highM,
            static_cast<float>(
                CityGrammar::Detail::GuToMetres(objects.mZero.mNorth - corner.mNorth))};
        const auto found = pointAt.find(top);
        if (strengths[i] == 0.0) {
            EXPECT_EQ(found, pointAt.end()) << i;
            continue;
        }
        ASSERT_NE(found, pointAt.end()) << i;
        EXPECT_EQ(ColourOfPoint(mesh, found->second), GreyOf(strengths[i])) << i;
        greys.insert(GreyOf(strengths[i]));
        ++checked;
    }
    EXPECT_GE(checked, 60U);
    EXPECT_EQ(greys.size(), 4U);
}

TEST(SurroundingsObjects, LieNeitherOverTheCutNorWhereTheGroundLiesAtTheSameHeight) {
    const Layout& layout = TheBorough();
    const GroundObjects& objects = GroundWithSurroundings();
    ASSERT_TRUE(objects.mSurroundings.has_value());
    const FacadeMesh& mesh = *objects.mSurroundings;
    const std::optional<CityGrammar::Detail::Rings> streetLand =
        CityGrammar::Detail::StreetLandOf(layout);
    ASSERT_TRUE(streetLand.has_value());
    std::vector<Ring> taken = *streetLand;
    taken.insert(taken.end(), layout.mRiver->mLand.begin(), layout.mRiver->mLand.end());
    taken.insert(taken.end(), layout.mRailway->mLand.begin(), layout.mRailway->mLand.end());
    for (const auto& district : layout.mDistricts) {
        taken.insert(taken.end(), district.mOutline.begin(), district.mOutline.end());
    }
    std::map<float, std::size_t> flatAt;
    std::set<std::size_t> streetGreys;
    for (std::size_t t = 0; t < mesh.mTriangles.size(); ++t) {
        const auto& triangle = mesh.mTriangles[t];
        const Position a = mesh.mPoints[triangle[0]].mPosition;
        const Position b = mesh.mPoints[triangle[1]].mPosition;
        const Position c = mesh.mPoints[triangle[2]].mPosition;
        if (a[1] != b[1] || a[1] != c[1] || mesh.mPoints[triangle[0]].mNormal[1] != 1.0F ||
            a[1] > 1.0F) {
            continue;
        }
        ++flatAt[a[1]];
        if (a[1] == static_cast<float>(CityGrammar::Detail::kStreetsUpM)) {
            streetGreys.insert(ColourOfPoint(mesh, triangle[0]));
        }
        const Position middle{(a[0] + b[0] + c[0]) / 3.0F, 0.0F, (a[2] + b[2] + c[2]) / 3.0F};
        EXPECT_FALSE(InsideAny(taken, GridPointOf(middle, objects.mZero))) << t;
    }
    // Only Blocks and streets lie flat, each on the height of the Layout's.
    EXPECT_EQ(flatAt.size(), 2U);
    EXPECT_GT(flatAt[static_cast<float>(CityGrammar::Detail::kBlocksUpM)], 40U);
    EXPECT_GT(flatAt[static_cast<float>(CityGrammar::Detail::kStreetsUpM)], 40U);
    // The streets take the greys one step paler than their strength, never the nearest.
    EXPECT_EQ(streetGreys, (std::set<std::size_t>{Grey(2), Grey(3), Grey(4)}));
}

TEST(SurroundingsObjects, PaleTheFieldsAndMakeThemReachAsFarAsThePlan) {
    const GroundObjects& objects = GroundWithSurroundings();
    const GroundObjects without = MakeGroundObjects(TheBorough(), &Pool(), nullptr).value();
    EXPECT_FALSE(without.mSurroundings.has_value());
    const auto extentOf = [](const FacadeMesh& mesh, std::size_t colour) {
        std::array<float, 4> extent{1e9F, 1e9F, -1e9F, -1e9F};
        for (const auto& part : mesh.mParts) {
            if (part.mColour != colour) {
                continue;
            }
            for (std::size_t i = part.mFirstPoint; i < part.mFirstPoint + part.mPointCount; ++i) {
                const Position& at = mesh.mPoints[i].mPosition;
                extent = {std::min(extent[0], at[0]), std::min(extent[1], -at[2]),
                          std::max(extent[2], at[0]), std::max(extent[3], -at[2])};
            }
        }
        return extent;
    };
    const std::array<float, 4> fields = extentOf(objects.mGround, Grey(4));
    const std::array<float, 4> before = extentOf(without.mGround, ColourIndex("field"));
    EXPECT_EQ(extentOf(objects.mGround, ColourIndex("field"))[0], 1e9F);
    const CityGrammar::PlanArea area =
        CityGrammar::Detail::DrawLayout(TheBorough(), nullptr, {.mScaleBar = false}, nullptr,
                                        &TheSurroundings())
            .mArea;
    EXPECT_LE(fields[0], static_cast<float>(area.mEast));
    EXPECT_LE(fields[1], static_cast<float>(area.mNorth));
    EXPECT_GE(fields[2], static_cast<float>(area.mEast + area.mWidthM));
    EXPECT_GE(fields[3], static_cast<float>(area.mNorth + area.mHeightM));
    EXPECT_LE(fields[0], before[0]);
    EXPECT_LE(fields[1], before[1]);
    EXPECT_GE(fields[2], before[2]);
    EXPECT_GE(fields[3], before[3]);
    EXPECT_LT(fields[0], before[0] - 50.0F);
}

TEST(SurroundingsObjects, AreOneObjectOfTheGlbFileWithAtMostFourMoreMaterials) {
    const GroundObjects& objects = GroundWithSurroundings();
    const GlbScene scene = CityGrammar::Detail::SettlementScene(TheBorough(), {}, objects, {});
    const GlbScene before = CityGrammar::Detail::SettlementScene(
        TheBorough(), {}, MakeGroundObjects(TheBorough(), &Pool(), nullptr).value(), {});
    std::vector<std::string> names;
    for (const auto& object : scene.mObjects) {
        if (object.mParent == std::optional<std::size_t>(0)) {
            names.push_back(object.mName);
        }
    }
    const auto ground = std::ranges::find(names, "ground_01");
    ASSERT_NE(ground, names.end());
    ASSERT_NE(ground + 1, names.end());
    EXPECT_EQ(*(ground + 1), "surroundings_01");
    EXPECT_EQ(std::ranges::count(names, "surroundings_01"), 1);
    EXPECT_EQ(scene.mObjects.size(), before.mObjects.size() + 1);
    const auto object = std::ranges::find(scene.mObjects, std::string("surroundings_01"),
                                          &CityGrammar::Detail::GlbObject::mName);
    ASSERT_TRUE(object->mMesh.has_value());
    const auto& glbMesh = scene.mMeshes.at(*object->mMesh);
    EXPECT_EQ(glbMesh.mName, "surroundings_01");
    std::set<std::string> materials;
    for (const auto& piece : glbMesh.mPieces) {
        materials.insert(scene.mMaterials.at(piece.mMaterial).mName);
    }
    EXPECT_EQ(materials, (std::set<std::string>{"surroundings_1_colour", "surroundings_2_colour",
                                                "surroundings_3_colour", "surroundings_4_colour"}));
    EXPECT_LE(scene.mMaterials.size(), before.mMaterials.size() + 4);
    EXPECT_GT(scene.mMaterials.size(), before.mMaterials.size());

    const CityGrammar::Result<std::vector<std::uint8_t>> bytes =
        CityGrammar::Detail::EncodeGlb(scene);
    ASSERT_TRUE(bytes.has_value());
    EXPECT_EQ(GlbChecks::Problems(*bytes), std::vector<std::string>{});
}

TEST(SurroundingsObjects, AreTheSameOnOneThreadAndOnMany) {
    const GroundObjects alone =
        MakeGroundObjects(TheBorough(), nullptr, nullptr, nullptr, &TheSurroundings()).value();
    ASSERT_TRUE(alone.mSurroundings.has_value());
    EXPECT_GT(alone.mSurroundings->mTriangles.size(), 1000U);
    ShuffledExecutor shuffled;
    for (CityGrammar::Executor* executor :
         std::array<CityGrammar::Executor*, 2>{&Pool(), &shuffled}) {
        const GroundObjects objects =
            MakeGroundObjects(TheBorough(), executor, nullptr, nullptr, &TheSurroundings()).value();
        ASSERT_TRUE(objects.mSurroundings.has_value());
        EXPECT_TRUE(SameMesh(*objects.mSurroundings, *alone.mSurroundings));
        EXPECT_TRUE(SameMesh(objects.mGround, alone.mGround));
    }
}

TEST(SurroundingsObjects, StopWhenTheFlagIsSet) {
    const std::atomic<bool> stop = true;
    const Result<GroundObjects> stopped =
        MakeGroundObjects(TheBorough(), nullptr, nullptr, &stop, &TheSurroundings());
    ASSERT_FALSE(stopped.has_value());
    EXPECT_EQ(stopped.error().mCode, ErrorCode::Stopped);

    // Stopped during their tasks, they give up after the batch they are in.
    std::atomic<bool> never = false;
    StoppingExecutor all(never, 1000000);
    const std::vector<Ring> without;
    static_cast<void>(MakeSurroundingsObjects(TheBorough(), TheSurroundings(), without,
                                              TheBorough().mCentre, &all, &never));
    ASSERT_GT(all.Tasks(), 100U);
    for (const std::size_t stopAt : {std::size_t{0}, std::size_t{5}, all.Tasks() / 2}) {
        SCOPED_TRACE(stopAt);
        std::atomic<bool> flag = false;
        StoppingExecutor executor(flag, stopAt);
        const Result<CityGrammar::Detail::SurroundingsObjects> made = MakeSurroundingsObjects(
            TheBorough(), TheSurroundings(), without, TheBorough().mCentre, &executor, &flag);
        ASSERT_FALSE(made.has_value());
        EXPECT_EQ(made.error().mCode, ErrorCode::Stopped);
        EXPECT_TRUE(flag.load());
    }
    // In the whole ground too.
    std::atomic<bool> flag = false;
    StoppingExecutor executor(flag, 5);
    const Result<GroundObjects> objects =
        MakeGroundObjects(TheBorough(), &executor, nullptr, &flag, &TheSurroundings());
    ASSERT_FALSE(objects.has_value());
    EXPECT_EQ(objects.error().mCode, ErrorCode::Stopped);
}
