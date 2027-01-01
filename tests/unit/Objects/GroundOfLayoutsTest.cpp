#include "Facades/Facade.hpp"
#include "Geometry/Clipper.hpp"
#include "Geometry/Grid.hpp"
#include "Geometry/Polygon.hpp"
#include "Layout/Layout.hpp"
#include "Objects/GroundObjects.hpp"
#include "Rules/RuleFile.hpp"
#include "Settlement/SettlementAccess.hpp"
#include "fakes/RecordingLogSink.hpp"
#include "unit/Ground/FlatAreaChecks.hpp"
#include "unit/Objects/GroundChecks.hpp"
#include "unit/Objects/GroundLayouts.hpp"
#include "unit/Objects/WholeDistricts.hpp"

#include <CityGrammar/Executor.hpp>
#include <CityGrammar/Result.hpp>
#include <CityGrammar/Settlement.hpp>

#include <gtest/gtest.h>

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <format>
#include <iostream>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

// The ground, the walls and the trees of whole Layouts (#237): the four Settlements of one
// Pre-industrial Phase with 5 seeds each, and bent nets 1 to 5 as Districts of `tenements` and of
// `apartments`. Each colour at each height shows what it should, flat areas of one height don't
// overlap, no area is left out, every tree is in its place, ground lies under every Main
// Building, and 1 and 8 threads give the same.

using CityGrammar::Detail::GridPoint;
using CityGrammar::Detail::GroundObjects;
using CityGrammar::Detail::Layout;
using CityGrammar::Detail::MakeGroundObjects;
using CityGrammar::Detail::Ring;
using CityGrammar::Detail::Rings;
using CityGrammar::Testing::RecordingLogSink;
using GroundChecks::GridTriangle;
using GroundChecks::Layer;

namespace {

// How far the area of a layer may differ from that of what it shows, as a share of it.
constexpr double kAreaShare = 0.001;
// How much two flat areas of one height may overlap, in square metres.
constexpr double kMostOverlapSquareM = 1.0;
// How far a tree may lie from its place, in metres.
constexpr double kTreePlaceM = 0.001;

// Checks everything the ticket asks of the ground of `layout`.
void CheckGround(const Layout& layout, CityGrammar::Executor& eight, CityGrammar::Executor& one) {
    RecordingLogSink sink;
    const GroundObjects objects = MakeGroundObjects(layout, &eight, &sink).value();
    // No area is left out, which a record would say.
    for (const auto& record : sink.Records()) {
        ADD_FAILURE() << record.mMessage;
    }
    EXPECT_EQ(objects.mZero, layout.mCentre);

    const GroundChecks::GroundLayers layers =
        GroundChecks::LayersOf(objects.mGround, objects.mZero);
    ASSERT_EQ(layers.mFault, "");
    const std::map<Layer, std::vector<Rings>> expected = GroundChecks::ExpectedLayers(layout);
    EXPECT_EQ(layers.mTriangles.size(), expected.size());
    std::map<std::int64_t, std::vector<GridTriangle>> byHeight;
    std::map<std::int64_t, std::vector<Rings>> areasByHeight;
    for (const auto& [layer, areas] : expected) {
        SCOPED_TRACE(std::format("{} at {} mm", layer.mColour, layer.mUpMm));
        const auto found = layers.mTriangles.find(layer);
        ASSERT_NE(found, layers.mTriangles.end());
        const double expectedSquareM = GroundChecks::SquareMetresOf(areas);
        EXPECT_NEAR(GroundChecks::SquareMetresOf(found->second), expectedSquareM,
                    kAreaShare * expectedSquareM);
        auto& atHeight = byHeight[layer.mUpMm];
        atHeight.insert(atHeight.end(), found->second.begin(), found->second.end());
        auto& areasAtHeight = areasByHeight[layer.mUpMm];
        areasAtHeight.insert(areasAtHeight.end(), areas.begin(), areas.end());
    }
    // No two flat areas of one height overlap by more than kMostOverlapSquareM. The triangles of
    // each layer have the area of what it shows, so they show each area once.
    for (const auto& [upMm, areas] : areasByHeight) {
        for (const double squareM : GroundChecks::PairOverlapsSquareMetres(areas)) {
            EXPECT_LE(squareM, kMostOverlapSquareM) << "at " << upMm << " mm";
        }
    }

    // Ground at 0 or above under every Main Building.
    std::vector<GridTriangle> notBelow;
    for (const auto& [upMm, triangles] : byHeight) {
        if (upMm >= 0) {
            notBelow.insert(notBelow.end(), triangles.begin(), triangles.end());
        }
    }
    const std::optional<Rings> ground = CityGrammar::Detail::Boolean(
        CityGrammar::Detail::BooleanOperation::Union, GroundChecks::RingsOf(notBelow), {});
    ASSERT_TRUE(ground.has_value());
    std::size_t mainBuildings = 0;
    Rings outlines;
    for (const auto& footprint : layout.mFootprints) {
        if (footprint.mPart == CityGrammar::Detail::BuildingPart::MainBuilding) {
            outlines.push_back(footprint.mOutline);
            ++mainBuildings;
        }
    }
    EXPECT_GT(mainBuildings, 0U);
    // What isn't covered may only be a strip along the edge of a flat area, as wide as its mesh
    // may move it, where its rings cross by rounding: its area at most that width times half its
    // perimeter.
    const std::optional<std::vector<Rings>> uncovered = GroundChecks::Uncovered(outlines, *ground);
    ASSERT_TRUE(uncovered.has_value());
    for (const Rings& piece : *uncovered) {
        double perimeterM = 0.0;
        for (const Ring& ring : piece) {
            perimeterM += GroundChecks::PerimeterM(ring);
        }
        EXPECT_LE(GroundChecks::SquareMetresOf(std::vector<Rings>{piece}),
                  CityGrammar::Detail::GuToMetres(FlatAreaChecks::kCrossingMarginGu) * perimeterM /
                      2.0)
            << "uncovered under a Main Building near (" << piece[0][0].mEast << ", "
            << piece[0][0].mNorth << ")";
    }

    // Every tree once, in its place.
    ASSERT_EQ(objects.mTrees.size(), layout.mTrees.size());
    for (std::size_t i = 0; i < layout.mTrees.size(); ++i) {
        const auto& tree = layout.mTrees[i];
        const auto& placed = objects.mTrees[i];
        const double eastM =
            CityGrammar::Detail::GuToMetres(tree.mPlace.mEast - layout.mCentre.mEast);
        const double northM =
            CityGrammar::Detail::GuToMetres(tree.mPlace.mNorth - layout.mCentre.mNorth);
        EXPECT_NEAR(placed.mPositionM[0], eastM, kTreePlaceM);
        EXPECT_EQ(placed.mPositionM[1], 0.0);
        EXPECT_NEAR(placed.mPositionM[2], -northM, kTreePlaceM);
        EXPECT_EQ(placed.mSize, CityGrammar::Detail::GuToMetres(tree.mCrownRadiusGu));
        EXPECT_EQ(placed.mModel, tree.mModel);
    }

    EXPECT_EQ(GroundChecks::WallFault(objects.mWalls, -CityGrammar::Detail::kWallDeepM), "");

    // One thread gives the same.
    const GroundObjects alone = MakeGroundObjects(layout, &one, nullptr).value();
    EXPECT_EQ(alone.mGround.mTriangles, objects.mGround.mTriangles);
    EXPECT_EQ(alone.mGround.mPoints.size(), objects.mGround.mPoints.size());
    bool samePoints = alone.mGround.mPoints.size() == objects.mGround.mPoints.size();
    for (std::size_t i = 0; samePoints && i < alone.mGround.mPoints.size(); ++i) {
        samePoints = alone.mGround.mPoints[i].mPosition == objects.mGround.mPoints[i].mPosition;
    }
    EXPECT_TRUE(samePoints);
    EXPECT_EQ(alone.mWalls.mTriangles, objects.mWalls.mTriangles);

    std::cout << std::format("{} ground triangles, {} wall triangles, {} trees\n",
                             objects.mGround.mTriangles.size(), objects.mWalls.mTriangles.size(),
                             objects.mTrees.size());
}

} // namespace

TEST(GroundOfLayouts, ShowsTheFourSettlementsWithFiveSeedsEach) {
    CityGrammar::ThreadPool eight(8);
    CityGrammar::ThreadPool one(1);
    std::size_t checked = 0;
    for (const GroundLayouts::SettlementCase& settlement : GroundLayouts::kSettlements) {
        for (std::uint64_t seed = 1; seed <= 5; ++seed) {
            SCOPED_TRACE(std::format("{} with seed {}", settlement.mName, seed));
            std::cout << std::format("{} with seed {}: ", settlement.mName, seed);
            CityGrammar::Result<CityGrammar::Settlement> made =
                GroundLayouts::MakeOne(settlement, seed, &eight);
            ASSERT_TRUE(made.has_value()) << made.error().mMessage;
            ASSERT_NO_FATAL_FAILURE(CheckGround(CityGrammar::Detail::LayoutOf(*made), eight, one));
            ++checked;
        }
    }
    EXPECT_EQ(checked, 20U);
}

TEST(GroundOfLayouts, ShowsNetsOneToFiveOfTenementsAndApartments) {
    CityGrammar::ThreadPool eight(8);
    CityGrammar::ThreadPool one(1);
    std::size_t checked = 0;
    for (const std::string_view kind : GroundLayouts::kNetKinds) {
        const std::optional<std::string_view> era = WholeDistricts::EraOf(kind);
        ASSERT_TRUE(era.has_value()) << kind;
        const std::optional<CityGrammar::Detail::RuleFile> file = WholeDistricts::ShippedFile(*era);
        ASSERT_TRUE(file.has_value()) << kind;
        for (std::uint64_t net = GroundLayouts::kFirstNet; net <= GroundLayouts::kLastNet; ++net) {
            SCOPED_TRACE(std::format("{} on net {}", kind, net));
            std::cout << std::format("{} on net {}: ", kind, net);
            const std::optional<Layout> layout = WholeDistricts::Built(kind, net, *file, &eight);
            ASSERT_TRUE(layout.has_value());
            ASSERT_NO_FATAL_FAILURE(CheckGround(*layout, eight, one));
            ++checked;
        }
    }
    EXPECT_EQ(checked, 10U);
}
