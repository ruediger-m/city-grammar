#pragma once

#include "Rules/RuleFile.hpp"

#include <CityGrammar/Result.hpp>
#include <CityGrammar/SettlementSettings.hpp>

#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

// Turns the settings of a Settlement into what Growth needs for each Phase: the Rule File of its
// Era, its District Kind and its Rank. It makes nothing yet.

namespace CityGrammar::Detail {

/// A Phase of the settings, resolved.
struct ResolvedPhase {
    /// The name of its Era, as its Rule File spells it.
    std::string mEra = {};
    /// The index of its Era's Rule File in the Rule Files passed in.
    std::size_t mRuleFile = 0;
    /// The index of its District Kind in that Rule File's District Kinds.
    std::size_t mDistrictKind = 0;
    /// The Rank it ends with.
    Rank mRank = Rank::Village;

    friend bool operator==(const ResolvedPhase&, const ResolvedPhase&) = default;
};

/// The word of the fact `rank` for `rank`, such as "small_town".
[[nodiscard]] std::string_view RankWord(Rank rank) noexcept;

/// The word of the fact `region` for `region`, such as "north".
[[nodiscard]] std::string_view RegionWord(Region region) noexcept;

/// The Rank that `mainBuildings`, counted over a Phase and all before it, give: a village up to
/// 500, a small town up to 2,000, a middle-sized town up to 10,000 and a big city above.
[[nodiscard]] Rank RankOfMainBuildings(std::int64_t mainBuildings) noexcept;

/// One entry for each Phase of `settings`, in their order, with `ruleFiles` the Rule Files read.
///
/// Each Phase's Rank comes first: the one it sets, or big city in a Borough, except for a
/// Pre-industrial first Phase, or else the one that the Main Buildings of this Phase and all
/// before it give, a village up to 500, a small town up to 2,000, a middle-sized town up to 10,000
/// and a big city above. Then its District Kind: the one it names, or one picked by the shares of
/// `belongs` with that Rank, rolled with Hash(seed, StreamId::DistrictKind, phase index). Then,
/// when the first Phase's District Kind has a `market_square`, a Rank that was not set is raised to
/// at least small town. A later Phase never changes the Rank of an earlier one (ADR 0005).
///
/// Every mistake in the settings is an ErrorCode::OutOfRange, with a sentence and the key path of
/// the setting, such as "phases[1].main_buildings": Main Buildings outside 20 to 10,000 in total,
/// or below 20 in a Phase after the first; an Era that no Rule File builds, or a District Kind that
/// its Rule File lacks; a District Kind with `grown_lanes` or `parallel_streets` streets in a Phase
/// after the first, or in the first with more or fewer Main Buildings than it allows; and no
/// District Kind that belongs at the Rank. The first mistake is returned: the total, then each
/// Phase in order.
[[nodiscard]] Result<std::vector<ResolvedPhase>>
ResolvePhases(const SettlementSettings& settings, std::span<const RuleFile> ruleFiles) noexcept;

} // namespace CityGrammar::Detail
