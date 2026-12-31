#pragma once

#include "Layout/Layout.hpp"
#include "Rules/Evaluation.hpp"
#include "Rules/RuleFile.hpp"

#include <CityGrammar/SettlementSettings.hpp>

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string_view>

// What the Amenities of the Centre and those of later Phases work their lines of `amenities` out
// with: the facts for everywhere of a Phase, and the Evaluator of a District Kind.

namespace CityGrammar::Detail {

/// The Main Buildings that the Phases of `layout` up to Phase `phase`, that one included, asked
/// for (Phase::mMainBuildingsAsked), added up in Phase order. Phases that `layout` lacks add
/// nothing.
[[nodiscard]] double SettlementMainBuildingsUpTo(const Layout& layout,
                                                 std::uint32_t phase) noexcept;

/// The facts for everywhere (EverywhereFacts) of Phase `phase` of `layout`: with its Rank, Region
/// `region`, the Main Buildings it asked for and those that it and the Phases before it asked for
/// (SettlementMainBuildingsUpTo). A Rank that is no word of the fact counts as a village.
/// Precondition: `phase` indexes a Phase of `layout`.
[[nodiscard]] FactValues PhaseFacts(const Layout& layout, std::uint32_t phase, Region region);

/// The facts and the Evaluator that the lines of `amenities` of one District are worked out with:
/// the facts for everywhere (EverywhereFacts) of the District's Phase, with its Rank, the Region
/// of the settings, the Main Buildings the Phase asked for and those that it and the Phases before
/// it asked for (SettlementMainBuildingsUpTo), and the Choices rolled with the seed of the
/// settings at the place of the District.
class AmenityValues {
public:
    /// The values of District `district` of `layout`, whose District Kind is `kind` of `file`. A
    /// Rank that is no word of the fact counts as a village. Preconditions: `district` indexes a
    /// District of `layout`, whose Phase indexes a Phase of it, and `kind` a District Kind of
    /// `file`.
    AmenityValues(const Layout& layout, std::uint32_t district, const RuleFile& file,
                  std::size_t kind, const SettlementSettings& settings);

    /// Whether the line `amenity` holds: it has no `when`, or its `when` holds.
    [[nodiscard]] bool Holds(const AmenityDefinition& amenity);

    /// The first number above 0, and finite, that a case of `cases` that applies gives, the rule
    /// named `key` for its rolls; none when no case gives one.
    [[nodiscard]] std::optional<double> Number(const Cases<Calculation>& cases,
                                               std::string_view key);

    /// The Main Buildings that the District's Phase and those before it asked for.
    [[nodiscard]] double SettlementMainBuildings() const noexcept {
        return mSettlementMainBuildings;
    }

private:
    Evaluator mEvaluator;
    Place mPlace;
    FactValues mFacts = {};
    double mSettlementMainBuildings = 0.0;
};

} // namespace CityGrammar::Detail
