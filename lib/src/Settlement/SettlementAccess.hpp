#pragma once

#include "Layout/Layout.hpp"
#include "Rules/RuleFile.hpp"

#include <CityGrammar/Settlement.hpp>
#include <CityGrammar/SettlementSettings.hpp>

#include <vector>

// What the library and the tests see of a Settlement that its hosts don't: its Layout, and what it
// was made from.

namespace CityGrammar::Detail {

/// What a Settlement was made from, which it keeps beside its Layout, so that it can be exported
/// later.
struct SettlementOrigin {
    /// The settings it was made from.
    SettlementSettings mSettings = {};
    /// The Rule Files it was made from, as they were read, in the order they were passed in.
    std::vector<RuleFile> mRuleFiles = {};
    /// For each Phase, in the order of Layout::mPhases, whether its Rule File is the built-in one
    /// of its Era, byte for byte.
    std::vector<bool> mBuiltInRuleFile = {};
};

/// The Phases that a host learns of from `layout`, in the order of Layout::mPhases: each with its
/// Era, its Rank, which is a word of the fact `rank`, the District Kinds of its Districts in their
/// order, and the Main Buildings it asked for and made. Precondition: each District names a Phase
/// of the Layout.
[[nodiscard]] std::vector<SettlementPhase> PhasesOf(const Layout& layout);

/// Makes Settlements, and reads their Layouts, for the library's own code.
struct SettlementAccess {
    /// A Settlement that keeps `layout`, whose Phases are those PhasesOf gives, and `origin`.
    [[nodiscard]] static Settlement Make(Layout layout, SettlementOrigin origin = {});

    /// The Layout of `settlement`. Precondition: it was not moved from.
    [[nodiscard]] static const Layout& LayoutOf(const Settlement& settlement) noexcept;

    /// What `settlement` was made from. Precondition: it was not moved from.
    [[nodiscard]] static const SettlementOrigin& OriginOf(const Settlement& settlement) noexcept;
};

/// The Layout of `settlement`, for tests. Precondition: it was not moved from.
[[nodiscard]] inline const Layout& LayoutOf(const Settlement& settlement) noexcept {
    return SettlementAccess::LayoutOf(settlement);
}

} // namespace CityGrammar::Detail
