#include "Table.hpp"

#include "Counters.hpp"
#include "Settlements.hpp"

#include <CityGrammar/Settlement.hpp>

#include <algorithm>
#include <charconv>
#include <cstddef>
#include <cstdint>
#include <format>
#include <limits>
#include <optional>
#include <ostream>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

namespace CityGrammar::Bench {

namespace {

// The place of a step's name in the order in which the steps run, or past them all for a name
// that Step doesn't know. The steps are the values of Step up to the first that ToString calls
// "Unknown", so one added at the end counts without a change here.
std::size_t StepOrder(std::string_view name) {
    constexpr std::size_t kValues = std::size_t{std::numeric_limits<std::uint8_t>::max()} + 1;
    static_assert(sizeof(Step) == sizeof(std::uint8_t));
    std::size_t index = 0;
    for (; index < kValues; ++index) {
        const std::string_view step = ToString(static_cast<Step>(index));
        if (step == "Unknown") {
            break;
        }
        if (step == name) {
            return index;
        }
    }
    return index;
}

// The columns of HeadLine and LineOf: the name, in a width given after it, the mean, least, middle
// and most time, the peak heap memory, the file and the slowest step.
constexpr std::string_view kColumns = "{:<{}} {:>9} {:>9} {:>9} {:>9} {:>10} {:>10}  {}";

// A time, or a share as a percentage for an aggregate of shares.
std::string ValueText(double value, bool share) {
    return share ? std::format("{:.1f} %", value * 100.0) : DurationText(value);
}

} // namespace

TableRow RowOf(const benchmark::BenchmarkReporter::Run& run) {
    TableRow row;
    row.mName = run.benchmark_name();
    if (run.skipped != benchmark::internal::NotSkipped) {
        row.mError = run.skip_message.empty() ? std::string("skipped") : run.skip_message;
        return row;
    }
    row.mShares = run.run_type == benchmark::BenchmarkReporter::Run::RT_Aggregate &&
                  run.aggregate_unit == benchmark::kPercentage;
    row.mMeanS = row.mShares
                     ? run.real_accumulated_time
                     : run.GetAdjustedRealTime() / benchmark::GetTimeUnitMultiplier(run.time_unit);
    std::vector<std::pair<std::uint64_t, double>> seeds;
    for (const auto& [name, counter] : run.counters) {
        const std::string_view text(name);
        if (text.starts_with(kSeedCounterPrefix)) {
            const std::string_view number = text.substr(kSeedCounterPrefix.size());
            std::uint64_t seed = 0;
            const auto [end, error] =
                std::from_chars(number.data(), number.data() + number.size(), seed);
            if (error == std::errc() && end == number.data() + number.size()) {
                seeds.emplace_back(seed, counter.value);
            }
        } else if (text.starts_with(kStepCounterPrefix)) {
            row.mSteps.push_back(
                StepTime{.mStep = std::string(text.substr(kStepCounterPrefix.size())),
                         .mTimeS = counter.value});
        } else if (text == kPeakHeapCounter) {
            row.mPeakHeapBytes = counter.value;
        } else if (text == kFileCounter) {
            row.mFileBytes = counter.value;
        }
    }
    std::ranges::sort(seeds);
    for (const auto& [seed, seconds] : seeds) {
        row.mTimeSOfEachSeed.push_back(seconds);
    }
    // An iteration makes the thing for every seed, so the mean of a seed is that of their times.
    // The share of an aggregate stays that of the whole iteration.
    if (!row.mShares && !seeds.empty()) {
        double sumS = 0.0;
        for (const double seconds : row.mTimeSOfEachSeed) {
            sumS += seconds;
        }
        row.mMeanS = sumS / static_cast<double>(row.mTimeSOfEachSeed.size());
    }
    std::ranges::stable_sort(row.mSteps, {},
                             [](const StepTime& step) { return StepOrder(step.mStep); });
    return row;
}

SeedSpread SpreadOf(std::vector<double> seconds) {
    if (seconds.empty()) {
        return {};
    }
    std::ranges::sort(seconds);
    return SeedSpread{.mLeastS = seconds.front(),
                      .mMiddleS = seconds.at(seconds.size() / 2),
                      .mMostS = seconds.back()};
}

std::optional<StepTime> SlowestStep(const std::vector<StepTime>& steps) {
    if (steps.empty()) {
        return std::nullopt;
    }
    // max_element gives the first of several equal ones.
    return *std::ranges::max_element(steps, {}, &StepTime::mTimeS);
}

std::string DurationText(double seconds) {
    if (seconds >= 1.0) {
        return std::format("{:.2f} s", seconds);
    }
    if (seconds >= 1e-3) {
        const double milliseconds = seconds * 1e3;
        return milliseconds >= 100.0 ? std::format("{:.0f} ms", milliseconds)
                                     : std::format("{:.1f} ms", milliseconds);
    }
    return std::format("{:.0f} us", seconds * 1e6);
}

std::string BytesText(double bytes) {
    constexpr std::string_view kUnits[] = {"KiB", "MiB", "GiB", "TiB"};
    if (bytes < 1024.0) {
        return std::format("{:.0f} B", bytes);
    }
    double value = bytes / 1024.0;
    std::size_t unit = 0;
    while (value >= 1024.0 && unit + 1 < std::size(kUnits)) {
        value /= 1024.0;
        ++unit;
    }
    return value >= 100.0 ? std::format("{:.0f} {}", value, kUnits[unit])
                          : std::format("{:.1f} {}", value, kUnits[unit]);
}

std::string HeadLine(std::size_t nameWidth) {
    return std::format(kColumns, "Measurement", nameWidth, "mean", "least", "middle", "most",
                       "peak heap", "file", "slowest step");
}

std::string LineOf(const TableRow& row, std::size_t nameWidth) {
    if (!row.mError.empty()) {
        return std::format("{:<{}} ERROR: {}", row.mName, nameWidth, row.mError);
    }
    const SeedSpread spread = SpreadOf(row.mTimeSOfEachSeed);
    const bool hasSeeds = !row.mTimeSOfEachSeed.empty();
    const auto seedText = [&](double value) {
        return hasSeeds ? ValueText(value, row.mShares) : std::string("-");
    };
    const auto bytesText = [&](const std::optional<double>& bytes) {
        return bytes.has_value() && !row.mShares ? BytesText(*bytes) : std::string("-");
    };
    std::string slowest = "-";
    if (const std::optional<StepTime> step = SlowestStep(row.mSteps); step && !row.mShares) {
        slowest = row.mMeanS > 0.0
                      ? std::format("{} {:.0f} %", step->mStep, step->mTimeS / row.mMeanS * 100.0)
                      : step->mStep;
    }
    return std::format(kColumns, row.mName, nameWidth, ValueText(row.mMeanS, row.mShares),
                       seedText(spread.mLeastS), seedText(spread.mMiddleS), seedText(spread.mMostS),
                       bytesText(row.mPeakHeapBytes), bytesText(row.mFileBytes), slowest);
}

std::string StepsLine(const TableRow& row) {
    if (row.mSteps.empty() || !row.mError.empty()) {
        return {};
    }
    std::string line = row.mName + ":";
    double stepsS = 0.0;
    for (std::size_t index = 0; index < row.mSteps.size(); ++index) {
        const StepTime& step = row.mSteps.at(index);
        line += std::format("{} {} {}", index == 0 ? "" : ",", step.mStep,
                            ValueText(step.mTimeS, row.mShares));
        stepsS += step.mTimeS;
    }
    // Such as reading the Rule Files before Growth.
    if (!row.mShares && row.mMeanS > stepsS) {
        line += ", outside them " + DurationText(row.mMeanS - stepsS);
    }
    return line;
}

bool TableReporter::ReportContext(const Context& context) {
    mNameWidth =
        std::max<std::size_t>(context.name_field_width, std::string_view("Measurement").size());
    PrintBasicContext(&GetErrorStream(), context);
    std::string seeds;
    for (const std::uint64_t seed : kSeeds) {
        seeds += (seeds.empty() ? "" : ", ") + std::to_string(seed);
    }
    GetErrorStream()
        << "Each measurement makes its thing once with each of the seeds " << seeds << ".\n"
        << "Mean is the mean time of a seed. Least, middle and most are those of the seeds.\n"
           "Peak heap is the most heap memory held while one seed's was made, beyond what was held "
           "before:\n"
           "what operator new hands out, on every thread, without what lodepng takes with malloc "
           "for a PNG.\n"
           "File is the size of the largest file of the seeds.\n"
           "The slowest step has its share of the mean time. The times of all steps follow the "
           "table.\n\n";
    GetOutputStream() << HeadLine(mNameWidth) << '\n' << std::flush;
    return true;
}

void TableReporter::ReportRuns(const std::vector<Run>& reports) {
    for (const Run& run : reports) {
        TableRow row = RowOf(run);
        GetOutputStream() << LineOf(row, mNameWidth) << '\n' << std::flush;
        mRows.push_back(std::move(row));
    }
}

void TableReporter::Finalize() {
    bool first = true;
    for (const TableRow& row : mRows) {
        const std::string line = StepsLine(row);
        if (line.empty()) {
            continue;
        }
        if (first) {
            GetOutputStream() << "\nThe mean time of each step for one seed:\n";
            first = false;
        }
        GetOutputStream() << line << '\n';
    }
    GetOutputStream() << std::flush;
}

} // namespace CityGrammar::Bench
