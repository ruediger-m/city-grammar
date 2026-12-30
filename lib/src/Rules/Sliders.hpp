#pragma once

#include "Rules/Facts.hpp"
#include "Rules/RuleFile.hpp"

#include <CityGrammar/Result.hpp>

#include <cstddef>
#include <span>
#include <string>
#include <string_view>
#include <vector>

// The Sliders of a Rule File while a person drags them: how the text of the file changes, and
// where in the file each Slider counts.

namespace CityGrammar::Detail {

/// The text of the Rule File `text` with the Slider `name` moved to `value`, in the Slider's unit.
///
/// Only the number of the Slider's `value` changes: comments, spaces, line ends, a byte order mark
/// and the order of the keys stay as they are. The value snaps to the nearest of `min`, every
/// `step` above it, and `max`, the higher of two that are as near, and is written as a person
/// writes it, such as `8.7`: with a point, without an exponent and without zeros at the end, and
/// with at most as many decimals as `min`, `max` and `step` need. When the file has this value
/// already, however it writes it, the text comes back as it is.
///
/// Returns the error of ReadRuleFile for a text with a mistake, and ErrorCode::OutOfRange when no
/// Slider is called `name`, with the most similar name if there is one, or when `value` isn't
/// finite.
[[nodiscard]] Result<std::string> MoveSlider(std::string_view text, std::string_view name,
                                             double value) noexcept;

/// The rules of `section` that the program starts from, in the order it carries them out: `Lot` for
/// each Lot in Section::Placement, and in Section::Buildings `StreetWall`, `CourtyardWall`,
/// `Gable`, `StreetRoof` and `CourtyardRoof` for the surfaces of each building. None in
/// Section::Lots, which has no rules.
[[nodiscard]] std::span<const std::string_view> StartRules(Section section) noexcept;

/// The District Kinds of `file` that use its Slider `slider`, an index in RuleFile::mSliders, as
/// indices in RuleFile::mDistrictKinds in file order. Empty when none uses it.
///
/// A District Kind uses a Slider when something that counts for it names it. What always counts
/// is `belongs`, `streets`, `lots`, the Amenities, and every value of `placement` and `buildings`
/// that is no rule, with their conditions and chances. A rule counts when `Lot` in `placement`, or
/// `StreetWall`, `CourtyardWall`, `Gable`, `StreetRoof` or `CourtyardRoof` in `buildings`, reaches
/// it, also through other rules, whether or not its conditions can be true. A choice counts when
/// something that counts names it. A choice can't name another choice, as RuleFile.cpp checks.
[[nodiscard]] std::vector<std::size_t> DistrictKindsUsing(const RuleFile& file,
                                                          std::size_t slider) noexcept;

/// Whether something that counts in any District Kind of `file`, as DistrictKindsUsing says, asks
/// about the fact `region`.
[[nodiscard]] bool AsksAboutRegion(const RuleFile& file) noexcept;

} // namespace CityGrammar::Detail
