#pragma once

#include "Settlements.hpp"

#include <CityGrammar/Result.hpp>
#include <CityGrammar/SettlementSettings.hpp>

#include <array>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

// The edits whose cost city-grammar-bench measures: each changes one thing of what a Settlement is
// made from, as a person does in the app (#97).

namespace CityGrammar::Bench {

/// What an edit changes.
enum class EditKind : std::uint8_t {
    /// A comment at the top of the Rule File of the Gründerzeit.
    Nothing,
    /// The next seed.
    Seed,
    /// 10 more Main Buildings in the first Phase.
    FirstPhase,
    /// 10 more Main Buildings in the last Phase.
    LastPhase,
    /// The Slider `tenement_block` of the Gründerzeit, one step up.
    Streets,
    /// The Slider `tenement_width` of the Gründerzeit, one step up.
    Lots,
    /// The Slider `rear_share` of the Gründerzeit, one step up.
    Placement,
    /// Another colour for the walls of the tenements of the Gründerzeit.
    Buildings,
};

/// An edit whose cost the program measures.
struct BenchEdit {
    /// Its name at the end of the names of its measurements, such as `seed` in `edit_plan_seed`.
    std::string_view mName = {};
    /// What it changes.
    EditKind mKind = EditKind::Nothing;
};

/// The edits, in the order in which the program measures them.
inline constexpr std::array kEdits = {
    BenchEdit{.mName = "nothing", .mKind = EditKind::Nothing},
    BenchEdit{.mName = "seed", .mKind = EditKind::Seed},
    BenchEdit{.mName = "first_phase", .mKind = EditKind::FirstPhase},
    BenchEdit{.mName = "last_phase", .mKind = EditKind::LastPhase},
    BenchEdit{.mName = "streets", .mKind = EditKind::Streets},
    BenchEdit{.mName = "lots", .mKind = EditKind::Lots},
    BenchEdit{.mName = "placement", .mKind = EditKind::Placement},
    BenchEdit{.mName = "buildings", .mKind = EditKind::Buildings},
};

/// How many Main Buildings EditKind::FirstPhase and EditKind::LastPhase add.
inline constexpr std::int64_t kEditMainBuildings = 10;

/// What a Settlement is made from: its settings and the texts of its Rule Files.
struct MadeFrom {
    /// The settings.
    SettlementSettings mSettings = {};
    /// The texts of the Rule Files, as MakeSettlement takes them.
    std::vector<std::string> mRuleFiles = {};
};

/// The texts of the Rule Files of `from`, as MakeSettlement takes them. They point into `from`.
[[nodiscard]] std::vector<std::string_view> TextsOf(const MadeFrom& from);

/// The settings of `settlement` with the seed `seed`.
[[nodiscard]] SettlementSettings SettingsOf(const BenchSettlement& settlement, std::uint64_t seed);

/// What `settlement` is made from with the seed `seed`: its settings and the built-in Rule Files.
[[nodiscard]] MadeFrom MadeFromOf(const BenchSettlement& settlement, std::uint64_t seed);

/// What `from` becomes with the edit `kind`.
///
/// Returns ErrorCode::OutOfRange when the edit finds nothing to change: no Phase, no Rule File of
/// the Gründerzeit among `from.mRuleFiles`, a Slider that it lacks or that is at its most already,
/// or no colour of the walls of the tenements where the edit looks for it. That means a Rule File
/// has changed since the edit was written, and the edit has to follow. It also returns the error of
/// reading the Rule File of the Gründerzeit.
[[nodiscard]] Result<MadeFrom> ApplyEdit(EditKind kind, const MadeFrom& from);

} // namespace CityGrammar::Bench
