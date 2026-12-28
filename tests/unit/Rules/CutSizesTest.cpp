#include "Rules/CutSizes.hpp"

#include "Rules/Facts.hpp"
#include "Rules/Notation.hpp"

#include <CityGrammar/Result.hpp>

#include <gtest/gtest.h>

#include <cstddef>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

using CityGrammar::Result;
using CityGrammar::Detail::CutOutcome;
using CityGrammar::Detail::CutPart;
using CityGrammar::Detail::CutSizes;
using CityGrammar::Detail::CutSizesOf;
using CityGrammar::Detail::ReadRule;
using CityGrammar::Detail::Rule;
using CityGrammar::Detail::Scope;
using CityGrammar::Detail::Section;
using CityGrammar::Detail::SizeRequest;

namespace {

constexpr double kToleranceM = 0.002;
constexpr std::size_t kMany = 10'000;

// The parts of the cut `text` of Placement, whose sizes are numbers.
std::vector<CutPart> Parts(std::string_view text) {
    const Scope scope{.mSection = Section::Placement};
    const Result<Rule> rule = ReadRule(text, scope);
    if (!rule.has_value()) {
        ADD_FAILURE() << rule.error().mMessage;
        return {};
    }
    return rule.value().mParts;
}

// The number of every size.
constexpr auto kNumber = [](const SizeRequest& request) -> std::optional<double> {
    return request.mCalculation->mNumber;
};

CutSizes SizesOf(std::string_view text, double lengthM, double widthM = 10.0) {
    const std::vector<CutPart> parts = Parts(text);
    return CutSizesOf(parts, lengthM, widthM, kToleranceM, kMany, kNumber);
}

// The size of each part, in order.
std::vector<double> Lengths(const CutSizes& sizes) {
    std::vector<double> lengths;
    for (const auto& part : sizes.mParts) {
        lengths.push_back(part.mSizeM);
    }
    return lengths;
}

void ExpectLengths(const CutSizes& sizes, const std::vector<double>& expected) {
    ASSERT_EQ(sizes.mOutcome, CutOutcome::Fits);
    const std::vector<double> lengths = Lengths(sizes);
    ASSERT_EQ(lengths.size(), expected.size());
    for (std::size_t i = 0; i < lengths.size(); ++i) {
        EXPECT_NEAR(lengths[i], expected[i], 1e-12) << i;
    }
}

} // namespace

TEST(CutSizes, GivesWhatFixedSizesLeaveToRestSharedEqually) {
    const CutSizes sizes =
        SizesOf("across { 4: Front | rest: Green | 2: Front | rest: Green }", 20.0);
    ExpectLengths(sizes, {4.0, 7.0, 2.0, 7.0});
    EXPECT_EQ(sizes.mLeftOverM, 0.0);
}

TEST(CutSizes, RepeatsAPartAsOftenAsItFitsWithOneMoreWhenLessThan2CentimetresAreMissing) {
    // Three of 10 m are 0.01 m too long, so they shrink by that.
    const double shrunkM = 10.0 * (29.99 / 30.0);
    ExpectLengths(SizesOf("across { 0.01: Green | repeat 10: Front | rest: Green }", 30.0),
                  {0.01, shrunkM, shrunkM, shrunkM, 0.0});
    ExpectLengths(SizesOf("across { 0.03: Green | repeat 10: Front | rest: Green }", 30.0),
                  {0.03, 10.0, 10.0, 29.97 - 20.0});
}

TEST(CutSizes, StretchesRepeatedPartsWithoutRest) {
    ExpectLengths(SizesOf("across { repeat 7: Front }", 30.0), {7.5, 7.5, 7.5, 7.5});
    const CutSizes sizes = SizesOf("across { repeat 7: Front }", 30.0);
    EXPECT_EQ(sizes.mParts[2].mCopy, std::optional<std::size_t>(2));
}

TEST(CutSizes, GivesWhatIsLeftToAtLeastWithoutRestOrRepeat) {
    ExpectLengths(SizesOf("across { at least 3: Front | 2: Green | at least 5: Front }", 20.0),
                  {8.0, 2.0, 10.0});
}

TEST(CutSizes, LeavesWhatIsLeftOverAtTheEndWithoutRestRepeatOrAtLeast) {
    const CutSizes sizes = SizesOf("across { 3: Front | 4: Front }", 10.0);
    ExpectLengths(sizes, {3.0, 4.0});
    EXPECT_NEAR(sizes.mLeftOverM, 3.0, 1e-12);
}

TEST(CutSizes, DoesNotFitWhenFixedSizesAreTooLongByMoreThanTheTolerance) {
    EXPECT_EQ(SizesOf("across { 6: Front | 4.0019: Front }", 10.0).mOutcome, CutOutcome::Fits);
    EXPECT_EQ(SizesOf("across { 6: Front | 4.0021: Front }", 10.0).mOutcome,
              CutOutcome::DoesNotFit);
    // The first copy of a repeat counts as fixed.
    EXPECT_EQ(SizesOf("across { 6: Front | repeat 5: Front }", 10.0).mOutcome,
              CutOutcome::DoesNotFit);
}

TEST(CutSizes, DoesNotFitWhenTheSecondSizeOfARectangleIsWiderThanThePiece) {
    const CutSizes fits = SizesOf("across { 4 x 10.0019: Front }", 10.0, 10.0);
    ASSERT_EQ(fits.mOutcome, CutOutcome::Fits);
    EXPECT_EQ(fits.mParts[0].mCrossM, std::optional<double>(10.0019));
    EXPECT_EQ(SizesOf("across { 4 x 10.0021: Front }", 10.0, 10.0).mOutcome,
              CutOutcome::DoesNotFit);
}

TEST(CutSizes, DoesNotFitWhenASizeGivesNoValueOrIsBelowZeroByMoreThanTheTolerance) {
    const std::vector<CutPart> parts = Parts("across { 3: Front | rest: Green }");
    const auto none = [](const SizeRequest&) -> std::optional<double> {
        return std::nullopt;
    };
    EXPECT_EQ(CutSizesOf(parts, 10.0, 10.0, kToleranceM, kMany, none).mOutcome,
              CutOutcome::DoesNotFit);
    const auto below = [](const SizeRequest&) -> std::optional<double> {
        return -0.0021;
    };
    EXPECT_EQ(CutSizesOf(parts, 10.0, 10.0, kToleranceM, kMany, below).mOutcome,
              CutOutcome::DoesNotFit);
    // A little below 0 counts as 0.
    const auto little = [](const SizeRequest&) -> std::optional<double> {
        return -0.0019;
    };
    const CutSizes sizes = CutSizesOf(parts, 10.0, 10.0, kToleranceM, kMany, little);
    ExpectLengths(sizes, {0.0, 10.0});
}

TEST(CutSizes, AsksTheSizeOfEachCopyOfARepeatForItself) {
    const std::vector<CutPart> parts = Parts("across { 1: Green | repeat 2: Front | rest: Green }");
    std::vector<std::string> asked;
    const auto size = [&asked](const SizeRequest& request) -> std::optional<double> {
        asked.push_back(std::to_string(request.mPart) + ":" +
                        (request.mCopy.has_value() ? std::to_string(*request.mCopy) : "-"));
        return request.mCopy.has_value() ? 2.0 + static_cast<double>(*request.mCopy) : 1.0;
    };
    const CutSizes sizes = CutSizesOf(parts, 12.0, 10.0, kToleranceM, kMany, size);
    // 1 + 2 + 3 + 4 = 10, and the copy after them, of 5 m, doesn't fit.
    ExpectLengths(sizes, {1.0, 2.0, 3.0, 4.0, 2.0});
    EXPECT_EQ(asked, (std::vector<std::string>{"0:-", "1:0", "1:1", "1:2", "1:3"}));
}

TEST(CutSizes, SaysWhenACutMakesMoreThanTheMostParts) {
    const std::vector<CutPart> parts = Parts("across { repeat 1: Front }");
    EXPECT_EQ(CutSizesOf(parts, 10.0, 10.0, kToleranceM, 10, kNumber).mOutcome, CutOutcome::Fits);
    const CutSizes tooMany = CutSizesOf(parts, 10.0, 10.0, kToleranceM, 9, kNumber);
    EXPECT_EQ(tooMany.mOutcome, CutOutcome::TooManyParts);
    EXPECT_TRUE(tooMany.mParts.empty());
}
