#include "Measurements.hpp"

#include <CityGrammar/Executor.hpp>

#include <benchmark/benchmark.h>
#include <gtest/gtest.h>

#include <array>
#include <sstream>
#include <string>
#include <vector>

namespace CityGrammar::Bench {
namespace {

// The names of the measurements that RegisterMeasurements registers with `large`, as
// `--benchmark_list_tests` lists them, with the filter `filter`. Runs none of them.
std::vector<std::string> ListedNames(bool large, const std::string& filter) {
    // Static, because Google Benchmark keeps argv[0] as the name of the program.
    static std::array<char, 32> sProgram = {"city-grammar-bench"};
    static std::array<char, 32> sList = {"--benchmark_list_tests=true"};
    std::array<char*, 3> arguments = {sProgram.data(), sList.data(), nullptr};
    int count = 2;
    benchmark::Initialize(&count, arguments.data());

    ThreadPool pool(1);
    benchmark::ClearRegisteredBenchmarks();
    RegisterMeasurements(pool, large);
    // A reporter of our own, because Google Benchmark deletes its default one after a run, and
    // uses it again in the next.
    std::ostringstream written;
    std::ostringstream errors;
    benchmark::ConsoleReporter reporter;
    reporter.SetOutputStream(&written);
    reporter.SetErrorStream(&errors);
    benchmark::RunSpecifiedBenchmarks(&reporter, filter);
    benchmark::ClearRegisteredBenchmarks();

    std::istringstream output(written.str());
    std::vector<std::string> names;
    for (std::string line; std::getline(output, line);) {
        names.push_back(line);
    }
    return names;
}

TEST(BenchMeasurements, RegisterTheLargeSettlementsOnlyWithTheOption) {
    const std::vector<std::string> oneThread = {"settlement/town_5000/one_thread",
                                                "settlement/town_10000/one_thread"};
    EXPECT_EQ(ListedNames(true, "^settlement/town_[0-9]+000/one_thread$"), oneThread);
    EXPECT_TRUE(ListedNames(false, "town_5000|town_10000").empty());
    // The others are there either way.
    EXPECT_EQ(ListedNames(false, "^settlement/town_1030/one_thread$"),
              std::vector<std::string>{"settlement/town_1030/one_thread"});
    std::vector<std::string> withLarge = ListedNames(true, "^settlement/");
    std::erase_if(withLarge, [](const std::string& name) {
        return name.starts_with("settlement/town_5000/") ||
               name.starts_with("settlement/town_10000/");
    });
    EXPECT_EQ(ListedNames(false, "^settlement/"), withLarge);
    EXPECT_EQ(withLarge.size(), 12U);
}

TEST(BenchMeasurements, RegisterEveryMeasurementOfALargeSettlementAsOfTheOthers) {
    EXPECT_EQ(ListedNames(true, "/town_10000/").size(), ListedNames(true, "/town_1030/").size());
}

TEST(BenchMeasurements, TakeTheLargeOptionOutOfTheArguments) {
    std::array<char, 32> program = {"city-grammar-bench"};
    std::array<char, 32> large = {"--large"};
    std::array<char, 32> filter = {"--benchmark_filter=town"};
    std::array<char, 32> unknown = {"--larger"};
    std::array<char*, 6> arguments = {program.data(), large.data(), filter.data(),
                                      unknown.data(), large.data(), nullptr};
    int count = 5;
    EXPECT_TRUE(TakeLargeOption(count, arguments.data()));
    ASSERT_EQ(count, 3);
    EXPECT_EQ(arguments.at(0), program.data());
    EXPECT_EQ(arguments.at(1), filter.data());
    // An option that only looks like it stays, for benchmark::ReportUnrecognizedArguments.
    EXPECT_EQ(arguments.at(2), unknown.data());
    EXPECT_EQ(arguments.at(3), nullptr);
}

TEST(BenchMeasurements, LeaveTheArgumentsAsTheyAreWithoutTheLargeOption) {
    std::array<char, 32> program = {"city-grammar-bench"};
    std::array<char, 32> filter = {"--benchmark_filter=town"};
    std::array<char*, 3> arguments = {program.data(), filter.data(), nullptr};
    int count = 2;
    EXPECT_FALSE(TakeLargeOption(count, arguments.data()));
    EXPECT_EQ(count, 2);
    EXPECT_EQ(arguments.at(1), filter.data());
    EXPECT_EQ(arguments.at(2), nullptr);
}

TEST(BenchMeasurements, SayWhichSettlementsAreLeftOutAndHowToGetThem) {
    const std::string note = LeftOutNote();
    EXPECT_NE(note.find("town_5000, town_10000"), std::string::npos) << note;
    EXPECT_NE(note.find("--large"), std::string::npos) << note;
    EXPECT_EQ(note.find('\n'), std::string::npos) << note;
}

} // namespace
} // namespace CityGrammar::Bench
