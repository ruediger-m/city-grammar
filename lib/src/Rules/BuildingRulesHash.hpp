#pragma once

#include "Basics/WordHash.hpp"
#include "Rules/RuleFile.hpp"

// What of a Rule File the 3D buildings of a District are made from, as a hash, so that
// MakeBuildings can tell, after an edit, whose buildings it must make again (#385).

namespace CityGrammar::Detail {

/// Mixes into `hash` everything of the District Kind `kind` of `file` that making its buildings
/// reads, and nothing else:
///
/// - its choices, with their names, what they are picked once for, their `from` and their
///   results;
/// - the colours and sizes of `[kind.buildings]` that say how a building looks, and the rules of
///   Buildings with their names, in their order;
/// - `tower_top` of the first `church` line of its Amenities, and whether it has one;
/// - the value of each Slider that one of these names, where it names it.
///
/// What a District Kind takes over with `based_on` is a part of it, so that goes in too. Left out
/// are where anything stands in the file, comments, labels, the limits and step of a Slider, the
/// name of the District Kind, and what only the steps before Buildings read, whose results are in
/// the Layout: `belongs`, `streets`, `lots`, the keys of `[kind.buildings]` that Placement works
/// out, such as `storeys` and `roof`, the rules of Placement and the rest of the Amenities.
/// Precondition: `kind` is one of the District Kinds of `file`.
void AddBuildingRules(WordHash& hash, const RuleFile& file, const DistrictKind& kind);

} // namespace CityGrammar::Detail
