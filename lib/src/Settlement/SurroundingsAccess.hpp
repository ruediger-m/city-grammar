#pragma once

#include "Layout/Surroundings.hpp"

#include <CityGrammar/Surroundings.hpp>

#include <optional>

// What the library and the tests see of the public Surroundings that its hosts don't: the
// Surroundings of Layout/Surroundings.hpp that they hold.

namespace CityGrammar::Detail {

/// Makes the public Surroundings, and reads what they hold, for the library's own code.
struct SurroundingsAccess {
    /// Public Surroundings that hold `grown`, or none when it is std::nullopt.
    [[nodiscard]] static CityGrammar::Surroundings Make(std::optional<Surroundings> grown);

    /// What `surroundings` hold, or null when it is null, has none or was moved from. The result
    /// lives as long as `surroundings` does and isn't changed.
    [[nodiscard]] static const Surroundings*
    Of(const CityGrammar::Surroundings* surroundings) noexcept;
};

} // namespace CityGrammar::Detail
