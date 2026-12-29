#pragma once

#include "Rules/Evaluation.hpp"
#include "Rules/RuleFile.hpp"

#include <CityGrammar/Result.hpp>
#include <CityGrammar/RuleFiles.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <string_view>

// What the buildings of the Rule Files that ship share, which the tests of their look check and
// the GLB tools write side by side: reading a Rule File, finding a District Kind in it, and the
// places of the buildings to show.
namespace ShippedBuildings {

using CityGrammar::Result;
using CityGrammar::Detail::DistrictKind;
using CityGrammar::Detail::Place;
using CityGrammar::Detail::RuleFile;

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

} // namespace ShippedBuildings
