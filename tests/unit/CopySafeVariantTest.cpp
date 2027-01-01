#include "Basics/CopySafeVariant.hpp"

#include "fakes/FailingHeap.hpp"

#include <gtest/gtest.h>

#include <new>
#include <optional>
#include <string>
#include <utility>
#include <variant>

// What CopySafeVariant adds to std::variant: a copy that can't get memory throws, and nothing else
// breaks.

using CityGrammar::Detail::CopySafeVariant;
using CityGrammar::Testing::FailAllocation;
using CityGrammar::Testing::StopFailing;

namespace {

// Too long to be kept inside a std::string, so that a copy of it takes memory.
constexpr const char* kLongWord = "a word that is much too long to be kept inside a std::string";

TEST(CopySafeVariant, KeepsItsValueWhenItIsCopiedOrMoved) {
    const CopySafeVariant<double, std::string> word = std::string(kLongWord);
    CopySafeVariant<double, std::string> copy = word;
    EXPECT_EQ(copy, word);
    const CopySafeVariant<double, std::string> moved = std::move(copy);
    EXPECT_EQ(moved, word);
    EXPECT_EQ(std::get<std::string>(word), kLongWord);

    const CopySafeVariant<double, std::string> number = 2.5;
    CopySafeVariant<double, std::string> other = number;
    EXPECT_EQ(other, number);
    other = word;
    EXPECT_EQ(other, word);
    EXPECT_EQ(std::get<double>(number), 2.5);
}

TEST(CopySafeVariant, ThrowsWhenThereIsNotEnoughMemoryForACopy) {
    const CopySafeVariant<double, std::string> word = std::string(kLongWord);
    std::optional<CopySafeVariant<double, std::string>> copy;
    FailAllocation(0);
    EXPECT_THROW(copy.emplace(word), std::bad_alloc);
    EXPECT_EQ(StopFailing(), 1U);
    EXPECT_FALSE(copy.has_value());
    EXPECT_EQ(std::get<std::string>(word), kLongWord);
}

TEST(CopySafeVariant, KeepsItsValueWhenThereIsNotEnoughMemoryForAnother) {
    const CopySafeVariant<std::string, bool> word = std::string(kLongWord);
    CopySafeVariant<std::string, bool> value = true;
    FailAllocation(0);
    EXPECT_THROW(value = word, std::bad_alloc);
    EXPECT_EQ(StopFailing(), 1U);
    EXPECT_TRUE(std::get<bool>(value));
}

} // namespace
