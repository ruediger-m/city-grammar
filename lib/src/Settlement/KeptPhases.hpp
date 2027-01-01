#pragma once

#include "Growth/Phases.hpp"
#include "Layout/Layout.hpp"
#include "Layout/PhaseEnds.hpp"

#include <CityGrammar/Settlement.hpp>
#include <CityGrammar/SettlementSettings.hpp>

#include <cstddef>
#include <span>
#include <string>
#include <string_view>
#include <vector>

// Which Phases of the last Settlement an edit takes over, because nothing that they were made from
// has changed, and what MakeSettlement keeps so that it can tell.

namespace CityGrammar::Detail {

/// How many Phases, counted from the first, a Settlement made from `settings`, whose Phases
/// resolve to `phases`, with the Rule Files whose texts are `texts`, can take over from `last`, a
/// Settlement that MakeSettlement made: 0 when `last` is null.
///
/// Phase p is kept when every Phase before it is, and all of this is the same as when `last` was
/// made: the seed, whether it is a Borough, the Region, the river and the railway of the settings;
/// the resolved Phase, apart from the place of its Rule File among the texts
/// (ResolvedPhase::mRuleFile), since its Era is there by name; and the text of its Era's Rule File,
/// byte for byte. A Phase also reads the Rule Files of older Eras, whose texts the Phases before it
/// have checked.
///
/// It keeps none when the origin of `last` (SettlementOrigin) doesn't say, for each Phase of
/// `last`, how it was resolved and how long each list of the Layout was after it, with the last of
/// those the lengths of `last` now, as for a Settlement that MakeSettlement didn't make.
/// Precondition: each Phase of `phases` names a text of `texts`, and `last` was not moved from.
[[nodiscard]] std::size_t KeptPhases(const Settlement* last, const SettlementSettings& settings,
                                     std::span<const ResolvedPhase> phases,
                                     std::span<const std::string_view> texts);

/// What an edit takes over from the last Settlement.
struct TakenOver {
    /// How many Phases, from the first, it takes over.
    std::size_t mKept = 0;
    /// The Layout after the last of them; empty when it takes over none.
    Layout mLayout = {};
    /// How long each list of the Layout was after each of them (SettlementOrigin::mPhaseEnds).
    std::vector<PhaseEnd> mPhaseEnds = {};
};

/// The Phases that a Settlement made as KeptPhases says takes over from `last`, with the Layout
/// after the last of them, a copy of the start of each list of the Layout of `last`, which stays
/// as it is. Preconditions as KeptPhases'.
[[nodiscard]] TakenOver TakeOverPhases(const Settlement* last, const SettlementSettings& settings,
                                       std::span<const ResolvedPhase> phases,
                                       std::span<const std::string_view> texts);

/// The texts of `texts` that one of `phases` builds by, in their order, and empty strings for the
/// others, for SettlementOrigin::mRuleFileTexts. Precondition: each Phase of `phases` names a text
/// of `texts`.
[[nodiscard]] std::vector<std::string> TextsOfPhases(std::span<const ResolvedPhase> phases,
                                                     std::span<const std::string_view> texts);

} // namespace CityGrammar::Detail
