#include "Basics/Variant.hpp"

#include "fakes/FailingHeap.hpp"

#include <gtest/gtest.h>

#include <new>
#include <optional>
#include <string>
#include <utility>
#include <variant>

// What Variant adds to std::variant: a copy that can't get memory throws, and nothing else breaks.

using CityGrammar::Detail::Variant;
using CityGrammar::Testing::FailAllocation;
using CityGrammar::Testing::StopFailing;

namespace {

// Too long to be kept inside a std::string, so that a copy of it takes memory.
constexpr const char* kLongWord = "a word that is much too long to be kept inside a std::string";

TEST(Variant, KeepsItsValueWhenItIsCopiedOrMoved) {
    const Variant<double, std::string> word = std::string(kLongWord);
    Variant<double, std::string> copy = word;
    EXPECT_EQ(copy, word);
    const Variant<double, std::string> moved = std::move(copy);
    EXPECT_EQ(moved, word);
    EXPECT_EQ(std::get<std::string>(word), kLongWord);

    const Variant<double, std::string> number = 2.5;
    Variant<double, std::string> other = number;
    EXPECT_EQ(other, number);
    other = word;
    EXPECT_EQ(other, word);
    EXPECT_EQ(std::get<double>(number), 2.5);
}

TEST(Variant, ThrowsWhenThereIsNotEnoughMemoryForACopy) {
    const Variant<double, std::string> word = std::string(kLongWord);
    std::optional<Variant<double, std::string>> copy;
    FailAllocation(0);
    EXPECT_THROW(copy.emplace(word), std::bad_alloc);
    EXPECT_EQ(StopFailing(), 1U);
    EXPECT_FALSE(copy.has_value());
    EXPECT_EQ(std::get<std::string>(word), kLongWord);
}

TEST(Variant, KeepsItsValueWhenThereIsNotEnoughMemoryForAnother) {
    const Variant<std::string, bool> word = std::string(kLongWord);
    Variant<std::string, bool> value = true;
    FailAllocation(0);
    EXPECT_THROW(value = word, std::bad_alloc);
    EXPECT_EQ(StopFailing(), 1U);
    EXPECT_TRUE(std::get<bool>(value));
}

} // namespace
