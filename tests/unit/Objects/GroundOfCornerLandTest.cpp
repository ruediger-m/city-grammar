#include "Basics/Hash.hpp"
#include "Facades/Facade.hpp"
#include "Geometry/Clipper.hpp"
#include "Layout/Layout.hpp"
#include "Layout/StreetLand.hpp"
#include "Objects/GroundObjects.hpp"
#include "fakes/RecordingLogSink.hpp"
#include "unit/Growth/LinesVillages.hpp"
#include "unit/Objects/CornerLandLayouts.hpp"
#include "unit/Objects/GroundChecks.hpp"
#include "unit/Objects/LinesChecks.hpp"
#include "unit/Objects/LinesLayouts.hpp"

#include <CityGrammar/Executor.hpp>
#include <CityGrammar/Log.hpp>

#include <gtest/gtest.h>

#include <algorithm>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <format>
#include <map>
#include <optional>
#include <string>
#include <vector>

// The Corner land in the ground in 3D (#327): the land of the streets there is that of the Plan,
// StreetLandOf, a small square has its own area in `square` at the height of the Blocks, a cut-off
// corner stays street, nothing lies twice at one height, also beside a river, and the ground of a
// Layout without Corner land stays as it was.

using CityGrammar::Detail::CornerLand;
using CityGrammar::Detail::CornerLandKind;
using CityGrammar::Detail::FacadeMesh;
using CityGrammar::Detail::GroundObjects;
using CityGrammar::Detail::kBlocksUpM;
using CityGrammar::Detail::kStreetsUpM;
using CityGrammar::Detail::Layout;
using CityGrammar::Detail::MakeGroundObjects;
using CityGrammar::Detail::Rings;
using CityGrammar::Testing::RecordingLogSink;
using GroundChecks::GridTriangle;
using GroundChecks::Layer;

namespace {

// How far the area of a layer may differ from that of what it shows, in square metres: the
// triangles lie on the grid, so only the sum of their areas in `double`s rounds.
constexpr double kAreaSquareM = 1e-6;

const Layer kStreet{.mColour = "street", .mUpMm = GroundChecks::MillimetresOf(kStreetsUpM)};
const Layer kSquare{.mColour = "square", .mUpMm = GroundChecks::MillimetresOf(kBlocksUpM)};

// The triangles of the ground by their layers, after LayersOf has found no fault.
std::map<Layer, std::vector<GridTriangle>> TrianglesOf(const GroundObjects& objects) {
    GroundChecks::GroundLayers layers = GroundChecks::LayersOf(objects.mGround, objects.mZero);
    EXPECT_EQ(layers.mFault, "");
    return std::move(layers.mTriangles);
}

// The land that `triangles` cover together.
Rings Covered(const std::vector<GridTriangle>& triangles) {
    return LinesChecks::Combined(CityGrammar::Detail::BooleanOperation::Union,
                                 GroundChecks::RingsOf(triangles), {});
}

// The area of `area` that `covering` leaves, in square metres.
double UncoveredSquareM(const Rings& area, const Rings& covering) {
    const std::optional<Rings> left = CityGrammar::Detail::Boolean(
        CityGrammar::Detail::BooleanOperation::Difference, area, covering);
    EXPECT_TRUE(left.has_value());
    return left.has_value() ? LinesChecks::SquareMetresOf(*left) : 0.0;
}

// The area of `area` that `covering` covers, in square metres.
double CoveredSquareM(const Rings& area, const Rings& covering) {
    const std::optional<Rings> shared = CityGrammar::Detail::Boolean(
        CityGrammar::Detail::BooleanOperation::Intersection, area, covering);
    EXPECT_TRUE(shared.has_value());
    return shared.has_value() ? LinesChecks::SquareMetresOf(*shared) : 0.0;
}

// The area of the small squares of `layout` together, in square metres.
double SmallSquaresSquareM(const Layout& layout) {
    double squareM = 0.0;
    for (const CornerLand& land : layout.mCornerLand) {
        if (land.mKind == CornerLandKind::SmallSquare) {
            squareM += LinesChecks::SquareMetresOf(land.mArea);
        }
    }
    return squareM;
}

// Checks that every point of the Corner land of `layout` lies under the land of the streets of
// `objects`, a small square also under `square` at the height of the Blocks and a cut-off corner
// under nothing there, and that the street and the squares have the areas of StreetLandOf and of
// the small squares.
void CheckCornerLand(const Layout& layout, const GroundObjects& objects) {
    const std::map<Layer, std::vector<GridTriangle>> layers = TrianglesOf(objects);
    ASSERT_TRUE(layers.contains(kStreet));
    ASSERT_TRUE(layers.contains(kSquare));
    const Rings streets = Covered(layers.at(kStreet));
    const Rings squares = Covered(layers.at(kSquare));
    std::vector<GridTriangle> atBlocks;
    for (const auto& [layer, triangles] : layers) {
        if (layer.mUpMm == kSquare.mUpMm) {
            atBlocks.insert(atBlocks.end(), triangles.begin(), triangles.end());
        }
    }
    const Rings blocks = Covered(atBlocks);
    std::size_t smallSquares = 0;
    std::size_t cutOff = 0;
    for (std::size_t i = 0; i < layout.mCornerLand.size(); ++i) {
        SCOPED_TRACE(std::format("Corner land {}", i));
        const CornerLand& land = layout.mCornerLand[i];
        EXPECT_EQ(UncoveredSquareM(land.mArea, streets), 0.0);
        if (land.mKind == CornerLandKind::SmallSquare) {
            EXPECT_EQ(UncoveredSquareM(land.mArea, squares), 0.0);
            ++smallSquares;
        } else {
            EXPECT_EQ(CoveredSquareM(land.mArea, blocks), 0.0);
            ++cutOff;
        }
    }
    EXPECT_GT(smallSquares, 0U);
    EXPECT_GT(cutOff, 0U);

    const std::optional<Rings> streetLand = CityGrammar::Detail::StreetLandOf(layout);
    ASSERT_TRUE(streetLand.has_value());
    EXPECT_NEAR(GroundChecks::SquareMetresOf(layers.at(kStreet)),
                LinesChecks::SquareMetresOf(*streetLand), kAreaSquareM);
    EXPECT_NEAR(GroundChecks::SquareMetresOf(layers.at(kSquare)), SmallSquaresSquareM(layout),
                kAreaSquareM);
}

// The overlap of the flat areas of the ground at each height, in square metres: their area each by
// itself less that of all of them together.
std::map<std::int64_t, double> OverlapsOf(const GroundObjects& objects) {
    std::map<std::int64_t, std::vector<GridTriangle>> byHeight;
    for (const auto& [layer, triangles] : TrianglesOf(objects)) {
        auto& atHeight = byHeight[layer.mUpMm];
        atHeight.insert(atHeight.end(), triangles.begin(), triangles.end());
    }
    std::map<std::int64_t, double> overlaps;
    for (const auto& [upMm, triangles] : byHeight) {
        overlaps[upMm] = GroundChecks::SquareMetresOf(triangles) -
                         LinesChecks::SquareMetresOf(Covered(triangles));
    }
    return overlaps;
}

// A hash of a mesh, every bit of its points, triangles and parts, the same on every system.
std::uint64_t HashOf(const FacadeMesh& mesh) {
    std::string text;
    for (const auto& point : mesh.mPoints) {
        for (const float value : point.mPosition) {
            text += std::format("{:x},", std::bit_cast<std::uint32_t>(value));
        }
        for (const float value : point.mNormal) {
            text += std::format("{:x},", std::bit_cast<std::uint32_t>(value));
        }
    }
    for (const auto& triangle : mesh.mTriangles) {
        text += std::format("{},{},{};", triangle[0], triangle[1], triangle[2]);
    }
    for (const auto& part : mesh.mParts) {
        text += std::format("{},{},{},{},{};", part.mColour, part.mFirstPoint, part.mPointCount,
                            part.mFirstTriangle, part.mTriangleCount);
    }
    return CityGrammar::Detail::HashText(text);
}

} // namespace

TEST(GroundOfCornerLand, LaysTheCornerLandUnderTheStreetAndASmallSquareInSquareOnTop) {
    const Layout layout = CornerLandLayouts::Pointed();
    ASSERT_EQ(
        std::ranges::count(layout.mCornerLand, CornerLandKind::SmallSquare, &CornerLand::mKind), 1);
    ASSERT_EQ(std::ranges::count(layout.mCornerLand, CornerLandKind::CutOff, &CornerLand::mKind),
              4);
    RecordingLogSink sink;
    const GroundObjects objects = MakeGroundObjects(layout, nullptr, &sink).value();
    EXPECT_TRUE(sink.Records().empty());
    ASSERT_NO_FATAL_FAILURE(CheckCornerLand(layout, objects));
    for (const auto& [upMm, squareM] : OverlapsOf(objects)) {
        EXPECT_NEAR(squareM, 0.0, kAreaSquareM) << "at " << upMm << " mm";
    }
}

TEST(GroundOfCornerLand, LaysTheCornerLandOfALayoutWithoutStreets) {
    Layout layout = CornerLandLayouts::Pointed();
    layout.mStreets.clear();
    ASSERT_FALSE(layout.mCornerLand.empty());
    RecordingLogSink sink;
    const GroundObjects objects = MakeGroundObjects(layout, nullptr, &sink).value();
    EXPECT_TRUE(sink.Records().empty());
    ASSERT_NO_FATAL_FAILURE(CheckCornerLand(layout, objects));
    // The land of the streets is the Corner land alone.
    double cornerSquareM = 0.0;
    for (const CornerLand& land : layout.mCornerLand) {
        cornerSquareM += LinesChecks::SquareMetresOf(land.mArea);
    }
    EXPECT_NEAR(GroundChecks::SquareMetresOf(TrianglesOf(objects).at(kStreet)), cornerSquareM,
                kAreaSquareM);
}

TEST(GroundOfCornerLand, LaysNothingTwiceAtOneHeightBesideARiver) {
    const Layout layout = CornerLandLayouts::PointedBesideRiver();
    // The river's land reaches over the small square and cut-off corners.
    ASSERT_TRUE(layout.mRiver.has_value());
    std::map<CornerLandKind, std::size_t> reached;
    for (const CornerLand& land : layout.mCornerLand) {
        if (CoveredSquareM(land.mArea, layout.mRiver->mLand) > 0.0) {
            ++reached[land.mKind];
        }
    }
    EXPECT_EQ(reached[CornerLandKind::SmallSquare], 1U);
    EXPECT_GT(reached[CornerLandKind::CutOff], 0U);
    RecordingLogSink sink;
    const GroundObjects objects = MakeGroundObjects(layout, nullptr, &sink).value();
    EXPECT_TRUE(sink.Records().empty());
    EXPECT_FALSE(objects.mRiver.mTriangles.empty());
    ASSERT_NO_FATAL_FAILURE(CheckCornerLand(layout, objects));
    // The Bank meets the land of the streets, Corner land included, and the Districts and Blocks
    // leave it out: no two flat areas of one height overlap, the land of the streets is all there
    // beside the cut, and nothing lies over the cut.
    LinesChecks::Measured measured;
    EXPECT_EQ(LinesChecks::FaultOf(layout, LinesChecks::WithoutLinesOf(layout), objects, measured),
              "");
    EXPECT_LE(measured.mOverlapSquareM, kAreaSquareM);
    // The slopes are cut in `double`s, which leaves slivers along the cut; the Corner land adds
    // nothing to them.
    Layout without = layout;
    without.mCornerLand.clear();
    LinesChecks::Measured withoutMeasured;
    EXPECT_EQ(LinesChecks::FaultOf(without, LinesChecks::WithoutLinesOf(without),
                                   MakeGroundObjects(without, nullptr, nullptr).value(),
                                   withoutMeasured),
              "");
    EXPECT_LE(measured.mUncoveredSquareM, withoutMeasured.mUncoveredSquareM);
    EXPECT_LE(measured.mOverCutSquareM, withoutMeasured.mOverCutSquareM);
}

TEST(GroundOfCornerLand, LeavesTheGroundOfALayoutWithoutCornerLandAsItWas) {
    // Pinned before the Corner land came into the ground: Debug and Release, on Linux and Windows,
    // give these. A Layout made by hand, its ground, and a village with a river and a
    // railway, its ground, river and railway.
    Layout pointed = CornerLandLayouts::Pointed();
    pointed.mCornerLand.clear();
    const GroundObjects hand = MakeGroundObjects(pointed, nullptr, nullptr).value();
    EXPECT_EQ(HashOf(hand.mGround), 0x978f295c0a4bcea7U)
        << std::format("{:#x}", HashOf(hand.mGround));

    const std::optional<Layout> village = LinesVillages::VillageWithLines(LinesLayouts::kVillage);
    ASSERT_TRUE(village.has_value());
    ASSERT_TRUE(village->mCornerLand.empty());
    CityGrammar::ThreadPool pool(4);
    const GroundObjects lines = MakeGroundObjects(*village, &pool, nullptr).value();
    EXPECT_EQ(HashOf(lines.mGround), 0xf2b43116cf43273dU)
        << std::format("{:#x}", HashOf(lines.mGround));
    EXPECT_EQ(HashOf(lines.mRiver), 0x2a63d66bc8297639U)
        << std::format("{:#x}", HashOf(lines.mRiver));
    EXPECT_EQ(HashOf(lines.mRailway), 0x5836279eff3cfca8U)
        << std::format("{:#x}", HashOf(lines.mRailway));
}

TEST(GroundOfCornerLand, GivesTheSameGroundOfCornerLandOnEverySystem) {
    // Debug and Release, on Linux and Windows, give these, on 1 thread and on 4: the ground of
    // the Layout with Corner land, and beside a river its ground and river.
    CityGrammar::ThreadPool pool(4);
    for (CityGrammar::Executor* executor : {static_cast<CityGrammar::Executor*>(nullptr),
                                            static_cast<CityGrammar::Executor*>(&pool)}) {
        SCOPED_TRACE(executor == nullptr ? "1 thread" : "4 threads");
        const GroundObjects pointed =
            MakeGroundObjects(CornerLandLayouts::Pointed(), executor, nullptr).value();
        EXPECT_EQ(HashOf(pointed.mGround), 0x3e4cc99f4b37f154U)
            << std::format("{:#x}", HashOf(pointed.mGround));
        const GroundObjects river =
            MakeGroundObjects(CornerLandLayouts::PointedBesideRiver(), executor, nullptr).value();
        EXPECT_EQ(HashOf(river.mGround), 0x69a87877c2f9c65bU)
            << std::format("{:#x}", HashOf(river.mGround));
        EXPECT_EQ(HashOf(river.mRiver), 0xb3fe8560431aeeafU)
            << std::format("{:#x}", HashOf(river.mRiver));
    }
}
