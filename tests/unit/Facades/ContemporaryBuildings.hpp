#pragma once

#include "Buildings/BuildingMesh.hpp"
#include "Facades/Facade.hpp"
#include "Facades/WholeBuilding.hpp"
#include "Geometry/Grid.hpp"
#include "Rules/BuildingLook.hpp"
#include "Rules/BuildingValues.hpp"
#include "Rules/Evaluation.hpp"
#include "Rules/Facts.hpp"
#include "Rules/RuleFile.hpp"
#include "unit/Buildings/ExampleBuildings.hpp"
#include "unit/Facades/ShippedBuildings.hpp"
#include "unit/Roofs/SkeletonOutlines.hpp"

#include <CityGrammar/Result.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <format>
#include <optional>
#include <string>
#include <string_view>
#include <tuple>
#include <utility>
#include <vector>

// The buildings of apartment estates, the inner city and the village edge as the Rule File of the
// Contemporary Era that ships says they look, with the heights, storeys and roofs of its
// `placement`, which the tests of that look check and the GLB tool writes side by side.
namespace ContemporaryBuildings {

using CityGrammar::Result;
using CityGrammar::Detail::Building;
using CityGrammar::Detail::BuildingLook;
using CityGrammar::Detail::BuildingValues;
using CityGrammar::Detail::EdgeSide;
using CityGrammar::Detail::FacadeMesh;
using CityGrammar::Detail::FactValues;
using CityGrammar::Detail::LevelOfDetail;
using CityGrammar::Detail::Place;
using CityGrammar::Detail::Ring;
using CityGrammar::Detail::RuleFile;
using ShippedBuildings::KindIndex;
using ShippedBuildings::kSeed;
using SkeletonOutlines::At;

/// The Rule File of the Contemporary Era that ships, rules/contemporary.toml, read, or its mistake.
inline Result<RuleFile> ReadShipped() {
    return ShippedBuildings::ReadShipped("Contemporary");
}

/// What a building to show is.
enum class Group : std::uint8_t {
    /// The buildings of apartment estates.
    Apartments,
    /// The buildings of the inner city.
    InnerCity,
    /// The houses, small apartment buildings and garages of the village edge.
    VillageEdge,
    /// A school and a kindergarten.
    Public,
};

/// A building to show and to check.
struct Shown {
    std::string mName;
    Group mGroup = Group::Apartments;
    /// Its District Kind, as the Rule File spells it.
    std::string mKind;
    /// Its outline, heights and roof, from the origin.
    Building mBuilding;
    /// The facts of Buildings for the whole building.
    FactValues mFacts;
    Place mPlace;
    /// How far the next building stands from it, in metres: 0 for a neighbour it shares a wall
    /// with.
    double mGapAfterM = 6.0;
};

/// Which Lot of a Pair a building to show stands on.
enum class PairSide : std::uint8_t {
    /// Its Lot has no partner.
    Alone,
    /// The Lot whose partner has the next building to show.
    First,
    /// The Lot whose partner has the building to show before it.
    Second,
};

/// How a building to show is placed: its District Kind and Rank, its part and Amenity, its outline
/// of `widthM` along the street, to the south, and `depthM`, or `outline` when that is set, where
/// its edges stand, the width of its Lot and its side of a Pair, and the storeys and the floor that
/// is set back that it should have, or none for any.
struct Asked {
    std::string mName;
    Group mGroup = Group::Apartments;
    std::string mKind;
    std::string mRank = "small_town";
    std::string mPart = "main_building";
    std::string mAmenity = "none";
    double mWidthM = 20.0;
    double mDepthM = 14.0;
    Ring mOutline = {};
    std::vector<EdgeSide> mSides = ExampleBuildings::StreetFirst(4);
    double mLotWidthM = 18.0;
    /// The fact `lot.cut_for`.
    std::string mCutFor = "none";
    PairSide mPairSide = PairSide::Alone;
    std::optional<std::int32_t> mStoreys = std::nullopt;
    std::optional<bool> mSetBack = std::nullopt;
    double mGapAfterM = 6.0;
};

/// The facts of the Settlement and the street that Placement and Buildings share: a Settlement of
/// the Rank `rank`, at a main street.
inline FactValues SettlementFacts(const std::string& rank) {
    FactValues facts;
    facts.Set("rank", rank);
    facts.Set("region", std::string("north"));
    facts.Set("centre.distance", 200.0);
    facts.Set("phase.main_buildings", 400.0);
    facts.Set("street.main", true);
    return facts;
}

/// The facts of Placement that `asked` has.
inline FactValues PlacementFacts(const Asked& asked) {
    FactValues facts = SettlementFacts(asked.mRank);
    facts.Set("street.width", 15.0);
    facts.Set("lot.width", asked.mLotWidthM);
    facts.Set("lot.depth", 28.0);
    facts.Set("lot.amenity", asked.mAmenity);
    facts.Set("lot.cut_for", asked.mCutFor);
    return facts;
}

/// The facts of Buildings for a whole building with `values`, as `asked`.
inline FactValues BuildingFacts(const Asked& asked, const BuildingValues& values) {
    return ShippedBuildings::BuildingFacts(SettlementFacts(asked.mRank),
                                           {.mPart = asked.mPart,
                                            .mAmenity = asked.mAmenity,
                                            .mDepthM = std::min(asked.mWidthM, asked.mDepthM),
                                            .mCorner = !asked.mOutline.empty()},
                                           values);
}

/// What `shown` looks like by the rules of its District Kind in `file`, with a new Evaluator.
inline BuildingLook LookOf(const RuleFile& file, const Shown& shown) {
    return ShippedBuildings::LookOf(file, shown.mKind, shown.mFacts, shown.mPlace);
}

/// The place of attempt `attempt` at the building to show numbered `index`: ShippedBuildings'
/// CasePlace, on a Lot of its own, so that a Choice per Lot or per Pair is rolled again too. The
/// building is its Block and the attempt its Lot, so that no two attempts share coordinates. The
/// two buildings of a Pair have the first one's Block, where each attempt has two Lots, which are
/// partners.
inline Place AttemptPlace(std::size_t index, std::size_t attempt, PairSide side = PairSide::Alone) {
    Place place = ShippedBuildings::CasePlace(index, attempt);
    place.mBlock = side == PairSide::Second ? index - 1 : index;
    place.mLot = attempt;
    if (side != PairSide::Alone) {
        const std::size_t first = 2 * attempt;
        const std::size_t second = first + 1;
        place.mLot = side == PairSide::First ? first : second;
        place.mPartner = side == PairSide::First ? second : first;
    }
    return place;
}

/// The building of `asked`, numbered `index`, with the heights, storeys and roof that `placement`
/// of `file` gives it at the first AttemptPlace of `index` that gives it the storeys and the floor
/// that is set back that it should have.
inline Shown Make(const RuleFile& file, const Asked& asked, std::size_t index) {
    const std::size_t kind = KindIndex(file, asked.mKind);
    const FactValues placement = PlacementFacts(asked);
    const Ring outline = asked.mOutline.empty()
                             ? SkeletonOutlines::Rectangle(0.0, 0.0, asked.mWidthM, asked.mDepthM)
                             : asked.mOutline;
    Shown shown;
    // Half of all attempts give each of two numbers of storeys, and more than half a floor that is
    // set back, so 200 is far more than enough.
    for (std::size_t attempt = 0; attempt < 200; ++attempt) {
        const Place place = AttemptPlace(index, attempt, asked.mPairSide);
        const BuildingValues values = CityGrammar::Detail::WorkOutBuildingValues(
            file, kind, kSeed, placement, asked.mPart, place);
        // A flat roof has the pitch 0, but a Building always has a slope above 0.
        const double slope = values.mRoofPitch > 0.0 ? values.mRoofPitch : 1.0;
        Building building = ExampleBuildings::Make(outline, asked.mSides, values.mRoof, slope);
        building.mEavesM = values.mEavesHeightM;
        shown = Shown{.mName = asked.mName,
                      .mGroup = asked.mGroup,
                      .mKind = asked.mKind,
                      .mBuilding = std::move(building),
                      .mFacts = BuildingFacts(asked, values),
                      .mPlace = place,
                      .mGapAfterM = asked.mGapAfterM};
        if (asked.mStoreys.has_value() && values.mStoreys != *asked.mStoreys) {
            continue;
        }
        if (!asked.mSetBack.has_value() ||
            (LookOf(file, shown).mSetBackFloorM > 0.0) == *asked.mSetBack) {
            break;
        }
    }
    return shown;
}

/// The Rank whose `placement` gives a building of `kind` that isn't an Amenity `storeys`: of
/// apartments 2 to 5, of the inner city 3 to 6.
inline std::string RankFor(std::string_view kind, std::int32_t storeys) {
    const std::int32_t lowest = kind == "inner_city" ? 3 : 2;
    switch (storeys - lowest) {
    case 0:
        return "village";
    case 1:
        return "small_town";
    case 2:
        return "middle_sized_town";
    default:
        return "big_city";
    }
}

/// The buildings of the GLB tool:
///
/// - 9 apartment buildings, 14 m deep and 16 to 25 m long, with 2 to 5 storeys: six free on all
///   sides and three in a row between neighbours, three with a floor that is set back and two of 4
///   or 5 storeys without one;
/// - 9 buildings of the inner city, 14 m deep, with 3 to 6 storeys: a row between two corner
///   buildings, each an L whose arms are 14 m deep, with five between neighbours, and two free;
/// - at the village edge 9 houses with 1 and 2 storeys, 10 to 14 m along the street and 9 to 12 m
///   deep, two pairs of semi-detached houses of 7 x 11.5 m, two small apartment buildings of
///   21 x 13 m, of 2 and 3 storeys, and three garages of 3 x 6 m;
/// - a school of three storeys, 62 x 17 m, in an apartment estate, and a kindergarten of two,
///   30 x 18 m, at the village edge.
inline std::vector<Asked> AllAsked() {
    using Sides = std::vector<EdgeSide>;
    const Sides street = ExampleBuildings::StreetFirst(4);
    const Sides row = ExampleBuildings::kRowHouse;
    constexpr EdgeSide kStreet = EdgeSide::Street;
    constexpr EdgeSide kShared = EdgeSide::SharedWall;
    constexpr EdgeSide kOther = EdgeSide::Other;
    // A row's first building has a neighbour to the east only, and its last to the west only.
    const Sides rowStart{kStreet, kShared, kOther, kOther};
    const Sides rowEnd{kStreet, kOther, kOther, kShared};
    std::vector<Asked> asked;

    for (const auto& [lengthM, storeys, setBack, sides, gapM] :
         {std::tuple{16.0, 2, false, street, 6.0}, std::tuple{19.0, 3, false, street, 6.0},
          std::tuple{22.0, 4, true, street, 6.0}, std::tuple{25.0, 5, true, street, 6.0},
          std::tuple{25.0, 4, false, street, 6.0}, std::tuple{22.0, 5, false, street, 6.0},
          std::tuple{19.0, 4, false, rowStart, 0.0}, std::tuple{22.0, 4, true, row, 0.0},
          std::tuple{16.0, 4, false, rowEnd, 6.0}}) {
        const std::string where = sides == street ? "free" : "in a row";
        asked.push_back({.mName = std::format("apartments, {}, {} m, {} storeys{}", where, lengthM,
                                              storeys, setBack ? ", set back" : ""),
                         .mGroup = Group::Apartments,
                         .mKind = "apartments",
                         .mRank = RankFor("apartments", storeys),
                         .mWidthM = lengthM,
                         .mSides = sides,
                         .mStoreys = storeys,
                         .mSetBack = setBack,
                         .mGapAfterM = gapM});
    }

    // The corner at the start of the row has the street to the south and the west, and the one at
    // its end to the south and the east. Each arm ends in a shared wall.
    const Ring westCorner = {At(0, 0), At(25, 0), At(25, 14), At(14, 14), At(14, 22), At(0, 22)};
    const Sides westCornerSides{kStreet, kShared, kOther, kOther, kShared, kStreet};
    const Ring eastCorner = {At(0, 0), At(22, 0), At(22, 25), At(8, 25), At(8, 14), At(0, 14)};
    const Sides eastCornerSides{kStreet, kStreet, kShared, kOther, kOther, kShared};
    asked.push_back({.mName = "inner city, corner to the west, 5 storeys",
                     .mGroup = Group::InnerCity,
                     .mKind = "inner_city",
                     .mRank = RankFor("inner_city", 5),
                     .mWidthM = 25.0,
                     .mOutline = westCorner,
                     .mSides = westCornerSides,
                     .mStoreys = 5,
                     .mGapAfterM = 0.0});
    for (const auto& [lengthM, storeys] :
         {std::pair{16.0, 4}, std::pair{19.0, 5}, std::pair{22.0, 6}, std::pair{25.0, 4},
          std::pair{20.0, 5}}) {
        asked.push_back(
            {.mName = std::format("inner city, in a row, {} m, {} storeys", lengthM, storeys),
             .mGroup = Group::InnerCity,
             .mKind = "inner_city",
             .mRank = RankFor("inner_city", storeys),
             .mWidthM = lengthM,
             .mSides = row,
             .mStoreys = storeys,
             .mGapAfterM = 0.0});
    }
    asked.push_back({.mName = "inner city, corner to the east, 6 storeys",
                     .mGroup = Group::InnerCity,
                     .mKind = "inner_city",
                     .mRank = RankFor("inner_city", 6),
                     .mWidthM = 22.0,
                     .mOutline = eastCorner,
                     .mSides = eastCornerSides,
                     .mStoreys = 6,
                     .mGapAfterM = 8.0});
    for (const auto& [lengthM, storeys] : {std::pair{19.0, 3}, std::pair{22.0, 4}}) {
        asked.push_back(
            {.mName = std::format("inner city, free, {} m, {} storeys", lengthM, storeys),
             .mGroup = Group::InnerCity,
             .mKind = "inner_city",
             .mRank = RankFor("inner_city", storeys),
             .mWidthM = lengthM,
             .mSides = street,
             .mStoreys = storeys});
    }

    for (const auto& [widthM, depthM, storeys] :
         {std::tuple{10.0, 9.0, 1}, std::tuple{11.0, 10.0, 1}, std::tuple{12.5, 11.0, 1},
          std::tuple{14.0, 12.0, 1}, std::tuple{10.0, 12.0, 2}, std::tuple{11.0, 11.0, 2},
          std::tuple{12.5, 9.0, 2}, std::tuple{14.0, 12.0, 2}, std::tuple{12.0, 10.0, 2}}) {
        asked.push_back({.mName = std::format("village edge, house {} x {} m, {} {}", widthM,
                                              depthM, storeys, storeys == 1 ? "storey" : "storeys"),
                         .mGroup = Group::VillageEdge,
                         .mKind = "village_edge",
                         .mRank = "village",
                         .mWidthM = widthM,
                         .mDepthM = depthM,
                         .mSides = street,
                         .mStoreys = storeys});
    }
    for (const std::int32_t storeys : {1, 2}) {
        for (const auto& [half, side, sides, gapM] :
             {std::tuple{"west", PairSide::First, rowStart, 0.0},
              std::tuple{"east", PairSide::Second, rowEnd, 6.0}}) {
            asked.push_back(
                {.mName = std::format("village edge, semi-detached house, {}, {} {}", half, storeys,
                                      storeys == 1 ? "storey" : "storeys"),
                 .mGroup = Group::VillageEdge,
                 .mKind = "village_edge",
                 .mRank = "village",
                 .mWidthM = 7.0,
                 .mDepthM = 11.5,
                 .mSides = sides,
                 .mLotWidthM = 10.0,
                 .mPairSide = side,
                 .mStoreys = storeys,
                 .mGapAfterM = gapM});
        }
    }
    for (const auto& [rank, storeys] : {std::pair{"village", 2}, std::pair{"small_town", 3}}) {
        asked.push_back(
            {.mName = std::format("village edge, small apartment building, {} storeys", storeys),
             .mGroup = Group::VillageEdge,
             .mKind = "village_edge",
             .mRank = rank,
             .mWidthM = 21.0,
             .mDepthM = 13.0,
             .mSides = street,
             .mLotWidthM = 27.0,
             .mCutFor = "small_apartment_building",
             .mStoreys = storeys});
    }
    for (std::size_t garage = 1; garage <= 3; ++garage) {
        asked.push_back({.mName = std::format("village edge, garage {}", garage),
                         .mGroup = Group::VillageEdge,
                         .mKind = "village_edge",
                         .mRank = "village",
                         .mPart = "garage",
                         .mWidthM = 3.0,
                         .mDepthM = 6.0,
                         .mSides = street,
                         .mGapAfterM = 4.0});
    }

    asked.push_back({.mName = "school",
                     .mGroup = Group::Public,
                     .mKind = "apartments",
                     .mAmenity = "school",
                     .mWidthM = 62.0,
                     .mDepthM = 17.0,
                     .mSides = street,
                     .mLotWidthM = 100.0,
                     .mStoreys = 3,
                     .mGapAfterM = 10.0});
    asked.push_back({.mName = "kindergarten",
                     .mGroup = Group::Public,
                     .mKind = "village_edge",
                     .mRank = "village",
                     .mAmenity = "kindergarten",
                     .mWidthM = 30.0,
                     .mDepthM = 18.0,
                     .mSides = street,
                     .mLotWidthM = 54.0,
                     .mStoreys = 2});
    return asked;
}

/// The buildings of AllAsked, each made by Make with its number.
inline std::vector<Shown> All(const RuleFile& file) {
    std::vector<Shown> shown;
    for (const Asked& one : AllAsked()) {
        shown.push_back(Make(file, one, shown.size()));
    }
    return shown;
}

/// The mesh of `shown` in `detail`, MakeWholeBuilding's by the rules of its District Kind in
/// `file`, with a new Evaluator, or its mistake.
inline Result<FacadeMesh> MeshOf(const RuleFile& file, const Shown& shown, LevelOfDetail detail) {
    return ShippedBuildings::WholeMeshOf(file, shown.mKind,
                                         {.mBuilding = shown.mBuilding,
                                          .mFacts = shown.mFacts,
                                          .mPlace = shown.mPlace,
                                          .mTownHallTurret = false,
                                          .mDetail = detail});
}

} // namespace ContemporaryBuildings
