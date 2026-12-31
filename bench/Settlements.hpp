#pragma once

#include <array>
#include <cstdint>
#include <string_view>

// What city-grammar-bench measures: the one list of its Settlements, and the seeds each is made
// with. A later example, such as one of 10,000 Main Buildings, is one more line in kSettlements.

namespace CityGrammar::Bench {

/// A Settlement that the program measures: one Pre-industrial Phase of one District Kind.
struct BenchSettlement {
    /// Its name in the names of the measurements, such as `village_350`: lower case, with `_`
    /// between its words, so that a filter of Google Benchmark can pick it.
    std::string_view mName = {};
    /// The District Kind of its Phase, as the built-in Rule File names it.
    std::string_view mDistrictKind = {};
    /// How many Main Buildings its Phase asks for.
    std::int64_t mMainBuildings = 0;
};

/// The Era of every Settlement here.
inline constexpr std::string_view kEra = "Pre-industrial";

/// The Settlements. The program measures them in this order.
inline constexpr std::array kSettlements = {
    BenchSettlement{
        .mName = "green_village_20", .mDistrictKind = "green_village", .mMainBuildings = 20},
    BenchSettlement{.mName = "village_150", .mDistrictKind = "village", .mMainBuildings = 150},
    BenchSettlement{.mName = "village_350", .mDistrictKind = "village", .mMainBuildings = 350},
    BenchSettlement{
        .mName = "grown_town_130", .mDistrictKind = "grown_town", .mMainBuildings = 130},
    BenchSettlement{
        .mName = "planned_town_130", .mDistrictKind = "planned_town", .mMainBuildings = 130},
};

/// The seeds each Settlement is made with, the same in every run, so that two runs compare.
inline constexpr std::array<std::uint64_t, 3> kSeeds = {1, 2, 3};

} // namespace CityGrammar::Bench
