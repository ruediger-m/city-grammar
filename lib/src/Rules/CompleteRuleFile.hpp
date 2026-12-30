#pragma once

#include "Rules/RuleFile.hpp"

#include <CityGrammar/Result.hpp>

// Whether a Rule File that ReadRuleFile read is also complete, so that a Settlement can be made
// with it. ReadRuleFile looks at the language only; this looks at what the generation steps need,
// by the table of Techniques(). It works out no value: what only goes wrong with certain facts,
// such as a width of 0 at one Rank, still comes up while a Settlement is made.

namespace CityGrammar::Detail {

/// Checks that `file` is complete:
///
/// 1. It has at least one District Kind, and at least one of them has a `belongs` that isn't
///    empty.
/// 2. Every District Kind has `streets` and `lots`, each with a `technique` that is one plain word,
///    no choice nor a list of cases, and names a technique of Techniques() of that section.
/// 3. Every key in `streets` and `lots` is one that the technique takes, every key that it needs
///    is there, and so is the key that one has to stand beside (TechniqueKey::mWith), but not the
///    key that one can't stand beside (TechniqueKey::mNotWith).
/// 4. Every value has the right kind: a number where one has to stand, and only the words allowed
///    where a word has to. A choice counts by all its results, and a Slider is a number, which has
///    to be in percent for a percentage. A plain number, also a result of a choice, is not below
///    what the key allows, and whole where it is a count, and a percentage is from 0 to 100.
/// 5. Every District Kind has `storeys` and a rule `Lot` in `placement`, and
///    `main_buildings_per_100_m` or `main_buildings_per_hectare`. A technique that needs the first
///    (TechniqueDefinition::mNeedsPer100M) has it.
///
/// What a District Kind takes over with `based_on` counts as its own, but a mistake in it is
/// reported where it stands, under the key path of the District Kind it stands in.
///
/// Returns ErrorCode::RuleFileInvalid for the first mistake in the file, by line and then column,
/// with its key path, as ReadRuleFile does, and a message that says what is missing or wrong and
/// what would be right, with the most similar name for one that is nearly right. A missing thing
/// counts at the name of its District Kind, a missing value of a technique at its `technique`, and
/// a missing District Kind at line 1, column 1.
[[nodiscard]] Result<void> CheckComplete(const RuleFile& file) noexcept;

} // namespace CityGrammar::Detail
