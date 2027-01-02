#pragma once

#include "Basics/WordHash.hpp"
#include "Rules/RuleFile.hpp"

// What of a Rule File the steps of a Phase read, as hashes, so that MakeSettlement can tell, after
// an edit, which Phases, or which streets and Blocks, it can keep (Settlement/PhaseKeys.hpp).

namespace CityGrammar::Detail {

/// Mixes into `hash` everything of `file` that the first half of a Phase reads, its Growth, Streets
/// and Blocks, and nothing else: the Era, and for each District Kind in its order its name,
/// `belongs`, `streets`, how many Main Buildings fit, whether the short sides of its Blocks get no
/// Lots (ShortSidesGetNoLots), whether its Blocks stay whole (CutsWholeBlocks), all of its `lots`
/// when they are cut by draws (CutByDraws), since Growth then counts its Main Buildings by its Lots
/// (ADR 0010), and its Amenities without `tower_top`; each choice that one of these names, where it
/// names it; and the value of each Slider that one of these or such a choice names, where it names
/// it.
///
/// What a District Kind takes over with `based_on` is a part of it, so that goes in too. Left out
/// are where anything stands in the file, comments, labels, the limits and step of a Slider, a
/// Slider or a choice that none of these names, the rest of any other `lots`, and what only
/// Placement or the 3D buildings read: the keys of `[kind.placement]` and `[kind.buildings]`, their
/// rules, and `tower_top`.
void AddFirstHalfRules(WordHash& hash, const RuleFile& file);

/// Mixes into `hash` everything of `file` that either half of a Phase reads, and nothing else:
/// what AddFirstHalfRules mixes in, all of `lots`, all choices, the storeys, the roof, its pitch
/// and the four heights, which Placement works out into each Footprint, and the rules of Placement.
/// Left out are what AddFirstHalfRules leaves out but these, so what only the 3D buildings read:
/// the colours and sizes of `[kind.buildings]` that say how a building looks, its rules and
/// `tower_top` (AddBuildingRules in Rules/BuildingRulesHash.hpp).
void AddPhaseRules(WordHash& hash, const RuleFile& file);

} // namespace CityGrammar::Detail
