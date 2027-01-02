#pragma once

#include "Growth/Phases.hpp"
#include "Layout/Layout.hpp"
#include "Layout/PhaseEnds.hpp"
#include "Settlement/PhaseKeys.hpp"

#include <CityGrammar/Settlement.hpp>
#include <CityGrammar/SettlementSettings.hpp>

#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

// Which Phases of the last Settlement an edit takes over whole, and of which more it takes over
// the first half, its Growth, Streets and Blocks, because nothing that they were made from has
// changed; and what MakeSettlement keeps so that it can tell.

namespace CityGrammar::Detail {

/// How many Phases, counted from the first, a Settlement made from `settings`, whose Phases
/// resolve to `phases` with the keys `keys` (KeysOfPhases), can take over whole from `last`, a
/// Settlement that MakeSettlement made: 0 when `last` is null.
///
/// Phase p is kept whole when every Phase before it is, and all of this is the same as when `last`
/// was made: the seed, whether it is a Borough, the Region, the river and the railway of the
/// settings; the resolved Phase, apart from the place of its Rule File among the texts
/// (ResolvedPhase::mRuleFile), since its Era is there by name; and what either half of it reads of
/// the Rule Files (PhaseKeys::mWhole). The texts themselves may differ. What it reads of the Layout
/// of the Phases before it is then the same too.
///
/// It keeps none when the origin of `last` (SettlementOrigin) doesn't say, for each Phase of
/// `last`, how it was resolved, its keys, and how long each list of the Layout was after each of
/// its halves, with the last of those the lengths of `last` now, as for a Settlement that
/// MakeSettlement didn't make. Precondition: `keys` has an element for each of `phases`, and `last`
/// was not moved from.
[[nodiscard]] std::size_t KeptPhases(const Settlement* last, const SettlementSettings& settings,
                                     std::span<const ResolvedPhase> phases,
                                     std::span<const PhaseKeys> keys);

/// What an edit takes over whole from the last Settlement.
struct TakenOver {
    /// How many Phases, from the first, it takes over.
    std::size_t mKept = 0;
    /// The Layout after the last of them; empty when it takes over none.
    Layout mLayout = {};
    /// How long each list of the Layout was after each of them (SettlementOrigin::mPhaseEnds).
    std::vector<PhaseEnd> mPhaseEnds = {};
    /// How long each list was after the first half of each of them
    /// (SettlementOrigin::mFirstHalfEnds).
    std::vector<PhaseEnd> mFirstHalfEnds = {};
    /// PhaseKeys::mOlderReads of each of them, as `last` keeps it.
    std::vector<std::uint64_t> mOlderReads = {};
};

/// The Phases that a Settlement made as KeptPhases says takes over whole from `last`, with the
/// Layout after the last of them, a copy of the start of each list of the Layout of `last`, which
/// stays as it is. Preconditions as KeptPhases'.
[[nodiscard]] TakenOver TakeOverPhases(const Settlement* last, const SettlementSettings& settings,
                                       std::span<const ResolvedPhase> phases,
                                       std::span<const PhaseKeys> keys);

/// Whether Phase `phase` of a Settlement made from `settings`, resolved to `resolved`, with the
/// keys `keys`, can take over the first half of the same Phase of `last`, as KeptPhases says for a
/// whole Phase, but with what its first half reads of the Rule Files (PhaseKeys::mFirstHalf) and of
/// the Layout before it (PhaseKeys::mOlderReads) in place of PhaseKeys::mWhole. The caller checks
/// that the first half of every Phase before it is kept. Preconditions as KeptPhases'.
[[nodiscard]] bool KeepsFirstHalf(const Settlement* last, const SettlementSettings& settings,
                                  std::size_t phase, const ResolvedPhase& resolved,
                                  const PhaseKeys& keys);

/// Adds the first half of Phase `phase` of `last` to `layout`, which holds the Phases before it,
/// made again, and returns true. What it adds goes at the ends of the lists of `layout`, and each
/// index in it moves along with what it names. It names only what a first half made, or what the
/// second half of a Phase taken over whole made: anything else returns false, with `layout` as it
/// was.
///
/// `keptWhole` is how many Phases were taken over whole (TakeOverPhases), and `phaseEnds` and
/// `firstHalfEnds` say how long each list of `layout` was after each half of the Phases before
/// `phase`. Preconditions: KeepsFirstHalf holds for `phase`, and for every Phase before it from
/// `keptWhole` on, whose first halves were taken over, and `phaseEnds` and `firstHalfEnds` have an
/// element for each Phase before `phase`.
[[nodiscard]] bool TakeOverFirstHalf(Layout& layout, const Settlement& last, std::size_t phase,
                                     std::size_t keptWhole, std::span<const PhaseEnd> phaseEnds,
                                     std::span<const PhaseEnd> firstHalfEnds);

} // namespace CityGrammar::Detail
