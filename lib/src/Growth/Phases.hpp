#pragma once

#include "Rules/Evaluation.hpp"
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

/// The fewest Main Buildings that a Settlement, and each Phase after the first, asks for, as
/// ResolvePhases checks them.
inline constexpr std::int64_t kFewestMainBuildings = 20;
/// The most Main Buildings that all Phases of a Settlement together ask for, as ResolvePhases
/// checks them.
inline constexpr std::int64_t kMostMainBuildings = 10'000;

/// The name of the Pre-industrial Era, as the Rule Files spell it.
inline constexpr std::string_view kPreIndustrial = "Pre-industrial";

/// A Phase of the settings, resolved.
struct ResolvedPhase {
    /// The name of its Era, as its Rule File spells it.
    std::string mEra = {};
    /// The index of its Era's Rule File in the Rule Files passed in.
    std::size_t mRuleFile = 0;
    /// The index of its District Kind in that Rule File's District Kinds.
    std::size_t mDistrictKind = 0;
    /// The share of each District Kind of that Rule File, in its order, of the Main Buildings of
    /// the Phase: each from 0 to 1, together 1.
    std::vector<double> mShares = {};
    /// The Rank it ends with.
    Rank mRank = Rank::Village;
    /// The number of Main Buildings it asks for.
    std::int64_t mMainBuildings = 0;
    /// The number of Main Buildings that it and all Phases before it ask for.
    std::int64_t mSettlementMainBuildings = 0;
    /// The Region of the Settlement.
    Region mRegion = Region::CentreAndSouth;
    /// Whether it is a first Phase that grows as a later one (StartsAsLaterPhase of its District
    /// Kind); false for a Phase after the first.
    bool mGrowsAsLater = false;

    friend bool operator==(const ResolvedPhase&, const ResolvedPhase&) = default;
};

/// The Rank that `mainBuildings`, counted over a Phase and all before it, give: a village up to
/// 500, a small town up to 2,000, a middle-sized town up to 10,000 and a big city above.
[[nodiscard]] Rank RankOfMainBuildings(std::int64_t mainBuildings) noexcept;

/// The facts for everywhere of a Phase with the Rank `rank`, in the Region `region`, that asks
/// for `mainBuildings`, where it and all Phases before it ask for `settlementMainBuildings`:
/// `rank`, `region`, `phase.main_buildings`, `settlement.main_buildings`, and `centre.distance`,
/// which is 0, that of the Centre, since its District has no place yet.
[[nodiscard]] FactValues EverywhereFacts(Rank rank, Region region, double mainBuildings,
                                         double settlementMainBuildings);

/// The technique of the streets of `kind` that keeps it to the first Phase, `grown_lanes` or
/// `parallel_streets`, when a case of its `technique` can give it, as a word or as a result of a
/// Choice that it names; empty otherwise.
[[nodiscard]] std::string_view FirstPhaseTechnique(const DistrictKind& kind);

/// Whether a first Phase of `kind` grows as a Phase after the first does, round a square at the
/// Centre or along one Main Street through it (GrowFirstPhaseAsLater in Growth/LaterPhase.hpp): its
/// `streets` have no `centre`, and a case of their `technique` can give
/// `grids_between_main_streets`, `cut_in_two` or `plain_rows`, as a word or as a result of a Choice
/// that it names.
[[nodiscard]] bool StartsAsLaterPhase(const DistrictKind& kind);

/// The fewest and the most Main Buildings of a Phase, both included.
struct MainBuildingsRange {
    std::int64_t mFewest = 0;
    std::int64_t mMost = 0;

    friend bool operator==(const MainBuildingsRange&, const MainBuildingsRange&) = default;
};

/// The Main Buildings that a first Phase of `kind` may ask for, as ResolvePhases checks them: 20 to
/// 10,000 for one without `grown_lanes` or `parallel_streets` streets (FirstPhaseTechnique), which
/// later Phases can build too; 80 to 200 for an old town centre, one with a `market_square`; 20 to
/// 45 for a village whose `streets.centre` can never be `crossing`; and 20 to 350 for any other
/// village.
[[nodiscard]] MainBuildingsRange FirstPhaseMainBuildings(const DistrictKind& kind);

/// One entry for each Phase of `settings`, in their order, with `ruleFiles` the Rule Files read.
///
/// Each Phase's Rank comes first: the one it sets, or big city in a Borough, except for a
/// Pre-industrial first Phase, or else the one that the Main Buildings of this Phase and all
/// before it give, a village up to 500, a small town up to 2,000, a middle-sized town up to 10,000
/// and a big city above. When the first Phase's District Kind has a `market_square`, a Rank that
/// was not set is raised to at least small town: that of the first Phase once its District Kind is
/// picked, that of a later one before. Then its District Kind: the one it names, or one picked by
/// the shares of `belongs` with that Rank, rolled with Hash(seed, StreamId::DistrictKind, phase
/// index). Then the shares of its District Kinds (ResolvedPhase::mShares): 1 for the one it names,
/// and for the first Phase 1 for the one it picked; a Phase after the first that names none takes
/// the shares of `belongs` with that same Rank (BelongsShares), scaled to 1, and so does a first
/// Phase that names none and picked one that grows as a later Phase (StartsAsLaterPhase). Such a
/// first Phase, named or picked, has ResolvedPhase::mGrowsAsLater. A later Phase never changes the
/// Rank of an earlier one (ADR 0005).
///
/// Every mistake in the settings is an ErrorCode::OutOfRange, with a sentence and the key path of
/// the setting, such as "phases[1].main_buildings": Main Buildings outside 20 to 10,000 in total,
/// or below 20 in any Phase; an Era that no Rule File builds, or a District Kind that its Rule File
/// lacks; a District Kind with `grown_lanes` or `parallel_streets` streets in a Phase after the
/// first, or in the first with more or fewer Main Buildings than it allows; a first Phase that
/// builds, by its name, its roll or its share, a District Kind whose `technique` can give one of
/// those two and grids or `plain_rows` as well, by a Choice or its cases
/// ("phases[0].district_kind"); and no
/// District Kind that belongs at the Rank. The first mistake is returned: the total, then a Phase
/// after the first that asks for too few, then the rest of each Phase in order.
[[nodiscard]] Result<std::vector<ResolvedPhase>>
ResolvePhases(const SettlementSettings& settings, std::span<const RuleFile> ruleFiles) noexcept;

} // namespace CityGrammar::Detail
