#pragma once

#include "Facades/Facade.hpp"
#include "Facades/WholeBuilding.hpp"
#include "Roofs/RoofProfiles.hpp"
#include "Rules/BuildingLook.hpp"
#include "Rules/BuildingValues.hpp"
#include "Rules/Evaluation.hpp"
#include "Rules/Facts.hpp"
#include "Rules/RuleFile.hpp"

#include <CityGrammar/Result.hpp>
#include <CityGrammar/RuleFiles.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <utility>

// What the buildings of the Rule Files that ship share, which the tests of their look check and
// the GLB tools write side by side: reading a Rule File, finding a District Kind in it, the places
// of the buildings to show, their facts, and their look and mesh by the rules of their District
// Kind.
namespace ShippedBuildings {

using CityGrammar::Result;
using CityGrammar::Detail::BuildingLook;
using CityGrammar::Detail::BuildingValues;
using CityGrammar::Detail::DistrictKind;
using CityGrammar::Detail::Evaluator;
using CityGrammar::Detail::FacadeMesh;
using CityGrammar::Detail::FactValues;
using CityGrammar::Detail::Place;
using CityGrammar::Detail::RuleFile;
using CityGrammar::Detail::WholeBuilding;
using CityGrammar::Detail::WholeBuildingInput;

/// The seed of every building.
inline constexpr std::uint64_t kSeed = 7;

/// The text of the Rule File of the Era `era` that ships, built into the library, or nothing when
/// none does.
inline std::string_view ShippedText(std::string_view era) {
    for (const CityGrammar::BuiltInRuleFile& file : CityGrammar::BuiltInRuleFiles()) {
        if (file.mEra == era) {
            return file.mText;
        }
    }
    return {};
}

/// The Rule File of the Era `era` that ships, read, or its mistake.
inline Result<RuleFile> ReadShipped(std::string_view era) {
    return CityGrammar::Detail::ReadRuleFile(ShippedText(era));
}

/// The index of the District Kind called `name` in `file`, which has it.
inline std::size_t KindIndex(const RuleFile& file, std::string_view name) {
    const auto found = std::ranges::find(file.mDistrictKinds, name, &DistrictKind::mName);
    return static_cast<std::size_t>(found - file.mDistrictKinds.begin());
}

/// The place of attempt `attempt` at the building to show numbered `index`. Each building and each
/// attempt at it has a key of its own, so that adding a building to show changes no other, and none
/// is that of a WholeBuildings::BuildingPlace.
inline Place CasePlace(std::size_t index, std::size_t attempt) {
    const std::uint64_t key = CityGrammar::Detail::KeyOfRepeatedPart(0, index + 1, attempt);
    return Place{.mBuilding = key, .mPiece = key};
}

/// Where a building to show stands that takes no room in its row, such as a side wing behind its
/// Main Building: east and north of the zero point of the last building before it that takes room,
/// in metres.
struct Behind {
    double mEastM = 0.0;
    double mNorthM = 0.0;
};

/// What a building to show, of the part `part` and the Amenity `amenity`, `depthM` deep and at a
/// corner when `corner` holds, is.
struct BuildingKind {
    std::string mPart;
    std::string mAmenity;
    double mDepthM = 0.0;
    bool mCorner = false;
};

/// The facts of Buildings for a whole building of `kind` with `values`: the facts of its Settlement
/// and street, `settlement`, and those of the building.
inline FactValues BuildingFacts(FactValues settlement, const BuildingKind& kind,
                                const BuildingValues& values) {
    settlement.Set("building.storeys", static_cast<double>(values.mStoreys));
    settlement.Set("building.eaves_height", values.mEavesHeightM);
    settlement.Set("building.corner", kind.mCorner);
    settlement.Set("building.roof", std::string(CityGrammar::Detail::RoofName(values.mRoof)));
    settlement.Set("building.part", kind.mPart);
    settlement.Set("building.amenity", kind.mAmenity);
    settlement.Set("building.base_height", values.mBaseHeightM);
    settlement.Set("building.ground_floor_height", values.mGroundFloorHeightM);
    settlement.Set("building.storey_height", values.mStoreyHeightM);
    settlement.Set("building.depth", kind.mDepthM);
    return settlement;
}

/// What a building with `facts` at `place` looks like by the rules of the District Kind called
/// `kind` in `file`, with a new Evaluator.
inline BuildingLook LookOf(const RuleFile& file, std::string_view kind, const FactValues& facts,
                           const Place& place) {
    const std::size_t index = KindIndex(file, kind);
    Evaluator evaluator(file, index, kSeed);
    return CityGrammar::Detail::WorkOutBuildingLook(evaluator, file.mDistrictKinds.at(index), facts,
                                                    place);
}

/// The mesh of the whole building `input`, MakeWholeBuilding's by the rules of the District Kind
/// called `kind` in `file`, with a new Evaluator, or its mistake.
inline Result<FacadeMesh> WholeMeshOf(const RuleFile& file, std::string_view kind,
                                      const WholeBuildingInput& input) {
    const std::size_t index = KindIndex(file, kind);
    Evaluator evaluator(file, index, kSeed);
    Result<WholeBuilding> made =
        CityGrammar::Detail::MakeWholeBuilding(input, evaluator, file.mDistrictKinds.at(index));
    if (!made.has_value()) {
        return CityGrammar::Unexpected(std::move(made).error());
    }
    return std::move(made).value().mMesh;
}

} // namespace ShippedBuildings
