#pragma once

#include "Buildings/BuildingMesh.hpp"
#include "Facades/Church.hpp"
#include "Facades/Facade.hpp"
#include "Facades/WholeBuilding.hpp"
#include "Geometry/Grid.hpp"
#include "Roofs/RoofProfiles.hpp"
#include "Rules/BuildingLook.hpp"
#include "Rules/BuildingValues.hpp"
#include "Rules/Evaluation.hpp"
#include "Rules/Facts.hpp"
#include "Rules/RuleFile.hpp"
#include "unit/Buildings/ExampleBuildings.hpp"
#include "unit/Facades/ExampleChurches.hpp"
#include "unit/Facades/WholeBuildings.hpp"
#include "unit/Roofs/SkeletonOutlines.hpp"

#include <CityGrammar/Result.hpp>
#include <CityGrammar/RuleFiles.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <tuple>
#include <utility>
#include <vector>

// The buildings of villages and old town centres as the Rule File of the Pre-industrial Era that
// ships says they look, with the heights and slopes of its `placement`, which the tests of that
// look check and the GLB tool writes side by side.
namespace PreIndustrialBuildings {

using CityGrammar::Result;
using CityGrammar::Detail::Building;
using CityGrammar::Detail::BuildingLook;
using CityGrammar::Detail::BuildingValues;
using CityGrammar::Detail::Church;
using CityGrammar::Detail::DistrictKind;
using CityGrammar::Detail::EdgeSide;
using CityGrammar::Detail::Evaluator;
using CityGrammar::Detail::FacadeMesh;
using CityGrammar::Detail::FactValues;
using CityGrammar::Detail::LevelOfDetail;
using CityGrammar::Detail::Place;
using CityGrammar::Detail::RuleFile;
using CityGrammar::Detail::TowerTop;
using CityGrammar::Detail::WholeBuilding;

/// The seed of every building.
inline constexpr std::uint64_t kSeed = 7;

/// The text of the Rule File of the Pre-industrial Era that ships, rules/pre_industrial.toml,
/// built into the library.
inline std::string_view ShippedText() {
    for (const CityGrammar::BuiltInRuleFile& file : CityGrammar::BuiltInRuleFiles()) {
        if (file.mEra == "Pre-industrial") {
            return file.mText;
        }
    }
    return {};
}

/// The Rule File of the Pre-industrial Era that ships, read, or its mistake.
inline Result<RuleFile> ReadShipped() {
    return CityGrammar::Detail::ReadRuleFile(ShippedText());
}

/// The index of the District Kind called `name` in `file`, which has it.
inline std::size_t KindIndex(const RuleFile& file, std::string_view name) {
    const auto found = std::ranges::find(file.mDistrictKinds, name, &DistrictKind::mName);
    return static_cast<std::size_t>(found - file.mDistrictKinds.begin());
}

using WholeBuildings::BuildingPlace;

/// What a building to show is.
enum class Group : std::uint8_t {
    /// The houses of villages.
    VillageHouses,
    /// The houses of old town centres.
    TownHouses,
    /// Barns, stables and sheds.
    Outbuildings,
    /// The old town hall and the churches.
    Public,
};

/// A building to show and to check.
struct Shown {
    std::string mName;
    Group mGroup = Group::VillageHouses;
    /// Its District Kind, as the Rule File spells it.
    std::string mKind;
    /// Its outline, heights and roof, from the origin. For a church, empty.
    Building mBuilding;
    /// The facts of Buildings for the whole building.
    FactValues mFacts;
    Place mPlace;
    /// Whether it has the turret of an old town hall.
    bool mTurret = false;
    /// For a church, the church, whose look is still to be worked out.
    std::optional<Church> mChurch = std::nullopt;
    /// How far the next building stands from it, in metres: 0 for a neighbour it shares a wall
    /// with.
    double mGapAfterM = 5.0;
};

/// How a building to show is placed: its District Kind, the Rank, its part and Amenity, its
/// outline of `widthM` along the street, to the south, and `depthM`, where its edges stand, and
/// the storeys it should have, or none for any.
struct Asked {
    std::string mName;
    Group mGroup = Group::VillageHouses;
    std::string mKind;
    std::string mPart = "main_building";
    std::string mAmenity = "none";
    double mWidthM = 10.0;
    double mDepthM = 8.0;
    std::vector<EdgeSide> mSides = ExampleBuildings::StreetFirst(4);
    std::optional<std::int32_t> mStoreys = std::nullopt;
    double mGapAfterM = 5.0;
};

/// The facts of the Settlement and the street that Placement and Buildings share: a small town,
/// at a main street.
inline FactValues SettlementFacts() {
    FactValues facts;
    facts.Set("rank", std::string("small_town"));
    facts.Set("region", std::string("centre_and_south"));
    facts.Set("centre.distance", 60.0);
    facts.Set("phase.main_buildings", 120.0);
    facts.Set("street.main", true);
    return facts;
}

/// The facts of Placement that `asked` has, in a small town.
inline FactValues PlacementFacts(const Asked& asked) {
    FactValues facts = SettlementFacts();
    facts.Set("street.width", 9.0);
    facts.Set("lot.width", asked.mWidthM);
    facts.Set("lot.depth", 32.0);
    facts.Set("lot.amenity", asked.mAmenity);
    return facts;
}

/// The facts of Buildings for a whole building with `values`, as `asked`.
inline FactValues BuildingFacts(const Asked& asked, const BuildingValues& values) {
    FactValues facts = SettlementFacts();
    facts.Set("building.storeys", static_cast<double>(values.mStoreys));
    facts.Set("building.eaves_height", values.mEavesHeightM);
    facts.Set("building.corner", false);
    facts.Set("building.roof", std::string(CityGrammar::Detail::RoofName(values.mRoof)));
    facts.Set("building.part", asked.mPart);
    facts.Set("building.amenity", asked.mAmenity);
    facts.Set("building.base_height", values.mBaseHeightM);
    facts.Set("building.ground_floor_height", values.mGroundFloorHeightM);
    facts.Set("building.storey_height", values.mStoreyHeightM);
    facts.Set("building.depth", std::min(asked.mWidthM, asked.mDepthM));
    return facts;
}

/// The place of attempt `attempt` at the building to show numbered `index`. Each building and each
/// attempt at it has a key of its own, so that adding a building to show changes no other, and none
/// is that of a BuildingPlace.
inline Place CasePlace(std::size_t index, std::size_t attempt) {
    const std::uint64_t key = CityGrammar::Detail::KeyOfRepeatedPart(0, index + 1, attempt);
    return Place{.mBuilding = key, .mPiece = key};
}

/// The building of `asked`, numbered `index`, with the heights, storeys and roof that `placement`
/// of `file` gives it at the first CasePlace of `index` that gives it the storeys it should have.
inline Shown Make(const RuleFile& file, const Asked& asked, std::size_t index) {
    const std::size_t kind = KindIndex(file, asked.mKind);
    const FactValues placement = PlacementFacts(asked);
    BuildingValues values;
    Place place;
    // Half of all attempts give each of two numbers of storeys, so 200 is far more than enough.
    for (std::size_t attempt = 0; attempt < 200; ++attempt) {
        place = CasePlace(index, attempt);
        values = CityGrammar::Detail::WorkOutBuildingValues(file, kind, kSeed, placement,
                                                            asked.mPart, place);
        if (!asked.mStoreys.has_value() || values.mStoreys == *asked.mStoreys) {
            break;
        }
    }
    Building building =
        ExampleBuildings::Make(SkeletonOutlines::Rectangle(0.0, 0.0, asked.mWidthM, asked.mDepthM),
                               asked.mSides, values.mRoof, values.mRoofPitch);
    building.mEavesM = values.mEavesHeightM;
    return Shown{.mName = asked.mName,
                 .mGroup = asked.mGroup,
                 .mKind = asked.mKind,
                 .mBuilding = std::move(building),
                 .mFacts = BuildingFacts(asked, values),
                 .mPlace = place,
                 .mTurret = asked.mAmenity == "town_hall",
                 .mChurch = std::nullopt,
                 .mGapAfterM = asked.mGapAfterM};
}

/// The church of `kind`, `church`, as the building to show numbered `index`.
inline Shown MakeChurch(const std::string& name, const std::string& kind, Church church,
                        std::size_t index) {
    const Asked asked{.mName = name, .mGroup = Group::Public, .mKind = kind, .mAmenity = "church"};
    const BuildingValues values{.mStoreys = 1,
                                .mRoof = CityGrammar::Detail::RoofKind::Gabled,
                                .mRoofPitch = 1.15,
                                .mBaseHeightM = 0.0,
                                .mGroundFloorHeightM = 6.0,
                                .mStoreyHeightM = 6.0,
                                .mAtticHeightM = 0.0,
                                .mEavesHeightM = 6.0};
    Shown shown{.mName = name,
                .mGroup = Group::Public,
                .mKind = kind,
                .mBuilding = {},
                .mFacts = BuildingFacts(asked, values),
                .mPlace = CasePlace(index, 0),
                .mTurret = false,
                .mChurch = std::move(church),
                .mGapAfterM = 8.0};
    return shown;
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
                             .mGroup = Group::VillageHouses,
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
                             .mGroup = Group::TownHouses,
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
                             .mGroup = Group::TownHouses,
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
                         .mGroup = Group::Outbuildings,
                         .mKind = kind,
                         .mPart = part,
                         .mWidthM = widthM,
                         .mDepthM = depthM,
                         .mSides = courtyard});
    }
    asked.push_back({.mName = "old town hall",
                     .mGroup = Group::Public,
                     .mKind = "grown_town",
                     .mAmenity = "town_hall",
                     .mWidthM = 12.0,
                     .mDepthM = 12.0,
                     .mSides = street,
                     .mGapAfterM = 8.0});

    std::vector<Shown> shown;
    for (const Asked& one : asked) {
        shown.push_back(Make(file, one, shown.size()));
    }
    shown.push_back(
        MakeChurch("church of a village", "village",
                   ExampleChurches::PlacementChurch(23.0, 12.0, 14.5, TowerTop::Pyramid, {}, 5.8),
                   shown.size()));
    shown.push_back(MakeChurch("church of an old town centre", "grown_town",
                               ExampleChurches::TownChurch(TowerTop::Spire), shown.size()));
    return shown;
}

/// What `shown` looks like by the rules of its District Kind in `file`, with a new Evaluator.
inline BuildingLook LookOf(const RuleFile& file, const Shown& shown) {
    const std::size_t kind = KindIndex(file, shown.mKind);
    Evaluator evaluator(file, kind, kSeed);
    return CityGrammar::Detail::WorkOutBuildingLook(evaluator, file.mDistrictKinds.at(kind),
                                                    shown.mFacts, shown.mPlace);
}

/// The church of `shown`, which is one, with the look of its rules in `file`.
inline Church ChurchOf(const RuleFile& file, const Shown& shown) {
    Church church = *shown.mChurch;
    church.mLook = LookOf(file, shown);
    return church;
}

/// The mesh of `shown` in `detail`, by the rules of its District Kind in `file`, with a new
/// Evaluator: MakeWholeBuilding's, or MakeChurch's with the look of its rules for a church. Or the
/// mistake of MakeWholeBuilding.
inline Result<FacadeMesh> MeshOf(const RuleFile& file, const Shown& shown, LevelOfDetail detail) {
    if (shown.mChurch.has_value()) {
        return CityGrammar::Detail::MakeChurch(ChurchOf(file, shown), detail);
    }
    const std::size_t kind = KindIndex(file, shown.mKind);
    Evaluator evaluator(file, kind, kSeed);
    Result<WholeBuilding> made =
        CityGrammar::Detail::MakeWholeBuilding({.mBuilding = shown.mBuilding,
                                                .mFacts = shown.mFacts,
                                                .mPlace = shown.mPlace,
                                                .mTownHallTurret = shown.mTurret,
                                                .mDetail = detail},
                                               evaluator, file.mDistrictKinds.at(kind));
    if (!made.has_value()) {
        return CityGrammar::Unexpected(std::move(made).error());
    }
    return std::move(made).value().mMesh;
}

} // namespace PreIndustrialBuildings
