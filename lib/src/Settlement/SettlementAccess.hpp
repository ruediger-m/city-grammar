#pragma once

#include "Layout/Layout.hpp"

#include <CityGrammar/Settlement.hpp>

#include <vector>

// What the library and the tests see of a Settlement that its hosts don't: its Layout.

namespace CityGrammar::Detail {

/// The Phases that a host learns of from `layout`, in the order of Layout::mPhases: each with its
/// Era, its Rank, which is a word of the fact `rank`, the District Kinds of its Districts in their
/// order, and the Main Buildings it asked for and made. Precondition: each District names a Phase
/// of the Layout.
[[nodiscard]] std::vector<SettlementPhase> PhasesOf(const Layout& layout);

/// Makes Settlements, and reads their Layouts, for the library's own code.
struct SettlementAccess {
    /// A Settlement that keeps `layout`, whose Phases are those PhasesOf gives.
    [[nodiscard]] static Settlement Make(Layout layout);

    /// The Layout of `settlement`. Precondition: it was not moved from.
    [[nodiscard]] static const Layout& LayoutOf(const Settlement& settlement) noexcept;
};

/// The Layout of `settlement`, for tests. Precondition: it was not moved from.
[[nodiscard]] inline const Layout& LayoutOf(const Settlement& settlement) noexcept {
    return SettlementAccess::LayoutOf(settlement);
}

} // namespace CityGrammar::Detail
