#include "Limits.hpp"

#include "Measurements.hpp"

#include <CityGrammar/Result.hpp>

#include <gtest/gtest.h>

#include <array>
#include <sstream>
#include <string>
#include <string_view>
#include <vector>

namespace CityGrammar::Bench {
namespace {

// What JudgeLimits returns when every seed takes `layoutS` and `layoutBuildingsGroundS`.
int Judge(double layoutS, double layoutBuildingsGroundS) {
    const std::array times = {
        LimitTimes{.mLayoutS = layoutS, .mLayoutBuildingsGroundS = layoutBuildingsGroundS}};
    std::ostringstream out;
    return JudgeLimits(times, 4, out);
}

TEST(BenchLimits, AreFourSecondsForTheLayoutAndTwelveWithThe3dView) {
    EXPECT_EQ(kLayoutLimitS, 4.0);
    EXPECT_EQ(kLayoutBuildingsGroundLimitS, 12.0);
    EXPECT_EQ(kLimitsSettlement, "large_town_5000");
}

TEST(BenchLimits, PassBelowAndAtEachLimitAndFailAbove) {
    EXPECT_EQ(Judge(3.9, 11.9), 0);
    EXPECT_EQ(Judge(4.0, 11.9), 0);
    EXPECT_EQ(Judge(4.01, 11.9), 1);
    EXPECT_EQ(Judge(3.9, 12.0), 0);
    EXPECT_EQ(Judge(3.9, 12.01), 1);
    EXPECT_EQ(Judge(4.0, 12.0), 0);
    EXPECT_EQ(Judge(4.01, 12.01), 1);
}

TEST(BenchLimits, JudgeTheMiddleSeed) {
    std::ostringstream out;
    // One slow seed doesn't fail, the middle one does.
    const std::array oneSlow = {LimitTimes{.mLayoutS = 3.0, .mLayoutBuildingsGroundS = 9.0},
                                LimitTimes{.mLayoutS = 9.0, .mLayoutBuildingsGroundS = 30.0},
                                LimitTimes{.mLayoutS = 3.5, .mLayoutBuildingsGroundS = 10.0}};
    EXPECT_EQ(JudgeLimits(oneSlow, 4, out), 0);
    const std::array twoSlow = {LimitTimes{.mLayoutS = 3.0, .mLayoutBuildingsGroundS = 9.0},
                                LimitTimes{.mLayoutS = 4.5, .mLayoutBuildingsGroundS = 10.0},
                                LimitTimes{.mLayoutS = 5.0, .mLayoutBuildingsGroundS = 10.0}};
    EXPECT_EQ(JudgeLimits(twoSlow, 4, out), 1);
    EXPECT_EQ(JudgeLimits({}, 4, out), 1);
}

TEST(BenchLimits, PrintBothTimesWithTheirLimitsAndTheThreads) {
    const std::array times = {LimitTimes{.mLayoutS = 2.5, .mLayoutBuildingsGroundS = 13.0}};
    std::ostringstream out;
    EXPECT_EQ(JudgeLimits(times, 8, out), 1);
    const std::string text = out.str();
    EXPECT_NE(text.find("large_town_5000 on 8 threads"), std::string::npos) << text;
    EXPECT_NE(text.find("Layout "), std::string::npos) << text;
    EXPECT_NE(text.find("2.50 s"), std::string::npos) << text;
    EXPECT_NE(text.find("4.00 s"), std::string::npos) << text;
    EXPECT_NE(text.find("Layout, 3D buildings and ground"), std::string::npos) << text;
    EXPECT_NE(text.find("13.00 s"), std::string::npos) << text;
    EXPECT_NE(text.find("12.00 s"), std::string::npos) << text;
    EXPECT_NE(text.find("within"), std::string::npos) << text;
    EXPECT_NE(text.find("ABOVE"), std::string::npos) << text;
}

// What RunLimits does with `others` and `why`, and whether it measured.
struct Ran {
    int mExitCode = 0;
    bool mMeasured = false;
    std::string mOut;
    std::string mErrors;
};

Ran RunWith(const std::vector<std::string_view>& others, std::string_view why,
            const Result<std::vector<LimitTimes>>& times) {
    Ran ran;
    std::ostringstream out;
    std::ostringstream errors;
    ran.mExitCode = RunLimits(
        others, why, 4,
        [&] {
            ran.mMeasured = true;
            return times;
        },
        out, errors);
    ran.mOut = out.str();
    ran.mErrors = errors.str();
    return ran;
}

const std::vector<LimitTimes> kFast = {LimitTimes{.mLayoutS = 1.0, .mLayoutBuildingsGroundS = 2.0}};

TEST(BenchLimits, MeasureAndJudgeInABuildWithOptimisation) {
    const Ran ran = RunWith({}, "", kFast);
    EXPECT_TRUE(ran.mMeasured);
    EXPECT_EQ(ran.mExitCode, 0);
    EXPECT_NE(ran.mOut.find("within"), std::string::npos) << ran.mOut;
    EXPECT_TRUE(ran.mErrors.empty()) << ran.mErrors;
}

TEST(BenchLimits, DontMeasureInABuildWhoseTimesMeanNothing) {
    const Ran ran = RunWith({}, "a Debug build", kFast);
    EXPECT_FALSE(ran.mMeasured);
    EXPECT_EQ(ran.mExitCode, 1);
    EXPECT_NE(ran.mErrors.find("a Debug build"), std::string::npos) << ran.mErrors;
    EXPECT_NE(ran.mErrors.find("mean nothing"), std::string::npos) << ran.mErrors;
}

TEST(BenchLimits, DontGoTogetherWithTheOptionsOfGoogleBenchmark) {
    const Ran ran = RunWith({"--benchmark_filter=town"}, "", kFast);
    EXPECT_FALSE(ran.mMeasured);
    EXPECT_EQ(ran.mExitCode, 1);
    EXPECT_NE(ran.mErrors.find("--benchmark_filter=town"), std::string::npos) << ran.mErrors;
    EXPECT_NE(ran.mErrors.find("Google Benchmark"), std::string::npos) << ran.mErrors;
}

TEST(BenchLimits, SayWhyTheyCouldntBeMeasured) {
    const Ran ran = RunWith(
        {}, "", Unexpected(Error{.mCode = ErrorCode::OutOfRange, .mMessage = "No such Era"}));
    EXPECT_TRUE(ran.mMeasured);
    EXPECT_EQ(ran.mExitCode, 1);
    EXPECT_NE(ran.mErrors.find("No such Era"), std::string::npos) << ran.mErrors;
}

TEST(BenchLimits, TakeTheirOptionOutOfTheArguments) {
    std::array<char, 32> program = {"city-grammar-bench"};
    std::array<char, 32> limits = {"--limits"};
    std::array<char, 32> large = {"--large"};
    std::array<char*, 4> arguments = {program.data(), large.data(), limits.data(), nullptr};
    int count = 3;
    EXPECT_TRUE(TakeOption(count, arguments.data(), kLimitsOption));
    ASSERT_EQ(count, 2);
    EXPECT_EQ(arguments.at(1), large.data());
    EXPECT_EQ(arguments.at(2), nullptr);
    EXPECT_FALSE(TakeOption(count, arguments.data(), kLimitsOption));
    EXPECT_EQ(count, 2);
}

} // namespace
} // namespace CityGrammar::Bench
