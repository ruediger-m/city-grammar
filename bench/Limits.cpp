#include "Limits.hpp"

#include "Edits.hpp"
#include "Settlements.hpp"
#include "Table.hpp"

#include <CityGrammar/Buildings.hpp>
#include <CityGrammar/Executor.hpp>
#include <CityGrammar/Export.hpp>
#include <CityGrammar/Ground.hpp>
#include <CityGrammar/Result.hpp>
#include <CityGrammar/Settlement.hpp>

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <format>
#include <ostream>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace CityGrammar::Bench {

namespace {

using Clock = std::chrono::steady_clock;

double SecondsSince(Clock::time_point start) {
    return std::chrono::duration<double>(Clock::now() - start).count();
}

// A line of JudgeLimits: what was measured, its time and its limit, and whether it is within.
std::string LimitLine(std::string_view what, double timeS, double limitS) {
    return std::format("{:<33} {:>9}  limit {:>9}  {}\n", what, DurationText(timeS),
                       DurationText(limitS), timeS > limitS ? "ABOVE" : "within");
}

} // namespace

Result<std::vector<LimitTimes>> MeasureLimits(Executor& allThreads) {
    const auto settlement =
        std::ranges::find(kSettlements, kLimitsSettlement, &BenchSettlement::mName);
    if (settlement == kSettlements.end()) {
        return Unexpected(
            Error{.mCode = ErrorCode::OutOfRange,
                  .mMessage = "No Settlement is called " + std::string(kLimitsSettlement)});
    }
    std::vector<LimitTimes> times;
    for (const std::uint64_t seed : kSeeds) {
        const MadeFrom from = MadeFromOf(*settlement, seed);
        const std::vector<std::string_view> texts(from.mRuleFiles.begin(), from.mRuleFiles.end());
        const Clock::time_point start = Clock::now();
        Result<Settlement> made = MakeSettlement(from.mSettings, texts, &allThreads, nullptr);
        if (!made) {
            return Unexpected(std::move(made).error());
        }
        LimitTimes seedTimes{.mLayoutS = SecondsSince(start)};
        Result<BuildingsOfSettlement> buildings =
            MakeBuildings(made.value(), GlbDetail::Simpler, &allThreads, nullptr);
        if (!buildings) {
            return Unexpected(std::move(buildings).error());
        }
        Result<GroundOfSettlement> ground = MakeGround(made.value(), &allThreads, nullptr);
        if (!ground) {
            return Unexpected(std::move(ground).error());
        }
        seedTimes.mLayoutBuildingsGroundS = SecondsSince(start);
        times.push_back(seedTimes);
    }
    return times;
}

int JudgeLimits(std::span<const LimitTimes> timesOfEachSeed, int threads, std::ostream& out) {
    if (timesOfEachSeed.empty()) {
        out << "No times to judge.\n";
        return 1;
    }
    std::vector<double> layoutS;
    std::vector<double> layoutBuildingsGroundS;
    for (const LimitTimes& times : timesOfEachSeed) {
        layoutS.push_back(times.mLayoutS);
        layoutBuildingsGroundS.push_back(times.mLayoutBuildingsGroundS);
    }
    const double layoutMiddleS = SpreadOf(layoutS).mMiddleS;
    const double layoutBuildingsGroundMiddleS = SpreadOf(layoutBuildingsGroundS).mMiddleS;
    out << std::format("{} on {} threads, the middle time of the seeds:\n", kLimitsSettlement,
                       threads)
        << LimitLine("Layout", layoutMiddleS, kLayoutLimitS)
        << LimitLine("Layout, 3D buildings and ground", layoutBuildingsGroundMiddleS,
                     kLayoutBuildingsGroundLimitS);
    const bool above = layoutMiddleS > kLayoutLimitS ||
                       layoutBuildingsGroundMiddleS > kLayoutBuildingsGroundLimitS;
    return above ? 1 : 0;
}

int RunLimits(std::span<const std::string_view> otherArguments,
              std::string_view whyTimesMeanNothing, int threads,
              const std::function<Result<std::vector<LimitTimes>>()>& measure, std::ostream& out,
              std::ostream& errors) {
    if (!otherArguments.empty()) {
        errors << kLimitsOption << " doesn't go together with the options of Google Benchmark, "
               << "nor with any other than --large: " << otherArguments.front() << '\n';
        return 1;
    }
    if (!whyTimesMeanNothing.empty()) {
        errors << "This is " << whyTimesMeanNothing
               << ", so its times mean nothing, and it doesn't measure them. Measure with the "
                  "preset linux or windows-release.\n";
        return 1;
    }
    const Result<std::vector<LimitTimes>> times = measure();
    if (!times) {
        errors << "city-grammar-bench: " << times.error().mMessage << '\n';
        return 1;
    }
    return JudgeLimits(times.value(), threads, out);
}

} // namespace CityGrammar::Bench
