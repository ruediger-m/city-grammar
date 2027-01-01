#pragma once

#include <CityGrammar/SettlementSettings.hpp>

#include <array>
#include <cstdint>
#include <optional>
#include <span>
#include <string_view>

// What city-grammar-bench measures: the one list of its Settlements, and the seeds each is made
// with. A later example is one more line in kSettlements.

namespace CityGrammar::Bench {

/// A Phase of a Settlement that the program measures.
struct BenchPhase {
    /// The name of its Era, as its built-in Rule File spells it, such as "Pre-industrial".
    std::string_view mEra = {};
    /// How many Main Buildings it asks for.
    std::int64_t mMainBuildings = 0;
    /// The District Kind it builds, as its Era's built-in Rule File names it, or empty to let the
    /// library pick one.
    std::string_view mDistrictKind = {};
    /// The Rank it ends with, or none for the one that follows from the Main Buildings.
    std::optional<Rank> mRank = std::nullopt;
};

/// A Settlement that the program measures.
struct BenchSettlement {
    /// Its name in the names of the measurements, such as `village_350`: lower case, with `_`
    /// between its words, so that a filter of Google Benchmark can pick it.
    std::string_view mName = {};
    /// Its Phases, oldest first: at least one.
    std::span<const BenchPhase> mPhases = {};
    /// Whether it can take minutes, so that a run measures it only with `--large`.
    bool mLarge = false;
};

/// The Phases of the Settlements of kSettlements, one array each, since a span needs something to
/// point to.
namespace Phases {

inline constexpr std::array kGreenVillage20 = {
    BenchPhase{.mEra = "Pre-industrial", .mMainBuildings = 20, .mDistrictKind = "green_village"}};
inline constexpr std::array kVillage150 = {
    BenchPhase{.mEra = "Pre-industrial", .mMainBuildings = 150, .mDistrictKind = "village"}};
inline constexpr std::array kVillage350 = {
    BenchPhase{.mEra = "Pre-industrial", .mMainBuildings = 350, .mDistrictKind = "village"}};
inline constexpr std::array kGrownTown130 = {
    BenchPhase{.mEra = "Pre-industrial", .mMainBuildings = 130, .mDistrictKind = "grown_town"}};
inline constexpr std::array kPlannedTown130 = {
    BenchPhase{.mEra = "Pre-industrial", .mMainBuildings = 130, .mDistrictKind = "planned_town"}};

/// The first Phase of example 3, tests/examples/example-3.toml, which the towns grow from.
inline constexpr BenchPhase kExample3FirstPhase = {.mEra = "Pre-industrial",
                                                   .mMainBuildings = 130,
                                                   .mDistrictKind = "grown_town",
                                                   .mRank = Rank::SmallTown};

/// Example 3: its two Phases.
inline constexpr std::array kTown1030 = {kExample3FirstPhase,
                                         BenchPhase{.mEra = "Gründerzeit", .mMainBuildings = 900}};
// This one stands in for example 6, which needs the Contemporary Era, that the library doesn't
// have yet: the same size, grown by the Gründerzeit alone.
inline constexpr std::array kTown5000 = {kExample3FirstPhase,
                                         BenchPhase{.mEra = "Gründerzeit", .mMainBuildings = 870},
                                         BenchPhase{.mEra = "Gründerzeit", .mMainBuildings = 1500},
                                         BenchPhase{.mEra = "Gründerzeit", .mMainBuildings = 2500}};
inline constexpr std::array kTown10000 = {
    kExample3FirstPhase, BenchPhase{.mEra = "Gründerzeit", .mMainBuildings = 870},
    BenchPhase{.mEra = "Gründerzeit", .mMainBuildings = 1500},
    BenchPhase{.mEra = "Gründerzeit", .mMainBuildings = 2500},
    BenchPhase{.mEra = "Gründerzeit", .mMainBuildings = 5000}};

} // namespace Phases

/// The Settlements. The program measures them in this order. The first five keep their names and
/// settings, so that the JSON files of older runs still compare; new ones go at the end.
inline constexpr std::array kSettlements = {
    BenchSettlement{.mName = "green_village_20", .mPhases = Phases::kGreenVillage20},
    BenchSettlement{.mName = "village_150", .mPhases = Phases::kVillage150},
    BenchSettlement{.mName = "village_350", .mPhases = Phases::kVillage350},
    BenchSettlement{.mName = "grown_town_130", .mPhases = Phases::kGrownTown130},
    BenchSettlement{.mName = "planned_town_130", .mPhases = Phases::kPlannedTown130},
    BenchSettlement{.mName = "town_1030", .mPhases = Phases::kTown1030},
    BenchSettlement{.mName = "town_5000", .mPhases = Phases::kTown5000, .mLarge = true},
    BenchSettlement{.mName = "town_10000", .mPhases = Phases::kTown10000, .mLarge = true},
};

/// The seeds each Settlement is made with, the same in every run, so that two runs compare.
inline constexpr std::array<std::uint64_t, 3> kSeeds = {1, 2, 3};

} // namespace CityGrammar::Bench
