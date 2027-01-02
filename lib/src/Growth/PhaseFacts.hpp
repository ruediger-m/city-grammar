#pragma once

#include "Growth/Phases.hpp"
#include "Layout/LotsFacts.hpp"
#include "Rules/Facts.hpp"

#include <string>

// The facts of a resolved Phase that Lots and Placement read, apart from Growth/Phases.hpp, whose
// includers can't all see PhaseFacts.

namespace CityGrammar::Detail {

/// The facts of `phase` that Lots and Placement read: its Rank, its Region and the Main Buildings
/// it and the whole Settlement ask for.
[[nodiscard]] inline PhaseFacts PhaseFactsOf(const ResolvedPhase& phase) {
    return {.mRank = std::string(RankWord(phase.mRank)),
            .mRegion = std::string(RegionWord(phase.mRegion)),
            .mMainBuildings = static_cast<double>(phase.mMainBuildings),
            .mSettlementMainBuildings = static_cast<double>(phase.mSettlementMainBuildings)};
}

} // namespace CityGrammar::Detail
