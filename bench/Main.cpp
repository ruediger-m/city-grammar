// city-grammar-bench: says how long City Grammar takes, and how much memory it needs, to make each
// Settlement of kSettlements and each of its exports. bench/README.md says how to run it.

#include "Limits.hpp"
#include "Measurements.hpp"
#include "Table.hpp"

#include <CityGrammar/Executor.hpp>

#include <benchmark/benchmark.h>

#include <exception>
#include <iostream>
#include <string>
#include <string_view>
#include <vector>

// Set by bench/CMakeLists.txt for a build with sanitizers in its flags.
#ifndef CITY_GRAMMAR_BENCH_SANITIZERS
#define CITY_GRAMMAR_BENCH_SANITIZERS 0
#endif

namespace {

// Why the times of this build mean nothing, or empty when they do.
constexpr std::string_view kWhyTimesMeanNothing =
#if CITY_GRAMMAR_BENCH_SANITIZERS
    "a build with sanitizers";
#elif !defined(NDEBUG)
    "a Debug build";
#else
    "";
#endif

// Whether the arguments ask Google Benchmark for a format other than its table, which our own
// table would hide.
bool AsksForAnotherFormat(int argc, char** argv) {
    constexpr std::string_view kFormat = "--benchmark_format=";
    for (int index = 1; index < argc; ++index) {
        const std::string_view argument(argv[index]);
        if (argument.starts_with(kFormat) && argument.substr(kFormat.size()) != "console") {
            return true;
        }
    }
    return false;
}

int Run(int argc, char** argv) {
    if (CityGrammar::Bench::TakeOption(argc, argv, CityGrammar::Bench::kLimitsOption)) {
        (void)CityGrammar::Bench::TakeLargeOption(argc, argv);
        const std::vector<std::string_view> others(argv + 1, argv + argc);
        CityGrammar::ThreadPool allThreads;
        return CityGrammar::Bench::RunLimits(
            others, kWhyTimesMeanNothing, static_cast<int>(allThreads.ThreadCount()),
            [&allThreads] { return CityGrammar::Bench::MeasureLimits(allThreads); }, std::cout,
            std::cerr);
    }
    if (!kWhyTimesMeanNothing.empty()) {
        // On the error stream, before the context that Google Benchmark writes there, so that it is
        // the first line, and the output stays valid JSON with --benchmark_format=json.
        std::cerr << "This is " << kWhyTimesMeanNothing
                  << ", so its times mean nothing. Measure with the preset linux or "
                     "windows-release.\n"
                  << std::flush;
        benchmark::AddCustomContext("times_mean_nothing", std::string(kWhyTimesMeanNothing));
    }
    const bool large = CityGrammar::Bench::TakeLargeOption(argc, argv);
    if (!large) {
        std::cerr << CityGrammar::Bench::LeftOutNote() << '\n' << std::flush;
    }
    const bool otherFormat = AsksForAnotherFormat(argc, argv);
    benchmark::Initialize(&argc, argv);
    if (benchmark::ReportUnrecognizedArguments(argc, argv)) {
        return 1;
    }
    CityGrammar::ThreadPool allThreads;
    benchmark::AddCustomContext("all_threads", std::to_string(allThreads.ThreadCount()));
    benchmark::AddCustomContext("peak_heap_bytes",
                                "what operator new hands out, on every thread, without what "
                                "lodepng takes with malloc for a PNG");
    CityGrammar::Bench::RegisterMeasurements(allThreads, large);
    if (otherFormat) {
        benchmark::RunSpecifiedBenchmarks();
    } else {
        CityGrammar::Bench::TableReporter table;
        benchmark::RunSpecifiedBenchmarks(&table);
    }
    benchmark::Shutdown();
    return 0;
}

} // namespace

int main(int argc, char** argv) {
    try {
        return Run(argc, argv);
    } catch (const std::exception& error) {
        std::cerr << "city-grammar-bench: " << error.what() << '\n';
    } catch (...) {
        std::cerr << "city-grammar-bench: an unknown error\n";
    }
    return 1;
}
