#pragma once

#include "Layout/Surroundings.hpp"

#include <CityGrammar/Settlement.hpp>
#include <CityGrammar/Surroundings.hpp>

#include <cstdint>
#include <optional>

// What the library and the tests see of the public Surroundings that its hosts don't: the
// Surroundings of Layout/Surroundings.hpp that they hold.

namespace CityGrammar::Detail {

/// Makes the public Surroundings, and reads what they hold, for the library's own code.
struct SurroundingsAccess {
    /// Public Surroundings that hold `grown`, grown from the Layout whose HashLayout is
    /// `layoutHash`, or none when it is std::nullopt.
    [[nodiscard]] static CityGrammar::Surroundings Make(std::optional<Surroundings> grown,
                                                        std::uint64_t layoutHash);

    /// What `surroundings` hold, to draw with `settlement`, or null when it is null, has none or
    /// was moved from. The result lives as long as `surroundings` does and isn't changed.
    /// Precondition: `surroundings`, when there are any, were grown from a Layout equal to that of
    /// `settlement`: passing those of another Settlement is a mistake of the host.
    [[nodiscard]] static const Surroundings* Of(const CityGrammar::Surroundings* surroundings,
                                                const Settlement& settlement) noexcept;
};

} // namespace CityGrammar::Detail
