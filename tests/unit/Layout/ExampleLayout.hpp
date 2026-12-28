#pragma once

#include "Geometry/Grid.hpp"
#include "Layout/Layout.hpp"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <utility>
#include <vector>

// A small Layout made by hand, for the tests of every step that reads one. Coordinates are in
// metres. Two Main Streets, 12 m wide, cross at the origin. A bent street, 8 m wide, leaves the
// east-west one at (100, 0), turns at (100, 100) and ends at the north-south one at (0, 100). The
// square these three streets enclose is the older District, and a newer one lies around it. It has
// the parts that Placement adds as well: a Pair of Lots, a building of each BuildingPart, open land
// of each kind, wall lines with a gate between them and a Lot with an Amenity. Each District has a
// Phase of its own, the Centre is the origin, and a green Block in the newer District has a pond,
// trees and a footpath.
namespace ExampleLayout {

using CityGrammar::Detail::AmenityKind;
using CityGrammar::Detail::Block;
using CityGrammar::Detail::BuildingPart;
using CityGrammar::Detail::District;
using CityGrammar::Detail::Footpath;
using CityGrammar::Detail::Footprint;
using CityGrammar::Detail::GridPoint;
using CityGrammar::Detail::Layout;
using CityGrammar::Detail::Lot;
using CityGrammar::Detail::OpenLand;
using CityGrammar::Detail::OpenLandKind;
using CityGrammar::Detail::Phase;
using CityGrammar::Detail::Ring;
using CityGrammar::Detail::RoofType;
using CityGrammar::Detail::RuleSource;
using CityGrammar::Detail::Section;
using CityGrammar::Detail::Street;
using CityGrammar::Detail::Tree;
using CityGrammar::Detail::TreeModel;
using CityGrammar::Detail::WallFace;
using CityGrammar::Detail::WallLine;

/// A grid point given in whole metres.
inline GridPoint AtM(std::int64_t eastM, std::int64_t northM) {
    return {.mEast = CityGrammar::Detail::MetresToGu(static_cast<double>(eastM)),
            .mNorth = CityGrammar::Detail::MetresToGu(static_cast<double>(northM))};
}

/// A rectangle from its south-west to its north-east corner, in whole metres, as a canonical ring:
/// counter-clockwise from the south-west corner, so its edges run south, east, north and west.
inline Ring RectangleM(std::int64_t westM, std::int64_t southM, std::int64_t eastM,
                       std::int64_t northM) {
    return {AtM(westM, southM), AtM(eastM, southM), AtM(eastM, northM), AtM(westM, northM)};
}

/// The same rectangle as a canonical hole: clockwise from the south-west corner.
inline Ring RectangleHoleM(std::int64_t westM, std::int64_t southM, std::int64_t eastM,
                           std::int64_t northM) {
    return {AtM(westM, southM), AtM(westM, northM), AtM(eastM, northM), AtM(eastM, southM)};
}

/// A Footprint on Lot `lot`: 3 m for the ground floor and for each storey, a roof pitch of 1 unless
/// it is flat, every wall facing the courtyard and none shared. A Footprint that isn't a Main
/// Building names `mainBuilding` as the one it belongs to.
inline Footprint FootprintOn(std::uint32_t lot, Ring outline, std::int32_t storeys, RoofType roof,
                             BuildingPart part,
                             std::optional<std::uint32_t> mainBuilding = std::nullopt) {
    const std::size_t edges = outline.size();
    const std::int64_t storeyGu = CityGrammar::Detail::MetresToGu(3.0);
    return {.mLot = lot,
            .mOutline = std::move(outline),
            .mSharedWalls = std::vector<bool>(edges, false),
            .mStoreys = storeys,
            .mEavesHeightGu = storeyGu * storeys,
            .mRoofType = roof,
            .mPart = part,
            .mMainBuilding = mainBuilding,
            .mRoofPitch = roof == RoofType::Flat ? 0.0 : 1.0,
            .mBaseHeightGu = 0,
            .mGroundFloorHeightGu = storeyGu,
            .mStoreyHeightGu = storeyGu,
            .mFaces = std::vector<WallFace>(edges, WallFace::Courtyard),
            .mNeighbourEavesGu = std::vector<std::optional<std::int64_t>>(edges, std::nullopt)};
}

// The indices of its rectangles' edges.
inline constexpr std::size_t kSouthEdge = 0;
inline constexpr std::size_t kEastEdge = 1;
inline constexpr std::size_t kWestEdge = 3;

/// The example Layout.
inline Layout Example() {
    Layout layout;
    // Phase 0 made the older District, and phase 1 the newer one.
    layout.mPhases.push_back({.mEra = "Pre-industrial",
                              .mRank = "village",
                              .mMainBuildingsAsked = 6,
                              .mMainBuildingsMade = 5});
    layout.mPhases.push_back({.mEra = "Gründerzeit",
                              .mRank = "small_town",
                              .mMainBuildingsAsked = 4,
                              .mMainBuildingsMade = 4});
    // The Settlement started to grow where the Main Streets cross.
    layout.mCentre = AtM(0, 0);

    // District 0, the older one, runs along the centre lines of the three streets around it.
    layout.mDistricts.push_back({.mOutline = {RectangleM(0, 0, 100, 100)},
                                 .mEra = "Pre-industrial",
                                 .mDistrictKind = "Town houses",
                                 .mPhase = 0});
    // District 1 lies around it, with the older District as its hole.
    layout.mDistricts.push_back(
        {.mOutline = {RectangleM(-80, -80, 180, 180), RectangleHoleM(0, 0, 100, 100)},
         .mEra = "Gründerzeit",
         .mDistrictKind = "Villas",
         .mPhase = 1});

    // Street 0 runs west to east and holds the points where the others meet it.
    layout.mStreets.push_back({.mCentreLine = {AtM(-80, 0), AtM(0, 0), AtM(100, 0), AtM(180, 0)},
                               .mHalfWidthGu = CityGrammar::Detail::MetresToGu(6.0),
                               .mIsMainStreet = true});
    // Street 1 runs south to north and crosses street 0 at the origin.
    layout.mStreets.push_back({.mCentreLine = {AtM(0, -80), AtM(0, 0), AtM(0, 100), AtM(0, 180)},
                               .mHalfWidthGu = CityGrammar::Detail::MetresToGu(6.0),
                               .mIsMainStreet = true});
    // Street 2 is bent, and ends at the side of each Main Street.
    layout.mStreets.push_back({.mCentreLine = {AtM(100, 0), AtM(100, 100), AtM(0, 100)},
                               .mHalfWidthGu = CityGrammar::Detail::MetresToGu(4.0),
                               .mIsMainStreet = false});

    // Block 0 fills the older District between its streets.
    layout.mBlocks.push_back({.mDistrict = 0, .mArea = {RectangleM(6, 6, 96, 96)}});
    // Blocks 1 to 3 lie in the newer District.
    layout.mBlocks.push_back({.mDistrict = 1, .mArea = {RectangleM(6, -60, 80, -6)}});
    layout.mBlocks.push_back({.mDistrict = 1, .mArea = {RectangleM(104, 6, 170, 96)}});
    layout.mBlocks.push_back({.mDistrict = 1, .mArea = {RectangleM(-70, 6, -6, 70)}});
    // Block 4 is a green, with no Lots.
    layout.mBlocks.push_back(
        {.mDistrict = 1, .mArea = {RectangleM(104, -60, 170, -6)}, .mAmenity = AmenityKind::Green});

    // Lots 0 to 2 face street 0, and lot 3 takes the rest of block 0. Lots 0 and 1 are a Pair, and
    // lot 2 is a Pair by itself.
    layout.mLots.push_back({.mBlock = 0, .mArea = {RectangleM(6, 6, 36, 40)}, .mPartner = 1U});
    layout.mLots.push_back({.mBlock = 0, .mArea = {RectangleM(36, 6, 66, 40)}, .mPartner = 0U});
    layout.mLots.push_back({.mBlock = 0, .mArea = {RectangleM(66, 6, 96, 40)}});
    layout.mLots.push_back({.mBlock = 0, .mArea = {RectangleM(6, 40, 96, 96)}});
    // Block 1 stays whole, as lot 4.
    layout.mLots.push_back({.mBlock = 1, .mArea = {RectangleM(6, -60, 80, -6)}});
    layout.mLots.push_back({.mBlock = 2, .mArea = {RectangleM(104, 6, 170, 50)}});
    // Lot 6 is for a church.
    layout.mLots.push_back(
        {.mBlock = 2, .mArea = {RectangleM(104, 50, 170, 96)}, .mAmenity = AmenityKind::Church});
    layout.mLots.push_back({.mBlock = 3, .mArea = {RectangleM(-70, 6, -6, 70)}});

    // Footprints 0 and 1 are neighbours on the Pair of lots 0 and 1, which share the wall between
    // them and face the street to the south.
    constexpr BuildingPart kMain = BuildingPart::MainBuilding;
    Footprint west = FootprintOn(0, RectangleM(6, 6, 36, 18), 3, RoofType::Gabled, kMain);
    Footprint east = FootprintOn(1, RectangleM(36, 6, 66, 18), 3, RoofType::Gabled, kMain);
    west.mSharedWalls[kEastEdge] = true;
    west.mFaces[kSouthEdge] = WallFace::Street;
    west.mFaces[kEastEdge] = WallFace::Neighbour;
    west.mNeighbourEavesGu[kEastEdge] = east.mEavesHeightGu;
    west.mPlacedBy = {.mDistrictKind = "Town houses",
                      .mSection = Section::Placement,
                      .mName = "Front",
                      .mCase = 0};
    west.mStoreysFrom = {.mDistrictKind = "Town houses",
                         .mSection = Section::Placement,
                         .mName = "Storeys",
                         .mCase = 1};
    east.mSharedWalls[kWestEdge] = true;
    east.mFaces[kSouthEdge] = WallFace::Street;
    east.mFaces[kWestEdge] = WallFace::Neighbour;
    east.mNeighbourEavesGu[kWestEdge] = west.mEavesHeightGu;
    layout.mFootprints.push_back(west);
    layout.mFootprints.push_back(east);
    // Footprint 2 is a rear building behind footprint 1.
    layout.mFootprints.push_back(FootprintOn(1, RectangleM(42, 28, 60, 36), 1, RoofType::Flat,
                                             BuildingPart::RearBuilding, 1U));
    layout.mFootprints.push_back(
        FootprintOn(2, RectangleM(70, 10, 92, 22), 2, RoofType::Hipped, kMain));
    layout.mFootprints.push_back(
        FootprintOn(3, RectangleM(10, 50, 22, 90), 2, RoofType::Gabled, kMain));
    layout.mFootprints.push_back(
        FootprintOn(4, RectangleM(20, -40, 40, -20), 2, RoofType::Hipped, kMain));
    layout.mFootprints.push_back(
        FootprintOn(5, RectangleM(110, 10, 130, 30), 4, RoofType::Mansard, kMain));
    // Footprint 7 is the church on lot 6.
    layout.mFootprints.push_back(
        FootprintOn(6, RectangleM(110, 60, 130, 80), 2, RoofType::Gabled, kMain));
    layout.mFootprints.push_back(
        FootprintOn(7, RectangleM(-40, 20, -20, 40), 2, RoofType::Hipped, kMain));
    // Footprint 9 is a side wing of footprint 0, footprint 10 a garage of footprint 3 and
    // footprint 11 a shed of footprint 5.
    layout.mFootprints.push_back(
        FootprintOn(0, RectangleM(6, 18, 12, 30), 2, RoofType::Gabled, BuildingPart::SideWing, 0U));
    layout.mFootprints.push_back(
        FootprintOn(2, RectangleM(86, 30, 92, 36), 1, RoofType::Flat, BuildingPart::Garage, 3U));
    layout.mFootprints.push_back(
        FootprintOn(4, RectangleM(60, -50, 64, -46), 1, RoofType::Gabled, BuildingPart::Shed, 5U));
    // Footprint 12 is a bay on the north side of footprint 3, with its storeys and roof.
    layout.mFootprints.push_back(
        FootprintOn(2, RectangleM(78, 22, 84, 24), 2, RoofType::Hipped, BuildingPart::Bay, 3U));

    // Open land of each kind, each on a Lot.
    layout.mOpenLand.push_back({.mKind = OpenLandKind::Courtyard,
                                .mBlock = 0,
                                .mLot = 0U,
                                .mArea = {RectangleM(12, 18, 36, 40)}});
    layout.mOpenLand.push_back({.mKind = OpenLandKind::Green,
                                .mBlock = 0,
                                .mLot = 3U,
                                .mArea = {RectangleM(30, 60, 90, 90)}});
    layout.mOpenLand.push_back({.mKind = OpenLandKind::Garden,
                                .mBlock = 1,
                                .mLot = 4U,
                                .mArea = {RectangleM(10, -56, 50, -46)}});
    layout.mOpenLand.push_back({.mKind = OpenLandKind::Playground,
                                .mBlock = 3,
                                .mLot = 7U,
                                .mArea = {RectangleM(-64, 48, -44, 64)}});
    // A square in front of the church.
    layout.mOpenLand.push_back({.mKind = OpenLandKind::Square,
                                .mBlock = 2,
                                .mLot = 6U,
                                .mArea = {RectangleM(136, 56, 166, 90)}});

    // A wall across lot 2, 2 m in front of its back, with a gate between its two lines.
    layout.mWalls.push_back({.mBlock = 0, .mLot = 2U, .mLine = {AtM(66, 38), AtM(78, 38)}});
    layout.mWalls.push_back({.mBlock = 0, .mLot = 2U, .mLine = {AtM(82, 38), AtM(96, 38)}});

    // On the green of block 4: a pond, an octagon from its lowest point counter-clockwise, three
    // trees of both models and a footpath, 2 m wide, that bends past the pond.
    layout.mWater.push_back({{AtM(146, -52), AtM(154, -52), AtM(158, -48), AtM(158, -40),
                              AtM(154, -36), AtM(146, -36), AtM(142, -40), AtM(142, -48)}});
    layout.mTrees.push_back({.mPlace = AtM(114, -40),
                             .mCrownRadiusGu = CityGrammar::Detail::MetresToGu(3.0),
                             .mModel = TreeModel::Dark});
    layout.mTrees.push_back({.mPlace = AtM(126, -50),
                             .mCrownRadiusGu = CityGrammar::Detail::MetresToGu(2.4),
                             .mModel = TreeModel::Light});
    layout.mTrees.push_back({.mPlace = AtM(162, -14),
                             .mCrownRadiusGu = CityGrammar::Detail::MetresToGu(2.0),
                             .mModel = TreeModel::Light});
    layout.mFootpaths.push_back({.mCentreLine = {AtM(105, -14), AtM(130, -24), AtM(169, -24)},
                                 .mHalfWidthGu = CityGrammar::Detail::MetresToGu(1.0)});
    return layout;
}

} // namespace ExampleLayout
