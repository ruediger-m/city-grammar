#pragma once

#include "Rules/RuleFile.hpp"

#include <CityGrammar/RuleFileTrial.hpp>
#include <CityGrammar/SettlementSettings.hpp>

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

// The six Settlements that TryRuleFile makes with a Rule File (CityGrammar/RuleFileTrial.hpp), and
// how far their Main Buildings may stray.

namespace CityGrammar::Detail {

/// The Main Buildings that the Phase of a District Kind asks for the first time it has its turn,
/// the second time, and so on.
inline constexpr std::array<std::int64_t, 6> kTrialMainBuildings = {100, 300, 30, 600, 50, 1'000};

/// The first Phase that a District Kind grows after, as a second Phase: a `grown_town` of the
/// Pre-industrial Era of this many Main Buildings, at the Rank small town.
inline constexpr std::int64_t kTrialFirstPhaseMainBuildings = 130;
inline constexpr std::string_view kTrialFirstPhaseDistrictKind = "grown_town";

/// The settings of one of the Settlements, and the District Kind whose turn it is.
struct TrialSettings {
    SettlementSettings mSettings = {};
    std::string mDistrictKind = {};
};

/// The settings of the Settlements that TryRuleFile makes with `file`, a Rule File that
/// CheckRuleFile accepts, in their order, as TryRuleFile says: kTrialSettlements of them, with the
/// seeds 1 to kTrialSettlements. Empty when `file` has no District Kind.
[[nodiscard]] std::vector<TrialSettings> TrialSettingsOf(const RuleFile& file);

/// The names of the District Kinds of `file` that TrialSettingsOf gives no turn, in file order.
[[nodiscard]] std::vector<std::string> LeftOutOfTrial(const RuleFile& file);

/// How far the Main Buildings made may stray from those asked for in a Phase that asks for
/// `asked`, as a share of `asked`: 30 % under 100, 25 % from 100 to 499 and 10 % from 500 on.
[[nodiscard]] double AllowedMainBuildingsStray(std::int64_t asked) noexcept;

/// The hint that the Phase at `phase`, counted from 0, strays too far, such as "Phase 2 made 52
/// of the 100 Main Buildings it asked for: 48.0 % fewer, where 25 % may be.", or none when `made`
/// strays by no more than AllowedMainBuildingsStray. Precondition: `asked` is above 0.
[[nodiscard]] std::optional<std::string> StrayHint(std::size_t phase, std::int64_t asked,
                                                   std::int64_t made);

} // namespace CityGrammar::Detail
