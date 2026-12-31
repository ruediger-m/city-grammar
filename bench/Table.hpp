#pragma once

#include <benchmark/benchmark.h>

#include <cstddef>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

// The table that city-grammar-bench prints on the screen, from the times and counters of the
// measurements, as Measurements.hpp describes them.

namespace CityGrammar::Bench {

/// The time of one step of making something.
struct StepTime {
    /// The step's name, such as "Growth", as ToString(Step) gives it.
    std::string mStep;
    /// Its mean time for a seed, in seconds.
    double mTimeS = 0.0;
};

/// The least, the middle and the most of the times of the seeds.
struct SeedSpread {
    /// The least time of a seed, in seconds.
    double mLeastS = 0.0;
    /// The middle one, as SpreadOf picks it, in seconds.
    double mMiddleS = 0.0;
    /// The most time of a seed, in seconds.
    double mMostS = 0.0;
};

/// One line of the table: a measurement, or an aggregate of several repetitions of one.
struct TableRow {
    /// Its name, such as `settlement/village_350/one_thread`, with the aggregate's name after it
    /// for an aggregate, such as `_mean`.
    std::string mName;
    /// Why it failed, or empty when it didn't.
    std::string mError;
    /// Whether its values are shares, as the aggregate `cv` gives them, and not times.
    bool mShares = false;
    /// The mean time of a seed, in seconds: that of the seeds' times when it has some, or else the
    /// time of an iteration. For shares, the share of an iteration.
    double mMeanS = 0.0;
    /// The time of each seed, in seconds or as a share, in the order of the seeds' numbers.
    std::vector<double> mTimeSOfEachSeed;
    /// The steps, in the order in which they run. Steps that Step doesn't know come last.
    std::vector<StepTime> mSteps;
    /// The most heap memory that one seed's took, in bytes, if it was counted.
    std::optional<double> mPeakHeapBytes;
    /// The size of the largest file, in bytes, for a file.
    std::optional<double> mFileBytes;
};

/// The line of `run`, read from its time and its counters: `seed_n`, `step_` and the name of a
/// step, `peak_heap_bytes` and `file_bytes`.
[[nodiscard]] TableRow RowOf(const benchmark::BenchmarkReporter::Run& run);

/// The least, the middle and the most of `seconds`: the middle is the one at half the count, after
/// sorting, so for an even count the larger of the two in the middle. All are 0 when it is empty.
[[nodiscard]] SeedSpread SpreadOf(std::vector<double> seconds);

/// The step that took the longest, the first of them when several did, or none when there are
/// none.
[[nodiscard]] std::optional<StepTime> SlowestStep(const std::vector<StepTime>& steps);

/// A time for people, with three or four digits, such as `1.23 s`, `45.6 ms` or `789 us`.
[[nodiscard]] std::string DurationText(double seconds);

/// A number of bytes for people, in units of 1024, such as `512 B`, `12.0 KiB` or `1.25 GiB`.
[[nodiscard]] std::string BytesText(double bytes);

/// A line of the table: the name, then the mean, least, middle and most time of a seed, the peak
/// heap memory, the size of the file and the slowest step with its share of the time of a seed.
/// `nameWidth` is the width of the name's column.
[[nodiscard]] std::string LineOf(const TableRow& row, std::size_t nameWidth);

/// The line of the table's head, in the same columns as LineOf.
[[nodiscard]] std::string HeadLine(std::size_t nameWidth);

/// The line that lists the steps of a row with their times, and the time outside them when there
/// is some, such as `settlement/village_350/one_thread: Growth 2.10 s, Streets 0 us, ...,
/// outside them 5.0 ms`, or empty for a row without steps.
[[nodiscard]] std::string StepsLine(const TableRow& row);

/// Prints the table on the screen: what the columns mean and the context of the run on its error
/// stream, as Google Benchmark's own table does, and a line for each run on its output stream as
/// the run ends. At the end it lists the steps of every measurement that has some.
class TableReporter final : public benchmark::BenchmarkReporter {
public:
    /// Prints what the columns mean, the context of the run and the head of the table. Returns
    /// true, so that the run goes on.
    bool ReportContext(const Context& context) override;
    /// Prints a line for each of `reports`, and keeps it for the steps at the end.
    void ReportRuns(const std::vector<Run>& reports) override;
    /// Prints the steps of every measurement that has some.
    void Finalize() override;

private:
    std::size_t mNameWidth = 0;
    std::vector<TableRow> mRows;
};

} // namespace CityGrammar::Bench
