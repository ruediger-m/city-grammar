#pragma once

#include <CityGrammar/Result.hpp>

#include <functional>
#include <iosfwd>
#include <span>
#include <string_view>
#include <vector>

namespace CityGrammar {
class Executor;
} // namespace CityGrammar

// What `city-grammar-bench --limits` does: it measures example 6 on all threads, and says whether
// its times stay within the limits of section 4 of the spec for live editing and speed (#97), for
// a run each night.

namespace CityGrammar::Bench {

/// The option that measures only the limits.
inline constexpr std::string_view kLimitsOption = "--limits";

/// The name of the Settlement of kSettlements that the limits are for.
inline constexpr std::string_view kLimitsSettlement = "large_town_5000";

/// The most time that making the Layout may take, in seconds.
inline constexpr double kLayoutLimitS = 4.0;

/// The most time that making the Layout, the 3D buildings in the level `simpler` and the ground
/// may take together, in seconds.
inline constexpr double kLayoutBuildingsGroundLimitS = 12.0;

/// The times of one seed.
struct LimitTimes {
    /// The time of making the Layout, MakeSettlement, in seconds.
    double mLayoutS = 0.0;
    /// The time of making the Layout, then MakeBuildings in the level `simpler` and MakeGround, in
    /// seconds.
    double mLayoutBuildingsGroundS = 0.0;
};

/// Measures kLimitsSettlement on `allThreads` with each of kSeeds, once, in their order: the
/// times of each seed. Returns the first error in making it.
[[nodiscard]] Result<std::vector<LimitTimes>> MeasureLimits(Executor& allThreads);

/// Writes to `out` the middle time of `timesOfEachSeed`, as SpreadOf picks it, for the Layout and
/// for the Layout with the 3D buildings and the ground, each with its limit, and `threads`, the
/// number of threads they were measured on. Returns 1 when one of them is above its limit, or
/// when there are no times, and 0 otherwise: a time at its limit is within it.
[[nodiscard]] int JudgeLimits(std::span<const LimitTimes> timesOfEachSeed, int threads,
                              std::ostream& out);

/// What the program does with kLimitsOption. `otherArguments` are the arguments that are left
/// beside it and `--large`. It writes to `errors` why it doesn't measure, and returns 1 without
/// calling `measure`, when there are other arguments, such as the options of Google Benchmark,
/// which don't go together with it, and in a build whose times mean nothing, whose reason
/// `whyTimesMeanNothing` is then. Otherwise it calls `measure` and returns what JudgeLimits returns
/// for its times and `threads`, or writes its error to `errors` and returns 1.
[[nodiscard]] int RunLimits(std::span<const std::string_view> otherArguments,
                            std::string_view whyTimesMeanNothing, int threads,
                            const std::function<Result<std::vector<LimitTimes>>()>& measure,
                            std::ostream& out, std::ostream& errors);

} // namespace CityGrammar::Bench
