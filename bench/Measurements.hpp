#pragma once

#include <string>
#include <string_view>

namespace CityGrammar {
class Executor;
} // namespace CityGrammar

// The measurements of city-grammar-bench, as benchmarks of Google Benchmark.

namespace CityGrammar::Bench {

/// The option that asks for the large Settlements of kSettlements too, those with `mLarge`.
inline constexpr std::string_view kLargeOption = "--large";

/// The start of the names of the measurements of an edit until the Plan can be drawn again.
inline constexpr std::string_view kEditPlanPrefix = "edit_plan_";
/// The start of the names of the measurements of an edit until the 3D view is complete.
inline constexpr std::string_view kEdit3dPrefix = "edit_3d_";

/// Whether the arguments `argv[1]` to `argv[argc - 1]` hold `option`. Takes every copy of it out of
/// them, as benchmark::Initialize does with its own options, so that
/// benchmark::ReportUnrecognizedArguments still rejects any other that the program doesn't know.
/// `argv[argc]` is null afterwards, as it was.
[[nodiscard]] bool TakeOption(int& argc, char** argv, std::string_view option) noexcept;

/// Whether the arguments `argv[1]` to `argv[argc - 1]` hold kLargeOption. Takes every copy of it
/// out of them, as TakeOption does, as benchmark::Initialize does with its own options, so that
/// benchmark::ReportUnrecognizedArguments still rejects any other that the program doesn't know.
/// `argv[argc]` is null afterwards, as it was.
[[nodiscard]] bool TakeLargeOption(int& argc, char** argv) noexcept;

/// The line that a run without kLargeOption writes on its error stream: which Settlements it
/// leaves out, and how to measure them.
[[nodiscard]] std::string LeftOutNote();

/// Registers every measurement with Google Benchmark, for each of kSettlements in their order, the
/// large ones only when `large` is true. It makes nothing: a measurement makes what it needs when
/// it runs, so one picked alone by a filter makes only its own Settlements.
///
/// Each name has three parts, what is measured, the Settlement and the threads, such as
/// `settlement/village_350/one_thread`. What is measured is `settlement`, from its settings and
/// the built-in Rule Files, or from one that is made: `plan`, `svg`, `png` and `map`, and
/// `glb_simpler`, `glb_walls_and_roofs` and `glb_full` for the GLB file in each of its levels of
/// detail, and `buildings` and `ground`, for MakeBuildings in the level `simpler` and MakeGround,
/// both without a last result. Those that take an Executor run on `one_thread`, the calling
/// thread, and on `all_threads`, `allThreads`; the others only on `one_thread`.
///
/// A Settlement with `mEdited` has two more measurements for each of kEdits, only on
/// `all_threads`: kEditPlanPrefix and the edit's name, such as `edit_plan_seed`, for MakeSettlement
/// then MakePlan, and kEdit3dPrefix and its name for the same, then MakeBuildings in the level
/// `simpler` and MakeGround. Each starts from the finished Settlement of a seed, with its 3D
/// buildings and its ground for kEdit3dPrefix, applies the edit with ApplyEdit, and passes the last
/// results in. Neither the edit itself nor throwing away what was made is timed, not even in Google
/// Benchmark's time of an iteration, and every iteration starts from the same results. An
/// edit that finds nothing to change fails with ApplyEdit's error.
///
/// An iteration makes the thing for each of kSeeds, so its time, which Google Benchmark reports and
/// compares, is that of all seeds together. The counters say the rest: `seed_n`, the time of seed
/// n, without that of throwing away what was made, and `step_` and a Step, such as
/// `step_Growth`, the mean time of that step for a seed, all in seconds;
/// `peak_heap_bytes`, the most heap memory that HeapCount counted while one seed's was made; and
/// for a file `file_bytes`, the size of the largest of them. Memory and sizes come from a run
/// before those that are timed, which is a warm-up too. `allThreads` must outlive the run.
void RegisterMeasurements(Executor& allThreads, bool large);

} // namespace CityGrammar::Bench
