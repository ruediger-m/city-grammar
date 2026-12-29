#pragma once

#include "Facades/Church.hpp"
#include "Rules/RuleFile.hpp"
#include "unit/Buildings/ExampleBuildings.hpp"
#include "unit/Facades/EraBuildings.hpp"
#include "unit/Facades/ExampleChurches.hpp"

#include <CityGrammar/Result.hpp>

#include <cstdint>
#include <string>
#include <string_view>
#include <tuple>
#include <vector>

// The buildings of villages and old town centres as the Rule File of the Pre-industrial Era that
// ships says they look, with the heights and slopes of its `placement`, which the tests of that
// look check and the GLB tool writes side by side.
namespace PreIndustrialBuildings {

using CityGrammar::Result;
using CityGrammar::Detail::EdgeSide;
using CityGrammar::Detail::RuleFile;
using CityGrammar::Detail::TowerTop;
using EraBuildings::Asked;
using EraBuildings::BuildingPlace;
using EraBuildings::ChurchOf;
using EraBuildings::KindIndex;
using EraBuildings::LookOf;
using EraBuildings::Make;
using EraBuildings::MeshOf;
using EraBuildings::Shown;

/// The rows of buildings to show, which name their pictures.
inline constexpr std::string_view kVillageHouses = "village";
inline constexpr std::string_view kTownHouses = "town";
/// Barns, stables and sheds.
inline constexpr std::string_view kOutbuildings = "outbuildings";
/// The old town hall and the churches.
inline constexpr std::string_view kPublic = "public";

/// The Rule File of the Pre-industrial Era that ships, read, or its mistake.
inline Result<RuleFile> ReadShipped() {
    return EraBuildings::ReadShipped("Pre-industrial");
}

/// The buildings of the GLB tool:
///
/// - 12 village houses, six with one storey and six with two, half of them with the gable to the
///   street: farmhouses 8.5 x 17 m and 8.5 x 14 m and cottages 7.3 x 10.5 m with the gable to the
///   street, farmhouses 17 x 9 m and cottages 10.5 x 7.3 m and 9 x 7.3 m with the eaves;
/// - 12 houses of a grown town, six with two storeys and six with three: three alone, 8.7 x 11 m,
///   14 x 11 m and 8.7 x 13 m, and three in a row between neighbours, 8.7 x 11 m, for each;
/// - three barns, three stables and three sheds, of the sizes Placement gives them, all their
///   walls towards the courtyard;
/// - the old town hall of 12 x 12 m with its turret, a village church and a church of an old town
///   centre.
inline std::vector<Shown> All(const RuleFile& file) {
    using Sides = std::vector<EdgeSide>;
    const Sides street = ExampleBuildings::StreetFirst(4);
    const Sides courtyard(4, EdgeSide::Other);
    const Sides row = ExampleBuildings::kRowHouse;
    // A row's first house has a neighbour to the east only, and its last to the west only.
    const Sides rowStart{EdgeSide::Street, EdgeSide::SharedWall, EdgeSide::Other, EdgeSide::Other};
    const Sides rowEnd{EdgeSide::Street, EdgeSide::Other, EdgeSide::Other, EdgeSide::SharedWall};
    std::vector<Asked> asked;
    for (const std::int32_t storeys : {1, 2}) {
        const std::string one = std::to_string(storeys) + (storeys == 1 ? " storey" : " storeys");
        for (const auto& [name, widthM, depthM] :
             {std::tuple{"farmhouse, gable to the street", 8.5, 17.0},
              std::tuple{"cottage, gable to the street", 7.3, 10.5},
              std::tuple{"farmhouse, eaves to the street", 17.0, 9.0},
              std::tuple{"cottage, eaves to the street", 10.5, 7.3},
              std::tuple{"small farmhouse, gable to the street", 8.5, 14.0},
              std::tuple{"small cottage, eaves to the street", 9.0, 7.3}}) {
            asked.push_back({.mName = std::string("village ") + name + ", " + one,
                             .mGroup = kVillageHouses,
                             .mKind = "village",
                             .mWidthM = widthM,
                             .mDepthM = depthM,
                             .mSides = street,
                             .mStoreys = storeys});
        }
    }
    for (const std::int32_t storeys : {2, 3}) {
        const std::string one = std::to_string(storeys) + " storeys";
        for (const auto& [name, widthM, depthM] :
             {std::tuple{"town house, narrow", 8.7, 11.0},
              std::tuple{"town house, wide", 14.0, 11.0},
              std::tuple{"town house, narrow and deep", 8.7, 13.0}}) {
            asked.push_back({.mName = std::string(name) + ", " + one,
                             .mGroup = kTownHouses,
                             .mKind = "grown_town",
                             .mWidthM = widthM,
                             .mDepthM = depthM,
                             .mSides = street,
                             .mStoreys = storeys});
        }
        for (const auto& [place, sides, gap] :
             {std::tuple{"first", rowStart, 0.0}, std::tuple{"middle", row, 0.0},
              std::tuple{"last", rowEnd, 5.0}}) {
            asked.push_back({.mName = std::string("town house in a row, ") + place + ", " + one,
                             .mGroup = kTownHouses,
                             .mKind = "grown_town",
                             .mWidthM = 8.7,
                             .mDepthM = 11.0,
                             .mSides = sides,
                             .mStoreys = storeys,
                             .mGapAfterM = gap});
        }
    }
    for (const auto& [name, kind, part, widthM, depthM] :
         {std::tuple{"barn of a farm", "village", "rear_building", 32.0, 10.0},
          std::tuple{"loose barn", "village", "rear_building", 16.0, 10.0},
          std::tuple{"barn of a town house", "grown_town", "rear_building", 14.0, 7.5},
          std::tuple{"stable along the courtyard", "village", "side_wing", 17.0, 7.0},
          std::tuple{"stable over the gateway", "village", "side_wing", 16.5, 6.0},
          std::tuple{"stable of a town house", "grown_town", "side_wing", 7.0, 4.0},
          std::tuple{"shed in a garden", "village", "shed", 7.0, 5.5},
          std::tuple{"small shed", "village", "shed", 5.0, 4.0},
          std::tuple{"shed of a town house", "grown_town", "shed", 6.0, 4.5}}) {
        asked.push_back({.mName = name,
                         .mGroup = kOutbuildings,
                         .mKind = kind,
                         .mPart = part,
                         .mWidthM = widthM,
                         .mDepthM = depthM,
                         .mSides = courtyard});
    }
    asked.push_back({.mName = "old town hall",
                     .mGroup = kPublic,
                     .mKind = "grown_town",
                     .mAmenity = "town_hall",
                     .mWidthM = 12.0,
                     .mDepthM = 12.0,
                     .mSides = street,
                     .mTurret = true,
                     .mGapAfterM = 8.0});

    std::vector<Shown> shown;
    for (const Asked& one : asked) {
        shown.push_back(Make(file, one, shown.size()));
    }
    shown.push_back(EraBuildings::ShownChurch(
        "church of a village", kPublic, "village",
        ExampleChurches::PlacementChurch(23.0, 12.0, 14.5, TowerTop::Pyramid, {}, 5.8),
        shown.size()));
    shown.push_back(EraBuildings::ShownChurch("church of an old town centre", kPublic, "grown_town",
                                              ExampleChurches::TownChurch(TowerTop::Spire),
                                              shown.size()));
    return shown;
}

} // namespace PreIndustrialBuildings
