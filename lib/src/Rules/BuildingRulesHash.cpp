#include "Rules/BuildingRulesHash.hpp"

#include "Basics/Assert.hpp"
#include "Basics/WordHash.hpp"
#include "Rules/RuleFile.hpp"
#include "Rules/RulesHasher.hpp"

#include <algorithm>
#include <vector>

namespace CityGrammar::Detail {

namespace {

// Mixes in `tower_top` of the first `church` line of `amenities`, whose top a church's tower gets,
// and whether there is one.
void AddChurch(RulesHasher& hasher, const std::vector<AmenityDefinition>& amenities) {
    const auto church =
        std::ranges::find(amenities, AmenityKind::Church, &AmenityDefinition::mKind);
    hasher.Add(church != amenities.end());
    if (church == amenities.end()) {
        return;
    }
    // Everything but `tower_top` says how much land a church takes and where, which is in the
    // Layout, and the height of its tower is the eaves of its Footprint.
    const auto& [kind, name, position, onePer, atMost, where, when, widthM, lengthM, areaSquareM,
                 towerHeightM, towerTop] = *church;
    hasher.Add(towerTop);
}

void AddKind(RulesHasher& hasher, const DistrictKind& kind) {
    const auto& [name, position, basedOn, belongs, streets, lots, choices, mainBuildingsFit,
                 storeys, storeysAtMost, roof, roofPitch, baseHeightM, groundFloorHeightM,
                 storeyHeightM, atticHeightM, wallColour, groundFloorColour, roofColour,
                 upperRoofColour, frameColour, eavesOverhangM, plinthHeightM, windowWidthM,
                 windowHeightM, windowSillM, setBackFloorM, placementRules, buildingsRules,
                 amenities] = kind;
    // Left out: the name and where it stands, because no roll and no rule reads them; `based_on`,
    // because what it takes over is in the other fields; `belongs`, `streets`, `lots` and how many
    // Main Buildings fit, which only Growth and the Lots step read; the storeys, the roof, its
    // pitch and the four heights, which Placement works out into each Footprint
    // (Rules/BuildingValues.hpp); and the rules of Placement. What these give is in the Layout,
    // and it goes in on its side.
    hasher.Add(choices);
    for (const Cases<WordOrShares<std::size_t>>* colour :
         {&wallColour, &groundFloorColour, &roofColour, &upperRoofColour, &frameColour}) {
        hasher.Add(*colour);
    }
    for (const Cases<Calculation>* size : {&eavesOverhangM, &plinthHeightM, &windowWidthM,
                                           &windowHeightM, &windowSillM, &setBackFloorM}) {
        hasher.Add(*size);
    }
    hasher.Add(buildingsRules);
    AddChurch(hasher, amenities);
}

} // namespace

void AddBuildingRules(WordHash& hash, const RuleFile& file, const DistrictKind& kind) {
    // The Era and the Sliders go in only where a text names them, and the other District Kinds not
    // at all: a District's buildings follow only its own.
    const auto& [era, sliders, districtKinds] = file;
    CITY_GRAMMAR_ASSERT(
        std::ranges::any_of(districtKinds,
                            [&kind](const DistrictKind& one) { return &one == &kind; }),
        "the District Kind is one of the file's");
    RulesHasher hasher(hash, file);
    hasher.SetKind(kind);
    AddKind(hasher, kind);
}

} // namespace CityGrammar::Detail
