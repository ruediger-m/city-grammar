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
#include <utility>
#include <variant>
#include <vector>

// Buildings as a Rule File that ships says they look, with the heights, storeys and roofs of its
// `placement`: what the tests of the look of each Era and the GLB tools that write them side by
// side share. tests/unit/Facades/PreIndustrialBuildings.hpp and GruenderzeitBuildings.hpp say which
// buildings each Era shows.
namespace EraBuildings {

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
using CityGrammar::Detail::RoofKind;
using CityGrammar::Detail::RuleFile;
using CityGrammar::Detail::WholeBuilding;
using WholeBuildings::BuildingPlace;

/// The seed of every building.
inline constexpr std::uint64_t kSeed = 7;

/// The text of the Rule File of `era` that ships, built into the library, or nothing when there is
/// none.
inline std::string_view ShippedText(std::string_view era) {
    for (const CityGrammar::BuiltInRuleFile& file : CityGrammar::BuiltInRuleFiles()) {
        if (file.mEra == era) {
            return file.mText;
        }
    }
    return {};
}

/// The Rule File of `era` that ships, read, or its mistake.
inline Result<RuleFile> ReadShipped(std::string_view era) {
    return CityGrammar::Detail::ReadRuleFile(ShippedText(era));
}

/// The index of the District Kind called `name` in `file`, which has it.
inline std::size_t KindIndex(const RuleFile& file, std::string_view name) {
    const auto found = std::ranges::find(file.mDistrictKinds, name, &DistrictKind::mName);
    return static_cast<std::size_t>(found - file.mDistrictKinds.begin());
}

/// Where a building stands that takes no room in its row, such as a side wing behind its Main
/// Building: east and north of the zero point of the last building before it that takes room, in
/// metres.
struct Behind {
    double mEastM = 0.0;
    double mNorthM = 0.0;
};

/// A building to show and to check.
struct Shown {
    std::string mName;
    /// The row it is shown in, which names its pictures, such as "village": a constant, which
    /// outlives it.
    std::string_view mGroup = {};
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
    /// For a building behind another, where it stands; none for one that takes room in its row.
    std::optional<Behind> mBehind = std::nullopt;
};

/// Gives `shown` `storeys`, a ground floor `groundFloorM` high, the others `storeyM`, and eaves
/// as high as they then reach, with `atticM` more above the top storey.
inline void SetStoreys(Shown& shown, int storeys, double groundFloorM, double storeyM,
                       double atticM = 0.0) {
    const double baseM = std::get<double>(shown.mFacts.Get("building.base_height"));
    const double eavesM =
        baseM + groundFloorM + (storeyM * static_cast<double>(storeys - 1)) + atticM;
    shown.mFacts.Set("building.storeys", static_cast<double>(storeys));
    shown.mFacts.Set("building.ground_floor_height", groundFloorM);
    shown.mFacts.Set("building.storey_height", storeyM);
    shown.mFacts.Set("building.eaves_height", eavesM);
    shown.mBuilding.mEavesM = eavesM;
}

/// How a building to show is placed: its District Kind, the Rank, its part and Amenity, its
/// outline of `widthM` along the street, to the south, and `depthM`, where its edges stand, and
/// the storeys and roof it should have, or none for any.
struct Asked {
    std::string mName;
    std::string_view mGroup = {};
    std::string mKind;
    std::string mPart = "main_building";
    std::string mAmenity = "none";
    double mWidthM = 10.0;
    double mDepthM = 8.0;
    std::vector<EdgeSide> mSides = ExampleBuildings::StreetFirst(4);
    std::optional<std::int32_t> mStoreys = std::nullopt;
    std::optional<RoofKind> mRoof = std::nullopt;
    std::string mRank = "small_town";
    /// The fact `building.corner`.
    bool mCorner = false;
    bool mTurret = false;
    double mGapAfterM = 5.0;
    std::optional<Behind> mBehind = std::nullopt;
};

/// The facts of the Settlement and the street that Placement and Buildings share: a Settlement of
/// `rank`, on a Main Street.
inline FactValues SettlementFacts(const std::string& rank) {
    FactValues facts;
    facts.Set("rank", rank);
    facts.Set("region", std::string("centre_and_south"));
    facts.Set("centre.distance", 60.0);
    facts.Set("phase.main_buildings", 120.0);
    facts.Set("street.main", true);
    return facts;
}

/// The facts of Placement that `asked` has.
inline FactValues PlacementFacts(const Asked& asked) {
    FactValues facts = SettlementFacts(asked.mRank);
    facts.Set("street.width", 9.0);
    facts.Set("lot.width", asked.mWidthM);
    facts.Set("lot.depth", 32.0);
    facts.Set("lot.amenity", asked.mAmenity);
    return facts;
}

/// The facts of Buildings for a whole building with `values`, as `asked`.
inline FactValues BuildingFacts(const Asked& asked, const BuildingValues& values) {
    FactValues facts = SettlementFacts(asked.mRank);
    facts.Set("building.storeys", static_cast<double>(values.mStoreys));
    facts.Set("building.eaves_height", values.mEavesHeightM);
    facts.Set("building.corner", asked.mCorner);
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

/// CasePlace, on a Block and a Lot of its own too, so that a Choice per Lot, such as the storeys of
/// all buildings of a Lot, is rolled again for each attempt.
inline Place CaseLotPlace(std::size_t index, std::size_t attempt) {
    Place place = CasePlace(index, attempt);
    place.mBlock = index + 1;
    place.mLot = attempt;
    return place;
}

/// Where attempt `attempt` at the building to show numbered `index` is.
using PlaceOf = Place (*)(std::size_t index, std::size_t attempt);

/// The building of `asked`, numbered `index`, with the heights, storeys and roof that `placement`
/// of `file` gives it at the first place of `placeOf` for `index` that gives it the storeys and the
/// roof it should have.
inline Shown Make(const RuleFile& file, const Asked& asked, std::size_t index,
                  PlaceOf placeOf = CasePlace) {
    const std::size_t kind = KindIndex(file, asked.mKind);
    const FactValues placement = PlacementFacts(asked);
    BuildingValues values;
    Place place;
    // A quarter or more of all attempts give each number of storeys and each roof asked for, so 200
    // are far more than enough.
    for (std::size_t attempt = 0; attempt < 200; ++attempt) {
        place = placeOf(index, attempt);
        values = CityGrammar::Detail::WorkOutBuildingValues(file, kind, kSeed, placement,
                                                            asked.mPart, place);
        if ((!asked.mStoreys.has_value() || values.mStoreys == *asked.mStoreys) &&
            (!asked.mRoof.has_value() || values.mRoof == *asked.mRoof)) {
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
                 .mTurret = asked.mTurret,
                 .mChurch = std::nullopt,
                 .mGapAfterM = asked.mGapAfterM,
                 .mBehind = asked.mBehind};
}

/// The church of `kind`, `church`, as the building to show numbered `index` in the row `group`.
inline Shown ShownChurch(const std::string& name, std::string_view group, const std::string& kind,
                         Church church, std::size_t index) {
    const Asked asked{.mName = name, .mGroup = group, .mKind = kind, .mAmenity = "church"};
    const BuildingValues values{.mStoreys = 1,
                                .mRoof = RoofKind::Gabled,
                                .mRoofPitch = 1.15,
                                .mBaseHeightM = 0.0,
                                .mGroundFloorHeightM = 6.0,
                                .mStoreyHeightM = 6.0,
                                .mAtticHeightM = 0.0,
                                .mEavesHeightM = 6.0};
    return Shown{.mName = name,
                 .mGroup = group,
                 .mKind = kind,
                 .mBuilding = {},
                 .mFacts = BuildingFacts(asked, values),
                 .mPlace = CasePlace(index, 0),
                 .mTurret = false,
                 .mChurch = std::move(church),
                 .mGapAfterM = 8.0};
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

} // namespace EraBuildings
