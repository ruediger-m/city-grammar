#pragma once

#include <cstddef>
#include <optional>
#include <span>
#include <string>
#include <string_view>

namespace CityGrammar::Detail {

/// The edit distance between two UTF-8 texts, counted in code points: how many code points have to
/// be inserted, deleted or replaced, or pairs of neighbouring ones swapped, to turn one into the
/// other, where no code point is edited twice (optimal string alignment). Distances above
/// `limit` all come back as `limit + 1`, which keeps long texts fast. Invalid UTF-8 counts byte by
/// byte from its first bad byte on.
[[nodiscard]] std::size_t EditDistance(std::string_view first, std::string_view second,
                                       std::size_t limit) noexcept;

/// The candidate that `name` most likely misspells, for a message such as "Did you mean `Yard`?".
/// A candidate qualifies when its EditDistance to `name` is at most 2 and less than the number of
/// code points in `name`. The nearest wins, and of equally near ones the first in byte order.
/// std::nullopt when none qualifies.
[[nodiscard]] std::optional<std::string_view>
SuggestName(std::string_view name, std::span<const std::string_view> candidates) noexcept;

/// `message` with ". Did you mean `<suggestion>`?" after it, or as it is when `suggestion` is
/// std::nullopt, as SuggestName gives it.
[[nodiscard]] std::string WithSuggestion(std::string message,
                                         std::optional<std::string_view> suggestion) noexcept;

} // namespace CityGrammar::Detail
