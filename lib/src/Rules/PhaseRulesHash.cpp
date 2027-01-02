#include "Rules/PhaseRulesHash.hpp"

#include "Basics/WordHash.hpp"
#include "Rules/RuleFile.hpp"
#include "Rules/RulesHasher.hpp"

#include <cstdint>
#include <optional>
#include <vector>

namespace CityGrammar::Detail {

namespace {

// Which half of a Phase a hash is of.
enum class Halves : std::uint8_t {
    First,
    Both,
};

void AddBelongs(RulesHasher& hasher, const std::vector<BelongsCase>& belongs) {
    hasher.Add(static_cast<std::uint64_t>(belongs.size()));
    for (const BelongsCase& belongsCase : belongs) {
        const auto& [when, share] = belongsCase;
        hasher.Add(when);
        hasher.Add(share);
    }
}

void AddFit(RulesHasher& hasher, const std::optional<MainBuildingsFit>& fit) {
    hasher.Add(fit.has_value());
    if (fit.has_value()) {
        const auto& [per, count] = *fit;
        hasher.Add(per);
        hasher.Add(count);
    }
}

void AddKind(RulesHasher& hasher, const DistrictKind& kind, Halves halves) {
    const auto& [name, position, basedOn, belongs, streets, lots, choices, mainBuildingsFit,
                 storeys, storeysAtMost, roof, roofPitch, baseHeightM, groundFloorHeightM,
                 storeyHeightM, atticHeightM, wallColour, groundFloorColour, roofColour,
                 upperRoofColour, frameColour, eavesOverhangM, plinthHeightM, windowWidthM,
                 windowHeightM, windowSillM, setBackFloorM, placementRules, buildingsRules,
                 amenities] = kind;
    // Left out: where its name stands, which only points at the file; `based_on`, because what it
    // takes over is in the other fields; and what only the 3D buildings read, the colours, the six
    // sizes and the rules of Buildings. The name goes in, since the Districts and the rolls name
    // their District Kind by it.
    hasher.SetKind(kind);
    hasher.Add(name);
    AddBelongs(hasher, belongs);
    hasher.Add(streets);
    AddFit(hasher, mainBuildingsFit);
    hasher.Add(static_cast<std::uint64_t>(amenities.size()));
    for (const AmenityDefinition& amenity : amenities) {
        hasher.Add(amenity);
    }
    if (halves == Halves::First) {
        // Of `lots`, Growth and the estimate of its Main Buildings read only whether the short
        // sides get none, but where they are cut by draws, the estimate cuts them and counts them
        // (ADR 0010), so then all of it goes in. The cutting of the corners of the Blocks reads
        // only whether they stay whole. The choices go in where the texts here name them
        // (ChoiceNames::ByDefinition).
        hasher.Add(ShortSidesGetNoLots(kind));
        hasher.Add(CutsWholeBlocks(kind));
        const bool byDraws = CutByDraws(kind);
        hasher.Add(byDraws);
        if (byDraws) {
            hasher.Add(lots);
        }
        return;
    }
    hasher.Add(lots);
    hasher.Add(choices);
    hasher.Add(storeys);
    hasher.Add(storeysAtMost);
    hasher.Add(roof);
    hasher.Add(roofPitch);
    hasher.Add(baseHeightM);
    hasher.Add(groundFloorHeightM);
    hasher.Add(storeyHeightM);
    hasher.Add(atticHeightM);
    hasher.Add(placementRules);
}

void AddFile(WordHash& hash, const RuleFile& file, Halves halves) {
    // The Sliders go in only where a text names them.
    const auto& [era, sliders, districtKinds] = file;
    RulesHasher hasher(hash, file,
                       halves == Halves::First ? ChoiceNames::ByDefinition : ChoiceNames::ByNumber);
    hasher.Add(era);
    hasher.Add(static_cast<std::uint64_t>(districtKinds.size()));
    for (const DistrictKind& kind : districtKinds) {
        AddKind(hasher, kind, halves);
    }
}

} // namespace

void AddFirstHalfRules(WordHash& hash, const RuleFile& file) {
    AddFile(hash, file, Halves::First);
}

void AddPhaseRules(WordHash& hash, const RuleFile& file) {
    AddFile(hash, file, Halves::Both);
}

} // namespace CityGrammar::Detail
