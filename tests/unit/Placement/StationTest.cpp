#include "Placement/Station.hpp"

#include "Geometry/Clipper.hpp"
#include "Geometry/Grid.hpp"
#include "Geometry/Polygon.hpp"
#include "Ground/Trees.hpp"
#include "Growth/Directions.hpp"
#include "Growth/RiverAndRailway.hpp"
#include "Growth/StationPlace.hpp"
#include "Layout/Layout.hpp"
#include "Layout/LayoutCheck.hpp"
#include "Layout/LayoutHash.hpp"
#include "Layout/Passages.hpp"
#include "Layout/WhatIsHere.hpp"
#include "Objects/Platforms.hpp"
#include "Placement/PlantTrees.hpp"
#include "Placement/TreePlanter.hpp"
#include "Plan/DrawLayout.hpp"
#include "Plan/Legend.hpp"
#include "Plan/Platforms.hpp"
#include "Rules/Facts.hpp"
#include "Rules/RuleFile.hpp"
#include "unit/Layout/EraNets.hpp"

#include <CityGrammar/Colour.hpp>
#include <CityGrammar/Plan.hpp>
#include <CityGrammar/Result.hpp>

#include <gtest/gtest.h>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <format>
#include <fstream>
#include <ios>
#include <optional>
#include <span>
#include <string>
#include <utility>
#include <vector>

// The station in the Layout and on the Plan (#363): its square, its building, its trees and greens,
// what CheckLayout, CheckOlderPhasesKept and HashLayout make of it, and its platforms. The Layouts
// are made by hand: a railway, one District that reaches to it, the street along the front of the
// square, and PlaceStation.

using CityGrammar::Plan;
using CityGrammar::PlanLayer;
using CityGrammar::Result;
using CityGrammar::Rgb8;
using CityGrammar::Shape;
using CityGrammar::ShapeKind;
using CityGrammar::Detail::AmenityKind;
using CityGrammar::Detail::Boolean;
using CityGrammar::Detail::BooleanAreas;
using CityGrammar::Detail::BooleanOperation;
using CityGrammar::Detail::BuildingPart;
using CityGrammar::Detail::ElementIndex;
using CityGrammar::Detail::Footprint;
using CityGrammar::Detail::GridPoint;
using CityGrammar::Detail::GuToMetres;
using CityGrammar::Detail::kPlatformFromM;
using CityGrammar::Detail::kPlatformToM;
using CityGrammar::Detail::Layout;
using CityGrammar::Detail::LayoutElement;
using CityGrammar::Detail::LayoutMistake;
using CityGrammar::Detail::Line;
using CityGrammar::Detail::LineKind;
using CityGrammar::Detail::Locate;
using CityGrammar::Detail::MetresToGu;
using CityGrammar::Detail::OffsetJoin;
using CityGrammar::Detail::OpenLand;
using CityGrammar::Detail::OpenLandKind;
using CityGrammar::Detail::Path;
using CityGrammar::Detail::PathCap;
using CityGrammar::Detail::PlanStyle;
using CityGrammar::Detail::RailwayValues;
using CityGrammar::Detail::Ring;
using CityGrammar::Detail::Rings;
using CityGrammar::Detail::RingSide;
using CityGrammar::Detail::RiverAndRailway;
using CityGrammar::Detail::RoofType;
using CityGrammar::Detail::StationInput;
using CityGrammar::Detail::StationPlace;
using CityGrammar::Detail::StationSquare;
using CityGrammar::Detail::TakeOverStation;
using CityGrammar::Detail::ToGrid;
using CityGrammar::Detail::Tree;
using CityGrammar::Detail::TwiceAreaToSquareMetres;
using CityGrammar::Detail::TwiceSignedArea;
using CityGrammar::Detail::WallFace;
using CityGrammar::Detail::WidenPaths;

namespace {

using Kind = LayoutMistake::Kind;

// The width of the Main Street along the front of the square, in metres.
constexpr double kStreetWidthM = 24.0;

// The seed of the trees' draws.
constexpr std::uint64_t kSeed = 7;

// The Era and District Kind of the District, which the shipped Rule File has.
constexpr const char* kEra = "Gründerzeit";
constexpr const char* kDistrictKind = "tenements";

GridPoint At(double eastM, double northM) {
    return ToGrid({.mEastM = eastM, .mNorthM = northM});
}

double AreaSquareM(std::span<const Ring> area) {
    return TwiceAreaToSquareMetres(TwiceSignedArea(area));
}

Rings Widened(const Path& path, double halfWidthM) {
    const std::optional<Rings> land = WidenPaths(
        std::span<const Path>(&path, 1), MetresToGu(halfWidthM), OffsetJoin::Mitre, PathCap::Butt);
    EXPECT_TRUE(land.has_value());
    return land.value_or(Rings{});
}

// The area of `a` that lies in `b`, in square metres.
double OverlapSquareM(std::span<const Ring> a, std::span<const Ring> b) {
    const std::optional<Rings> overlap = Boolean(BooleanOperation::Intersection, a, b);
    EXPECT_TRUE(overlap.has_value());
    return overlap.has_value() ? AreaSquareM(*overlap) : 0.0;
}

// What a case is made of.
struct Case {
    StationSquare mSquare = StationSquare::Small;
    // Whether the railway bends, round a circle of about 600 m away from the Centre, rather than
    // running straight from east to west.
    bool mBent = false;
    // Whether the railway runs on an embankment, in a middle-sized town, rather than on the ground,
    // in a village.
    bool mEmbankment = false;
};

std::string NameOf(const Case& one) {
    return std::format("{} square, {} railway {}",
                       one.mSquare == StationSquare::Large ? "large" : "small",
                       one.mBent ? "a bent" : "a straight",
                       one.mEmbankment ? "on an embankment" : "on the ground");
}

// The eight cases: each size of the square, beside a straight and a bent railway, on the ground and
// on an embankment.
std::vector<Case> AllCases() {
    std::vector<Case> cases;
    for (const StationSquare square : {StationSquare::Small, StationSquare::Large}) {
        for (const bool bent : {false, true}) {
            for (const bool embankment : {false, true}) {
                cases.push_back({.mSquare = square, .mBent = bent, .mEmbankment = embankment});
            }
        }
    }
    return cases;
}

// The railway, 200 m north of the Centre at the origin where it comes nearest, running west, so
// that the Centre lies on its left. A bent one rises 1 m for every 1200 m² of the square of the
// distance east or west, a point every 20 m.
RiverAndRailway RailwayOf(const Case& one) {
    Path points;
    if (one.mBent) {
        for (int step = 100; step >= -100; --step) {
            const double eastM = 20.0 * step;
            points.push_back(At(eastM, 200.0 + (eastM * eastM / 1200.0)));
        }
    } else {
        points = {At(3000.0, 200.0), At(-3000.0, 200.0)};
    }
    Line line{.mKind = LineKind::Railway,
              .mCentreLine = points,
              .mLandLine = points,
              .mValues = RailwayValues(false)};
    line.mWidthM = 2.0 * line.mValues.mHalfLandM;
    line.mLand = Widened(line.mLandLine, line.mValues.mHalfLandM);
    return {.mRailway = std::move(line)};
}

// A Layout and the station that its railway gets.
struct Made {
    Layout mLayout = {};
    StationPlace mPlace = {};
};

// The Layout of `one` without its station, and the place of the station: one Phase, the railway,
// the District from 600 m west to 600 m east and from 300 m south up to the railway's land, a
// second one beyond the railway up to 900 m north, and the Main Street along the front of the
// square, as PlaceStation lays it.
Made WithoutStation(const Case& one) {
    const RiverAndRailway lines = RailwayOf(one);
    Made made;
    Layout& layout = made.mLayout;
    layout.mPhases.push_back(
        {.mEra = kEra, .mRank = one.mEmbankment ? "middle_sized_town" : "village"});
    const Ring around{At(-600.0, -300.0), At(600.0, -300.0), At(600.0, 900.0), At(-600.0, 900.0)};
    const std::optional<std::vector<Rings>> pieces = BooleanAreas(
        BooleanOperation::Difference, std::span<const Ring>(&around, 1), lines.mRailway->mLand);
    EXPECT_TRUE(pieces.has_value());
    // The District on the Centre's side first, then the one beyond the railway, so that the Plan
    // shows the railway.
    for (const bool centresSide : {true, false}) {
        for (const Rings& piece : pieces.value_or(std::vector<Rings>{})) {
            if ((Locate(piece.front(), GridPoint{}) == RingSide::Inside) == centresSide) {
                layout.mDistricts.push_back(
                    {.mOutline = piece, .mEra = kEra, .mDistrictKind = kDistrictKind});
            }
        }
    }
    EXPECT_EQ(layout.mDistricts.size(), 2U);
    const Result<std::optional<StationPlace>> place = CityGrammar::Detail::PlaceStation(
        lines, StationInput{.mSeed = kSeed, .mSquare = one.mSquare, .mMainStreetWidthM = 24.0});
    EXPECT_TRUE(place.has_value() && place->has_value());
    if (place.has_value() && place->has_value()) {
        made.mPlace = **place;
    }
    layout.mStreets.push_back(
        {.mCentreLine = Path(made.mPlace.mStreet.begin(), made.mPlace.mStreet.end()),
         .mHalfWidthGu = MetresToGu(kStreetWidthM / 2.0),
         .mIsMainStreet = true});
    EXPECT_TRUE(CityGrammar::Detail::TakeOverLines(layout, lines));
    return made;
}

// The Layout of `one` with its station.
Made WithStation(const Case& one) {
    Made made = WithoutStation(one);
    TakeOverStation(made.mLayout, made.mPlace, one.mSquare, 0, kSeed);
    return made;
}

// The station's building: the one Main Building of the station's Lot.
std::size_t BuildingOf(const Layout& layout) {
    const auto found = std::ranges::find_if(layout.mFootprints, [&](const Footprint& footprint) {
        return footprint.mLot == layout.mStation->mLot;
    });
    return static_cast<std::size_t>(found - layout.mFootprints.begin());
}

// How far `point` lies from the middle of the place along the railway and away from it, in metres.
std::pair<double, double> InFrame(const StationPlace& place, const GridPoint& point) {
    const double east = GuToMetres(point.mEast - place.mMiddle.mEast);
    const double north = GuToMetres(point.mNorth - place.mMiddle.mNorth);
    return {(east * place.mAlong.mEast) + (north * place.mAlong.mNorth),
            (east * place.mAway.mEast) + (north * place.mAway.mNorth)};
}

bool HasMistake(const std::vector<LayoutMistake>& mistakes, Kind kind, ElementIndex first) {
    return std::ranges::any_of(mistakes, [&](const LayoutMistake& mistake) {
        return mistake.mKind == kind && mistake.mFirst == first;
    });
}

constexpr ElementIndex kStation{.mElement = LayoutElement::Station, .mIndex = 0};

// The shapes of the layer `water-and-railway` in `colour`.
std::vector<const Shape*> ShapesIn(const Plan& plan, Rgb8 colour) {
    std::vector<const Shape*> shapes;
    for (const Shape& shape : plan.mShapes) {
        if (shape.mLayer == PlanLayer::WaterAndRailway && shape.mColour == colour) {
            shapes.push_back(&shape);
        }
    }
    return shapes;
}

// The index in Plan::mShapes of the first shape of the layer `water-and-railway` in `colour`, or
// the number of shapes.
std::size_t FirstIn(const Plan& plan, Rgb8 colour, ShapeKind kind = ShapeKind::Area) {
    for (std::size_t i = 0; i < plan.mShapes.size(); ++i) {
        const Shape& shape = plan.mShapes[i];
        if (shape.mLayer == PlanLayer::WaterAndRailway && shape.mColour == colour &&
            shape.mKind == kind) {
            return i;
        }
    }
    return plan.mShapes.size();
}

void WritePng(Plan plan, const StationPlace& place, const std::string& name) {
    constexpr double kSideM = 260.0;
    plan.mArea = {.mEast = GuToMetres(place.mMiddle.mEast) - (kSideM / 2.0),
                  .mNorth = GuToMetres(place.mMiddle.mNorth) - (kSideM * 0.65),
                  .mWidthM = kSideM,
                  .mHeightM = kSideM};
    const CityGrammar::PlanImage image = CityGrammar::RasterisePlan(plan, 1000);
    const Result<std::vector<std::uint8_t>> png = CityGrammar::EncodePng(image);
    ASSERT_TRUE(png.has_value());
    std::ofstream out(std::string(CITY_GRAMMAR_TEST_OUTPUT "/") + name, std::ios::binary);
    out.write(reinterpret_cast<const char*>(png->data()),
              static_cast<std::streamsize>(png->size()));
    EXPECT_TRUE(out.good());
}

} // namespace

// ---- What the Layout holds

TEST(Station, EveryCasePassesCheckLayout) {
    for (const Case& one : AllCases()) {
        SCOPED_TRACE(NameOf(one));
        const Made made = WithStation(one);
        const Layout& layout = made.mLayout;
        ASSERT_TRUE(layout.mStation.has_value());
        const std::vector<LayoutMistake> mistakes = CityGrammar::Detail::CheckLayout(layout);
        for (const LayoutMistake& mistake : mistakes) {
            ADD_FAILURE() << CityGrammar::Detail::Describe(mistake);
        }
        EXPECT_EQ(CityGrammar::Detail::LookOfLines(layout).mEmbankment, one.mEmbankment);
    }
}

TEST(Station, TheSquareIsABlockWithOneLotAndTheBuildingAMainBuildingFacingTheStreet) {
    const Made made = WithStation({.mSquare = StationSquare::Small});
    const Layout& layout = made.mLayout;
    ASSERT_TRUE(layout.mStation.has_value());
    ASSERT_EQ(layout.mBlocks.size(), 1U);
    ASSERT_EQ(layout.mLots.size(), 1U);
    ASSERT_EQ(layout.mFootprints.size(), 1U);
    EXPECT_EQ(layout.mBlocks[0].mDistrict, 0U);
    EXPECT_EQ(layout.mBlocks[0].mAmenity, AmenityKind::Station);
    EXPECT_EQ(layout.mBlocks[0].mArea, made.mPlace.mSquare);
    EXPECT_EQ(layout.mLots[0].mBlock, 0U);
    EXPECT_EQ(layout.mLots[0].mAmenity, AmenityKind::Station);
    EXPECT_EQ(layout.mLots[0].mArea, made.mPlace.mSquare);
    EXPECT_EQ(layout.mStation->mLot, 0U);
    EXPECT_EQ(layout.mStation->mMiddle, made.mPlace.mMiddle);

    const Footprint& building = layout.mFootprints[0];
    EXPECT_EQ(building.mLot, 0U);
    EXPECT_EQ(building.mPart, BuildingPart::MainBuilding);
    EXPECT_EQ(building.mMainBuilding, std::nullopt);
    EXPECT_EQ(building.mStoreys, 2);
    EXPECT_EQ(building.mBaseHeightGu, MetresToGu(1.0));
    EXPECT_EQ(building.mGroundFloorHeightGu, MetresToGu(4.4));
    EXPECT_EQ(building.mStoreyHeightGu, MetresToGu(4.2));
    EXPECT_EQ(building.mEavesHeightGu, MetresToGu(9.6));
    EXPECT_EQ(building.mRoofType, RoofType::Hipped);
    EXPECT_EQ(building.mRoofPitch, 0.8);
    EXPECT_TRUE(building.mPlacedBy.mName.empty());
    // The same corners as the place, in canonical form: from the lowest, the south-west one.
    EXPECT_EQ(building.mOutline,
              (Ring{At(-22.5, 168.5), At(22.5, 168.5), At(22.5, 182.5), At(-22.5, 182.5)}));
    const std::uint32_t front = layout.mStation->mFront;
    EXPECT_EQ(front, 0U);
    EXPECT_EQ(building.mOutline[front], made.mPlace.mFront[0]);
    EXPECT_EQ(building.mOutline[front + 1], made.mPlace.mFront[1]);
    EXPECT_EQ(building.mSharedWalls, std::vector<bool>(4, false));
    EXPECT_EQ(building.mFaces, (std::vector{WallFace::Street, WallFace::Courtyard,
                                            WallFace::Courtyard, WallFace::Courtyard}));
    EXPECT_EQ(building.mNeighbourEavesGu, std::vector<std::optional<std::int64_t>>(4));
}

TEST(Station, TheFrontIsTheEdgeOfTheBuildingThatFacesAwayFromTheRailwayInEveryCase) {
    for (const Case& one : AllCases()) {
        SCOPED_TRACE(NameOf(one));
        const Made made = WithStation(one);
        const Layout& layout = made.mLayout;
        ASSERT_TRUE(layout.mStation.has_value());
        const Footprint& building = layout.mFootprints[BuildingOf(layout)];
        const std::size_t front = layout.mStation->mFront;
        ASSERT_LT(front, building.mOutline.size());
        EXPECT_EQ(building.mOutline[front], made.mPlace.mFront[0]);
        EXPECT_EQ(building.mOutline[(front + 1) % building.mOutline.size()], made.mPlace.mFront[1]);
        EXPECT_EQ(building.mFaces[front], WallFace::Street);
        EXPECT_EQ(std::ranges::count(building.mFaces, WallFace::Street), 1);
    }
}

// ---- Trees and greens

TEST(Station, TheTreesAndGreensStandWhereTheTicketSaysBesideAStraightRailway) {
    // The middle of the place is at (0, 184), along the railway is west and away from it south.
    const Made small = WithStation({.mSquare = StationSquare::Small});
    std::vector<GridPoint> places;
    for (const Tree& tree : small.mLayout.mTrees) {
        places.push_back(tree.mPlace);
    }
    // 8 m inside the front, 52 m from the middle.
    EXPECT_EQ(places,
              (std::vector{At(20.0, 140.0), At(10.0, 140.0), At(-10.0, 140.0), At(-20.0, 140.0)}));
    EXPECT_TRUE(small.mLayout.mOpenLand.empty());

    const Made large = WithStation({.mSquare = StationSquare::Large});
    places.clear();
    for (const Tree& tree : large.mLayout.mTrees) {
        places.push_back(tree.mPlace);
    }
    EXPECT_EQ(places,
              (std::vector{At(38.0, 134.0), At(28.0, 134.0), At(18.0, 134.0), At(8.0, 134.0),
                           At(-8.0, 134.0), At(-18.0, 134.0), At(-28.0, 134.0), At(-38.0, 134.0)}));
    ASSERT_EQ(large.mLayout.mOpenLand.size(), 2U);
    for (const OpenLand& green : large.mLayout.mOpenLand) {
        EXPECT_EQ(green.mKind, OpenLandKind::Green);
        EXPECT_EQ(green.mBlock, 0U);
        EXPECT_EQ(green.mLot, 0U);
    }
    // From 14 to 39 m beside the middle, and from 19.5 to 46 m away from the railway: 4 m in front
    // of the building.
    EXPECT_EQ(large.mLayout.mOpenLand[0].mArea,
              (Rings{{At(14.0, 138.0), At(39.0, 138.0), At(39.0, 164.5), At(14.0, 164.5)}}));
    EXPECT_EQ(large.mLayout.mOpenLand[1].mArea,
              (Rings{{At(-39.0, 138.0), At(-14.0, 138.0), At(-14.0, 164.5), At(-39.0, 164.5)}}));
}

TEST(Station, TheTreesAndGreensLieInsideTheSquareAndOutsideTheBuildingInEveryCase) {
    for (const Case& one : AllCases()) {
        SCOPED_TRACE(NameOf(one));
        const Made made = WithStation(one);
        const Layout& layout = made.mLayout;
        const bool large = one.mSquare == StationSquare::Large;
        const Ring& building = layout.mFootprints[BuildingOf(layout)].mOutline;
        const std::span<const Ring> buildingArea(&building, 1);
        const std::vector<double> rowM =
            large ? std::vector{-38.0, -28.0, -18.0, -8.0, 8.0, 18.0, 28.0, 38.0}
                  : std::vector{-20.0, -10.0, 10.0, 20.0};
        ASSERT_EQ(layout.mTrees.size(), rowM.size());
        for (std::size_t i = 0; i < rowM.size(); ++i) {
            const Tree& tree = layout.mTrees[i];
            EXPECT_EQ(Locate(made.mPlace.mSquare.front(), tree.mPlace), RingSide::Inside);
            EXPECT_EQ(Locate(building, tree.mPlace), RingSide::Outside);
            EXPECT_GE(tree.mCrownRadiusGu, MetresToGu(CityGrammar::Detail::kMinCrownRadiusM));
            EXPECT_LE(tree.mCrownRadiusGu, MetresToGu(CityGrammar::Detail::kMaxCrownRadiusM));
            // 8 m inside the front, which lies as deep as the square from the middle of the place.
            const auto [alongM, awayM] = InFrame(made.mPlace, tree.mPlace);
            EXPECT_NEAR(alongM, rowM[i], 0.01);
            EXPECT_NEAR(awayM, large ? 50.0 : 44.0, 0.01);
        }
        ASSERT_EQ(layout.mOpenLand.size(), large ? 2U : 0U);
        for (const OpenLand& green : layout.mOpenLand) {
            const std::optional<Rings> outside =
                Boolean(BooleanOperation::Difference, green.mArea, made.mPlace.mSquare);
            ASSERT_TRUE(outside.has_value());
            EXPECT_TRUE(outside->empty()) << "a green reaches beyond the square";
            EXPECT_EQ(OverlapSquareM(green.mArea, buildingArea), 0.0);
            EXPECT_NEAR(AreaSquareM(green.mArea), 25.0 * 26.5, 1.0);
        }
    }
}

TEST(Station, TheTreesDrawTheirCrownsAndModelsFromTheStationsSite) {
    const Made made = WithStation({.mSquare = StationSquare::Large});
    const Layout& layout = made.mLayout;
    ASSERT_EQ(layout.mTrees.size(), 8U);
    const CityGrammar::Detail::TreeObstacles obstacles(layout, Rings{});
    const CityGrammar::Detail::TreePlanter planter(kSeed, CityGrammar::Detail::TreeSite::Station, 0,
                                                   obstacles);
    std::size_t light = 0;
    for (std::size_t i = 0; i < layout.mTrees.size(); ++i) {
        const double radiusM =
            CityGrammar::Detail::kMinCrownRadiusM +
            (planter.Draw(i, CityGrammar::Detail::TreeRoll::CrownRadius) *
             (CityGrammar::Detail::kMaxCrownRadiusM - CityGrammar::Detail::kMinCrownRadiusM));
        EXPECT_EQ(layout.mTrees[i].mCrownRadiusGu, MetresToGu(radiusM));
        light += layout.mTrees[i].mModel == CityGrammar::Detail::TreeModel::Light ? 1U : 0U;
    }
    // Both models among eight trees.
    EXPECT_GT(light, 0U);
    EXPECT_LT(light, 8U);
    EXPECT_EQ(static_cast<int>(CityGrammar::Detail::TreeSite::Station), 7);
}

// ---- Taking it over

TEST(Station, TakingItOverChangesNothingThatWasThereAndASecondCallAddsNothing) {
    for (const Case& one : AllCases()) {
        SCOPED_TRACE(NameOf(one));
        const Made before = WithoutStation(one);
        Layout after = before.mLayout;
        TakeOverStation(after, before.mPlace, one.mSquare, 0, kSeed);
        ASSERT_TRUE(after.mStation.has_value());
        EXPECT_TRUE(CityGrammar::Detail::CheckOlderPhasesKept(before.mLayout, after).empty());
        EXPECT_EQ(after.mBlocks.size(), before.mLayout.mBlocks.size() + 1);
        EXPECT_EQ(after.mStreets, before.mLayout.mStreets);
        EXPECT_EQ(after.mRailway, before.mLayout.mRailway);
        EXPECT_EQ(after.mPassages, before.mLayout.mPassages);

        // Again, even with another square and seed.
        Layout again = after;
        TakeOverStation(again, before.mPlace, StationSquare::Large, 0, kSeed + 1);
        EXPECT_EQ(again, after);
    }
}

TEST(Station, WhatWasThereStaysAtItsIndexWhenAStationComesAfterIt) {
    Made made = WithoutStation({.mSquare = StationSquare::Large});
    Layout& layout = made.mLayout;
    // A Block, a Lot, a building and a tree from before, elsewhere in the District.
    layout.mBlocks.push_back({.mArea = {{At(-300.0, -200.0), At(-250.0, -200.0), At(-250.0, -150.0),
                                         At(-300.0, -150.0)}}});
    layout.mLots.push_back({.mArea = layout.mBlocks[0].mArea});
    layout.mTrees.push_back({.mPlace = At(-280.0, -180.0), .mCrownRadiusGu = MetresToGu(2.0)});
    const Layout before = layout;
    TakeOverStation(layout, made.mPlace, StationSquare::Large, 0, kSeed);
    EXPECT_TRUE(CityGrammar::Detail::CheckOlderPhasesKept(before, layout).empty());
    ASSERT_TRUE(layout.mStation.has_value());
    EXPECT_EQ(layout.mStation->mLot, 1U);
    EXPECT_EQ(layout.mLots[1].mBlock, 1U);
    EXPECT_EQ(layout.mFootprints[0].mLot, 1U);
    EXPECT_EQ(layout.mOpenLand[0].mBlock, 1U);
    EXPECT_EQ(layout.mTrees.size(), 9U);
    EXPECT_EQ(layout.mTrees[0], before.mTrees[0]);
}

// ---- The checks

TEST(Station, CheckLayoutFindsAStationWhoseLotIsntAStationsThatTakesItsWholeBlock) {
    const Made made = WithStation({.mSquare = StationSquare::Small});
    const auto expectMistake = [&](const Layout& layout, Kind kind) {
        const std::vector<LayoutMistake> mistakes = CityGrammar::Detail::CheckLayout(layout);
        EXPECT_TRUE(HasMistake(mistakes, kind, kStation))
            << CityGrammar::Detail::Describe(mistakes.empty() ? LayoutMistake{} : mistakes.front());
    };
    {
        Layout layout = made.mLayout;
        layout.mStation->mLot = 5;
        expectMistake(layout, Kind::IndexOutOfRange);
    }
    {
        Layout layout = made.mLayout;
        layout.mLots[0].mAmenity = AmenityKind::Square;
        expectMistake(layout, Kind::StationLotNotStation);
    }
    {
        Layout layout = made.mLayout;
        layout.mBlocks[0].mAmenity.reset();
        expectMistake(layout, Kind::StationLotNotStation);
    }
    {
        // A Lot that takes only a part of the square.
        Layout layout = made.mLayout;
        layout.mLots[0].mArea = {
            {At(-25.0, 150.0), At(25.0, 150.0), At(25.0, 183.0), At(-25.0, 183.0)}};
        expectMistake(layout, Kind::StationLotNotStation);
    }
    {
        Layout layout = made.mLayout;
        layout.mStation->mMiddle.mEast = std::int64_t{1} << 40;
        expectMistake(layout, Kind::PointOutsideGridLimit);
    }
}

TEST(Station, CheckLayoutFindsAStationWithoutExactlyOneMainBuildingOrWithoutItsFront) {
    const Made made = WithStation({.mSquare = StationSquare::Small});
    {
        Layout layout = made.mLayout;
        layout.mFootprints.clear();
        EXPECT_TRUE(HasMistake(CityGrammar::Detail::CheckLayout(layout),
                               Kind::StationBuildingsNotOne, kStation));
    }
    {
        // A second Main Building on the square, clear of the first.
        Layout layout = made.mLayout;
        Footprint second = layout.mFootprints[0];
        second.mOutline = {At(-5.0, 145.0), At(5.0, 145.0), At(5.0, 155.0), At(-5.0, 155.0)};
        layout.mFootprints.push_back(second);
        EXPECT_TRUE(HasMistake(CityGrammar::Detail::CheckLayout(layout),
                               Kind::StationBuildingsNotOne, kStation));
    }
    {
        // One building, but no Main Building.
        Layout layout = made.mLayout;
        layout.mFootprints[0].mPart = BuildingPart::Shed;
        EXPECT_TRUE(HasMistake(CityGrammar::Detail::CheckLayout(layout),
                               Kind::StationBuildingsNotOne, kStation));
    }
    {
        Layout layout = made.mLayout;
        layout.mStation->mFront = 4;
        const std::vector<LayoutMistake> mistakes = CityGrammar::Detail::CheckLayout(layout);
        ASSERT_EQ(mistakes.size(), 1U);
        EXPECT_EQ(mistakes[0].mKind, Kind::StationFrontNotAnEdge);
        EXPECT_EQ(mistakes[0].mSecond,
                  (ElementIndex{.mElement = LayoutElement::Footprint, .mIndex = 0}));
        EXPECT_EQ(CityGrammar::Detail::Describe(mistakes[0]),
                  "the station names a front that isn't an edge of Footprint 0");
    }
}

TEST(Station,
     CheckLayoutFindsAnotherBuildingOnTheSquareAStreetThroughTheBuildingAndASquareOnTheRailway) {
    const Made made = WithStation({.mSquare = StationSquare::Small});
    const ElementIndex building{.mElement = LayoutElement::Footprint, .mIndex = 0};
    {
        // A shed that belongs to the station, on its square and clear of its building.
        Layout layout = made.mLayout;
        Footprint shed = layout.mFootprints[0];
        shed.mPart = BuildingPart::Shed;
        shed.mMainBuilding = 0;
        shed.mOutline = {At(-5.0, 145.0), At(5.0, 145.0), At(5.0, 155.0), At(-5.0, 155.0)};
        layout.mFootprints.push_back(shed);
        const std::vector<LayoutMistake> mistakes = CityGrammar::Detail::CheckLayout(layout);
        ASSERT_EQ(mistakes.size(), 1U);
        EXPECT_EQ(mistakes[0].mKind, Kind::StationBuildingsNotOne);
        EXPECT_EQ(CityGrammar::Detail::Describe(mistakes[0]),
                  "the station names Lot 0, which hasn't exactly one building, a Main Building");
    }
    {
        // A building of another Lot that stands half in the station's.
        Layout layout = made.mLayout;
        Footprint other = layout.mFootprints[0];
        other.mLot = static_cast<std::uint32_t>(layout.mLots.size());
        other.mOutline = {At(-5.0, 160.0), At(5.0, 160.0), At(5.0, 175.0), At(-5.0, 175.0)};
        layout.mLots.push_back({.mBlock = 0, .mArea = {other.mOutline}});
        layout.mFootprints.push_back(other);
        const std::vector<LayoutMistake> mistakes = CityGrammar::Detail::CheckLayout(layout);
        EXPECT_TRUE(HasMistake(mistakes, Kind::BuildingsOverlap, building));
    }
    {
        // A street from the front of the square north through the building, which meets the Main
        // Street at its first point.
        Layout layout = made.mLayout;
        layout.mStreets.push_back(
            {.mCentreLine = {layout.mStreets[0].mCentreLine.front(), At(0.0, 178.0)},
             .mHalfWidthGu = MetresToGu(4.0)});
        const std::vector<LayoutMistake> mistakes = CityGrammar::Detail::CheckLayout(layout);
        EXPECT_TRUE(HasMistake(mistakes, Kind::BuildingOnStreet, building));
    }
    {
        // The square, its Lot and its building 5 m further north, into the railway's land.
        Layout layout = made.mLayout;
        for (Rings* area : {&layout.mBlocks[0].mArea, &layout.mLots[0].mArea}) {
            for (GridPoint& point : area->front()) {
                point.mNorth += MetresToGu(5.0);
            }
        }
        const std::vector<LayoutMistake> mistakes = CityGrammar::Detail::CheckLayout(layout);
        EXPECT_TRUE(HasMistake(mistakes, Kind::BlockOnRiverOrRailway,
                               ElementIndex{.mElement = LayoutElement::Block, .mIndex = 0}));
    }
}

TEST(Station, ALaterPhaseMayAddAStationButNotChangeOrLoseOne) {
    const Made without = WithoutStation({.mSquare = StationSquare::Small});
    const Made with = WithStation({.mSquare = StationSquare::Small});
    EXPECT_TRUE(CityGrammar::Detail::CheckOlderPhasesKept(without.mLayout, with.mLayout).empty());

    Layout lost = with.mLayout;
    lost.mStation.reset();
    std::vector<LayoutMistake> mistakes =
        CityGrammar::Detail::CheckOlderPhasesKept(with.mLayout, lost);
    ASSERT_EQ(mistakes.size(), 1U);
    EXPECT_EQ(mistakes[0].mKind, Kind::ElementMissing);
    EXPECT_EQ(mistakes[0].mFirst, kStation);
    EXPECT_EQ(CityGrammar::Detail::Describe(mistakes[0]), "the station is missing");

    Layout changed = with.mLayout;
    changed.mStation->mFront = 2;
    mistakes = CityGrammar::Detail::CheckOlderPhasesKept(with.mLayout, changed);
    ASSERT_EQ(mistakes.size(), 1U);
    EXPECT_EQ(mistakes[0].mKind, Kind::ElementChanged);
    EXPECT_EQ(mistakes[0].mFirst, kStation);
}

TEST(Station, TheHashTakesTheStationInOnlyWhenThereIsOne) {
    const Made made = WithStation({.mSquare = StationSquare::Small});
    Layout without = made.mLayout;
    without.mStation.reset();
    const std::uint64_t hash = CityGrammar::Detail::HashLayout(without);
    EXPECT_NE(CityGrammar::Detail::HashLayout(made.mLayout), hash);
    Layout moved = made.mLayout;
    moved.mStation->mMiddle.mEast += 1;
    EXPECT_NE(CityGrammar::Detail::HashLayout(moved),
              CityGrammar::Detail::HashLayout(made.mLayout));
    // Without one, the hash is that of the Layout before the station came, the same as before
    // Layout::mStation was there: every hash of a Layout pinned elsewhere shows that.

    const std::vector<std::string> lines =
        CityGrammar::Detail::LayoutDifferences(made.mLayout, moved);
    EXPECT_NE(std::ranges::find(lines, "Their stations differ"), lines.end());
    EXPECT_EQ(lines.size(), 2U);
}

// ---- A click on the building

TEST(Station, AClickOnTheBuildingGivesTheBuildingItsLotBlockAndDistrictAndNoRule) {
    const Made made = WithStation({.mSquare = StationSquare::Large});
    const Layout& layout = made.mLayout;
    const CityGrammar::Detail::WhatIsHere here =
        CityGrammar::Detail::FindWhatIsHere(layout, At(0.0, 175.0));
    EXPECT_EQ(here.mBuilding, 0U);
    EXPECT_EQ(here.mMainBuilding, 0U);
    EXPECT_EQ(here.mLot, 0U);
    EXPECT_EQ(here.mBlock, 0U);
    EXPECT_EQ(here.mDistrict, 0U);

    const std::optional<CityGrammar::Detail::RuleFile> file =
        EraNets::Read(EraNets::ShippedText(kEra));
    ASSERT_TRUE(file.has_value());
    const CityGrammar::Detail::AboutBuilding about =
        CityGrammar::Detail::DescribeBuilding(layout, 0, std::span(&*file, 1));
    EXPECT_EQ(about.mStoreys, 2);
    EXPECT_EQ(about.mPart, BuildingPart::MainBuilding);
    EXPECT_EQ(about.mRoof, RoofType::Hipped);
    EXPECT_EQ(about.mAmenity, AmenityKind::Station);
    EXPECT_EQ(about.mDistrictKind, kDistrictKind);
    EXPECT_EQ(about.mEra, kEra);
    EXPECT_EQ(about.mPlacedBy, std::nullopt);
    EXPECT_EQ(about.mStoreysFrom, std::nullopt);
}

// ---- On the Plan

TEST(Station, ThePlatformsLieOnBothSidesOfAStraightRailway140MLong) {
    const Made made = WithStation({.mSquare = StationSquare::Small});
    const std::optional<std::vector<Rings>> platforms =
        CityGrammar::Detail::PlatformsOf(made.mLayout);
    ASSERT_TRUE(platforms.has_value());
    // The railway runs west along 200 m north, and the middle of the place is straight south of
    // (0, 200): from 4.1 to 7.6 m on both sides of the centre line, as in 3D.
    EXPECT_EQ(*platforms,
              (std::vector<Rings>{
                  {{At(-70.0, 192.4), At(70.0, 192.4), At(70.0, 195.9), At(-70.0, 195.9)}},
                  {{At(-70.0, 204.1), At(70.0, 204.1), At(70.0, 207.6), At(-70.0, 207.6)}}}));
}

TEST(Station, ThePlatformsFollowABentRailway) {
    for (const bool large : {false, true}) {
        const Made made = WithStation(
            {.mSquare = large ? StationSquare::Large : StationSquare::Small, .mBent = true});
        const std::optional<std::vector<Rings>> platforms =
            CityGrammar::Detail::PlatformsOf(made.mLayout);
        ASSERT_TRUE(platforms.has_value());
        ASSERT_EQ(platforms->size(), 2U);
        const Path& centre = made.mLayout.mRailway->mCentreLine;
        const Rings inner = Widened(centre, kPlatformFromM - 0.01);
        const Rings outer = Widened(centre, kPlatformToM + 0.01);
        // 140 m by 3.5 m along the middle of each: the one on the inside of the bend loses about
        // 5.85 / 600 of that, and the one on the outside gains as much.
        EXPECT_NEAR(AreaSquareM((*platforms)[0]) + AreaSquareM((*platforms)[1]), 2.0 * 140.0 * 3.5,
                    0.5);
        for (const Rings& platform : *platforms) {
            ASSERT_EQ(platform.size(), 1U);
            EXPECT_NEAR(AreaSquareM(platform), 140.0 * 3.5, 140.0 * 3.5 * 5.85 / 600.0 * 1.1);
            EXPECT_EQ(OverlapSquareM(platform, inner), 0.0);
            const std::optional<Rings> beyond =
                Boolean(BooleanOperation::Difference, platform, outer);
            ASSERT_TRUE(beyond.has_value());
            EXPECT_TRUE(beyond->empty());
            // It bends: more than two corners on each side.
            EXPECT_GT(platform.front().size(), 4U);
        }
        // Their middles lie on both sides of the point of the centre line nearest the station's.
        const auto [alongM, awayM] = InFrame(made.mPlace, At(0.0, 200.0));
        EXPECT_NEAR(alongM, 0.0, 0.5);
        EXPECT_NEAR(awayM, -16.0, 0.5);
    }
}

TEST(Station, ThePlanDrawsThePlatformsOverTheRailwaysLandOrTheEmbankmentAndUnderTheTracks) {
    using CityGrammar::Detail::HexColour;
    constexpr Rgb8 kOnEmbankment = HexColour(0xe9e2d2);
    constexpr Rgb8 kOnGround = HexColour(0xefe9dc);
    constexpr Rgb8 kRailwayLand = HexColour(0xd9dcc0);
    constexpr Rgb8 kEmbankment = HexColour(0xcfc7b8);
    constexpr Rgb8 kTrack = HexColour(0x4f4a42);
    for (const bool embankment : {false, true}) {
        SCOPED_TRACE(embankment ? "on an embankment" : "on the ground");
        const Made made = WithStation({.mEmbankment = embankment});
        const Plan plan = CityGrammar::Detail::DrawLayout(made.mLayout);
        const Rgb8 colour = embankment ? kOnEmbankment : kOnGround;
        const std::vector<const Shape*> platforms = ShapesIn(plan, colour);
        ASSERT_EQ(platforms.size(), 2U);
        for (const Shape* platform : platforms) {
            EXPECT_EQ(platform->mKind, ShapeKind::Area);
            EXPECT_EQ(platform->mLines.mCount, 1U);
        }
        const std::size_t first = FirstIn(plan, colour);
        EXPECT_GT(first, FirstIn(plan, embankment ? kEmbankment : kRailwayLand));
        EXPECT_LT(first, FirstIn(plan, kTrack, ShapeKind::Stroke));
        EXPECT_LT(FirstIn(plan, kTrack, ShapeKind::Stroke), plan.mShapes.size());

        const std::vector<CityGrammar::Detail::LegendLine> legend =
            CityGrammar::Detail::LegendOf(made.mLayout, PlanStyle::Coloured);
        const auto line = std::ranges::find(legend, std::string("Platform"),
                                            &CityGrammar::Detail::LegendLine::mName);
        ASSERT_NE(line, legend.end());
        EXPECT_EQ(line->mColour, colour);
        EXPECT_EQ(line->mMark, CityGrammar::Detail::LegendMark::Area);
        // Right after the embankment, or after the land of the railway on the ground.
        EXPECT_EQ((line - 1)->mName, embankment ? "Embankment" : "Land of the railway");
    }
}

TEST(Station, WithoutAStationThePlanHasNoPlatforms) {
    for (const bool embankment : {false, true}) {
        const Made made = WithoutStation({.mEmbankment = embankment});
        const std::optional<std::vector<Rings>> platforms =
            CityGrammar::Detail::PlatformsOf(made.mLayout);
        ASSERT_TRUE(platforms.has_value());
        EXPECT_TRUE(platforms->empty());
        const std::optional<CityGrammar::Detail::LinesOnPlan> lines =
            CityGrammar::Detail::LinesOnPlanOf(made.mLayout);
        ASSERT_TRUE(lines.has_value());
        EXPECT_TRUE(lines->mPlatforms.empty());
        EXPECT_FALSE(lines->mTracks.empty());
        const std::vector<CityGrammar::Detail::LegendLine> legend =
            CityGrammar::Detail::LegendOf(made.mLayout, PlanStyle::Coloured);
        EXPECT_EQ(std::ranges::find(legend, std::string("Platform"),
                                    &CityGrammar::Detail::LegendLine::mName),
                  legend.end());
    }
    // Nor without a railway, even with a station.
    Layout layout = WithStation({}).mLayout;
    layout.mRailway.reset();
    layout.mPassages.clear();
    const std::optional<std::vector<Rings>> none = CityGrammar::Detail::PlatformsOf(layout);
    ASSERT_TRUE(none.has_value());
    EXPECT_TRUE(none->empty());
}

TEST(Station, TheBlackPlanAndThePlanByEraDrawOnlyTheBuilding) {
    const Made made = WithStation({.mSquare = StationSquare::Large, .mEmbankment = true});
    for (const PlanStyle style : {PlanStyle::BlackPlan, PlanStyle::ByEra}) {
        const Plan plan = CityGrammar::Detail::DrawLayout(made.mLayout, nullptr, {.mStyle = style});
        std::size_t buildings = 0;
        for (const Shape& shape : plan.mShapes) {
            EXPECT_TRUE(shape.mLayer == PlanLayer::Buildings ||
                        shape.mLayer == PlanLayer::Streets || shape.mLayer == PlanLayer::ScaleBar);
            buildings += shape.mLayer == PlanLayer::Buildings ? 1U : 0U;
        }
        EXPECT_EQ(buildings, 1U);
    }
}

// Pictures of the Plan of the station beside a bent railway on an embankment, with the small and
// the large square, and of the same Layouts before the station came: `station-plan-*.png` among
// the tests' pictures.
TEST(Station, DrawsThePlanWithASmallAndALargeSquare) {
    for (const bool large : {false, true}) {
        const Case one{.mSquare = large ? StationSquare::Large : StationSquare::Small,
                       .mBent = true,
                       .mEmbankment = !large};
        const Made before = WithoutStation(one);
        const Made after = WithStation(one);
        const std::string size = large ? "large" : "small";
        ASSERT_NO_FATAL_FAILURE(WritePng(CityGrammar::Detail::DrawLayout(before.mLayout),
                                         before.mPlace,
                                         std::format("station-plan-{}-before.png", size)));
        ASSERT_NO_FATAL_FAILURE(WritePng(CityGrammar::Detail::DrawLayout(after.mLayout),
                                         after.mPlace,
                                         std::format("station-plan-{}-after.png", size)));
    }
}
