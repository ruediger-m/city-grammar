#include <CityGrammar/Result.hpp>

#include <gtest/gtest.h>

#include <memory>
#include <string>
#include <utility>

using CityGrammar::Error;
using CityGrammar::ErrorCode;
using CityGrammar::Result;
using CityGrammar::Unexpected;

namespace {

Error MakeError() {
    return Error{.mCode = ErrorCode::OutOfRange,
                 .mMessage = "streets.width_m is 0, but must be from 1 to 100",
                 .mKeyPath = "streets.width_m",
                 .mLine = 3,
                 .mColumn = 14};
}

} // namespace

TEST(Result, HoldsAValue) {
    const Result<int> result = 42;
    EXPECT_TRUE(result.has_value());
    EXPECT_TRUE(static_cast<bool>(result));
    EXPECT_EQ(result.value(), 42);
    EXPECT_EQ(*result, 42);
}

TEST(Result, HoldsAnError) {
    const Result<int> result = Unexpected(MakeError());
    EXPECT_FALSE(result.has_value());
    EXPECT_FALSE(static_cast<bool>(result));
    EXPECT_EQ(result.error().mCode, ErrorCode::OutOfRange);
    EXPECT_EQ(result.error().mKeyPath, "streets.width_m");
    EXPECT_EQ(result.error().mLine, 3);
    EXPECT_EQ(result.error().mColumn, 14);
}

TEST(Result, MovesAValueOut) {
    Result<std::unique_ptr<int>> result = std::make_unique<int>(7);
    const std::unique_ptr<int> value = std::move(result).value();
    ASSERT_NE(value, nullptr);
    EXPECT_EQ(*value, 7);
}

TEST(Result, MovesAnErrorOut) {
    Result<int> result = Unexpected(MakeError());
    const Error error = std::move(result).error();
    EXPECT_EQ(error.mMessage, "streets.width_m is 0, but must be from 1 to 100");
}

TEST(Result, ArrowReachesTheValuesMembers) {
    Result<std::string> result = std::string{"heights"};
    EXPECT_EQ(result->size(), 7U);
    result->append(" and slopes");
    EXPECT_EQ(*result, "heights and slopes");
}

TEST(Result, VoidResultIsASuccessByDefault) {
    const Result<void> result{};
    EXPECT_TRUE(result.has_value());
    EXPECT_TRUE(static_cast<bool>(result));
    result.value();
}

TEST(Result, VoidResultHoldsAnError) {
    const Result<void> result = Unexpected(MakeError());
    EXPECT_FALSE(result.has_value());
    EXPECT_EQ(result.error().mKeyPath, "streets.width_m");
}

TEST(ErrorCode, ToStringNamesTheCode) {
    EXPECT_EQ(CityGrammar::ToString(ErrorCode::OutOfRange), "OutOfRange");
    EXPECT_EQ(CityGrammar::ToString(ErrorCode::FileWriteFailed), "FileWriteFailed");
    EXPECT_EQ(CityGrammar::ToString(ErrorCode::RuleFileInvalid), "RuleFileInvalid");
    EXPECT_EQ(CityGrammar::ToString(ErrorCode::SettlementFileInvalid), "SettlementFileInvalid");
    EXPECT_EQ(CityGrammar::ToString(ErrorCode::Stopped), "Stopped");
    EXPECT_EQ(CityGrammar::ToString(ErrorCode::NotEnoughMemory), "NotEnoughMemory");
    EXPECT_EQ(CityGrammar::ToString(static_cast<ErrorCode>(0)), "Unknown");
    EXPECT_EQ(CityGrammar::ToString(static_cast<ErrorCode>(7)), "Unknown");
}

TEST(ErrorCode, CodesKeepTheirValues) {
    EXPECT_EQ(static_cast<int>(ErrorCode::OutOfRange), 1);
    EXPECT_EQ(static_cast<int>(ErrorCode::FileWriteFailed), 2);
    EXPECT_EQ(static_cast<int>(ErrorCode::RuleFileInvalid), 3);
    EXPECT_EQ(static_cast<int>(ErrorCode::SettlementFileInvalid), 4);
    EXPECT_EQ(static_cast<int>(ErrorCode::Stopped), 5);
    EXPECT_EQ(static_cast<int>(ErrorCode::NotEnoughMemory), 6);
}
