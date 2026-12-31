#pragma once

#include <string_view>

// The names of the counters that the measurements write and the table reads, in one place, so that
// the two can't drift apart. Measurements.hpp says what each holds.

namespace CityGrammar::Bench {

/// Before the number of a seed: `seed_1` is the time of seed 1, in seconds.
inline constexpr std::string_view kSeedCounterPrefix = "seed_";
/// Before the name of a Step: `step_Growth` is the mean time of Growth for a seed, in seconds.
inline constexpr std::string_view kStepCounterPrefix = "step_";
/// The most heap memory that one seed's took, in bytes.
inline constexpr std::string_view kPeakHeapCounter = "peak_heap_bytes";
/// The size of the largest file of the seeds, in bytes.
inline constexpr std::string_view kFileCounter = "file_bytes";

} // namespace CityGrammar::Bench
