#include "Rules/Notation.hpp"

#include "Rules/Facts.hpp"

#include <CityGrammar/Result.hpp>

#include <gtest/gtest.h>

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

using CityGrammar::Error;
using CityGrammar::ErrorCode;
using CityGrammar::Result;
using CityGrammar::Detail::Calculation;
using CityGrammar::Detail::CalculationKind;
using CityGrammar::Detail::Choice;
using CityGrammar::Detail::Comparison;
using CityGrammar::Detail::Condition;
using CityGrammar::Detail::ConditionKind;
using CityGrammar::Detail::CutDirection;
using CityGrammar::Detail::FactsIn;
using CityGrammar::Detail::kMostBrackets;
using CityGrammar::Detail::NameKind;
using CityGrammar::Detail::Operator;
using CityGrammar::Detail::ReadCalculation;
using CityGrammar::Detail::ReadCondition;
using CityGrammar::Detail::ReadRule;
using CityGrammar::Detail::ReadShares;
using CityGrammar::Detail::Rule;
using CityGrammar::Detail::RuleKind;
using CityGrammar::Detail::Scope;
using CityGrammar::Detail::Section;
using CityGrammar::Detail::ShareKind;
using CityGrammar::Detail::Shares;
using CityGrammar::Detail::SideKind;
using CityGrammar::Detail::SizeKind;
using CityGrammar::Detail::SliderUnit;

namespace {

// A scope of `section` with every fact of that section, three Sliders, some choices and the rules
// Yard and Court.
Scope MakeScope(Section section = Section::Placement) {
    using Results = std::vector<CityGrammar::Detail::NumberOrWord>;
    Scope scope;
    scope.mSection = section;
    scope.mFacts = FactsIn(section);
    scope.mSliders = {
        {.mName = "rear_share", .mUnit = SliderUnit::Percent, .mMax = 30.0},
        {.mName = "wide_share", .mUnit = SliderUnit::Percent, .mMax = 60.0},
        {.mName = "front_depth", .mUnit = SliderUnit::Metres, .mMax = 20.0},
    };
    scope.mChoices = {
        {.mName = "open_side", .mResults = Results{1.0, 3.0}},
        {.mName = "first_corner", .mResults = Results{2.0}},
        {.mName = "colour", .mResults = Results{std::string("brick"), std::string("plaster")}},
        {.mName = "joined", .mResults = Results{std::string("yes"), std::string("no")}},
        {.mName = "yard", .mResults = Results{std::string("hook"), std::string("square")}},
        {.mName = "entry_side", .mResults = Results{std::string("left"), std::string("right")}},
        {.mName = "wing_side", .mResults = Results{std::string("left"), std::string("back")}},
        {.mName = "secret", .mResults = Results{4.0}, .mAllowed = false},
    };
    scope.mRules = {"Yard", "Court"};
    return scope;
}

// Checks that `result` failed at `column`, with a message that holds `words`.
template <typename T>
void ExpectMistake(const Result<T>& result, std::int32_t column, std::string_view words) {
    ASSERT_FALSE(result.has_value()) << "expected a mistake with: " << words;
    const Error& error = result.error();
    EXPECT_EQ(error.mCode, ErrorCode::RuleFileInvalid);
    EXPECT_EQ(error.mColumn, column) << error.mMessage;
    EXPECT_EQ(error.mLine, 0);
    EXPECT_TRUE(error.mKeyPath.empty());
    EXPECT_NE(error.mMessage.find(words), std::string::npos) << error.mMessage;
}

// Checks that `result` holds a tree.
template <typename T>
void ExpectRead(const Result<T>& result) {
    EXPECT_TRUE(result.has_value()) << (result.has_value() ? "" : result.error().mMessage);
}

std::string Repeated(std::string_view text, std::size_t times) {
    std::string repeated;
    for (std::size_t i = 0; i < times; ++i) {
        repeated += text;
    }
    return repeated;
}

} // namespace

// ---- The examples of the ticket

TEST(Notation, ReportsAMisspeltShapeWithASuggestion) {
    ExpectMistake(ReadRule("back { 12.5: Front | rest: Yrad }", MakeScope()), 28,
                  "no shape called `Yrad`. Did you mean `Yard`?");
}

TEST(Notation, CountsColumnsInCodePoints) {
    Scope scope = MakeScope();
    scope.mRules.emplace_back("Frönt");
    ExpectMistake(ReadRule("back { 12.5: Frönt | rest: Yrad }", scope), 28,
                  "no shape called `Yrad`");
    const Result<Rule> rule = ReadRule("back { 12.5: Frönt | rest: Yard }", scope);
    ASSERT_TRUE(rule.has_value());
    EXPECT_EQ(rule->mParts[1].mShape.mOffset, 27U);
    EXPECT_EQ(rule->mParts[0].mShape.mKind, NameKind::Rule);
    EXPECT_EQ(rule->mParts[0].mShape.mIndex, 2U);
}

TEST(Notation, ReportsAMisspeltFactWithASuggestion) {
    ExpectMistake(ReadCalculation("street.widht / 3.6", MakeScope()), 1,
                  "no fact called `street.widht`. Did you mean `street.width`?");
}

TEST(Notation, ReportsAMissingColon) {
    ExpectMistake(ReadRule("back { 11: Court | rest Green }", MakeScope()), 25,
                  "expected `:`, but found `Green`");
}

TEST(Notation, ReportsSharesThatDontAddUpTo100) {
    ExpectMistake(ReadShares("80%: 4 | 30%: 5", MakeScope()), 1, "shares add up to 110");
    ExpectMistake(ReadShares("80%: 4 | 10%: 5", MakeScope()), 1, "shares add up to 90");
    ExpectRead(ReadShares("80%: 4 | 20%: 5", MakeScope()));
}

TEST(Notation, ReadsTheExamplesOfARuleFile) {
    const Scope placement = MakeScope();
    const Scope buildings = MakeScope(Section::Buildings);
    ExpectRead(ReadCalculation("street.width / 3.6", placement));
    ExpectRead(ReadShares("80%: 4 | 20%: 5", placement));
    ExpectRead(ReadRule("back { 12.5: Front | rest: Yard }", placement));
    ExpectRead(ReadRule("across from paired_side { 5.5 x 12: SideWing | rest: Green }", placement));
    ExpectRead(ReadCondition("building.corner or street.main", buildings));
    ExpectRead(ReadRule("Shops", buildings));
    ExpectRead(ReadRule("Court", placement));
}

// ---- Trees

TEST(Notation, KeepsSumsAndProductsAsFlatLists) {
    const Result<Calculation> result = ReadCalculation("1 + lot.width * 2 / 3 - 4", MakeScope());
    ASSERT_TRUE(result.has_value());
    const Calculation& sum = *result;
    EXPECT_EQ(sum.mKind, CalculationKind::Sum);
    ASSERT_EQ(sum.mTerms.size(), 3U);
    EXPECT_EQ(sum.mOperators, (std::vector<Operator>{Operator::Plus, Operator::Minus}));
    const Calculation& product = sum.mTerms[1];
    EXPECT_EQ(product.mKind, CalculationKind::Product);
    EXPECT_EQ(product.mOffset, 4U);
    EXPECT_EQ(product.mOperators, (std::vector<Operator>{Operator::Times, Operator::Divide}));
    ASSERT_EQ(product.mTerms.size(), 3U);
    EXPECT_EQ(product.mTerms[0].mKind, CalculationKind::Name);
    EXPECT_EQ(product.mTerms[0].mName.mKind, NameKind::Fact);
    EXPECT_EQ(product.mTerms[0].mName.mText, "lot.width");
    EXPECT_EQ(sum.mTerms[2].mNumber, 4.0);
    EXPECT_EQ(sum.mTerms[2].mOffset, 24U);
}

TEST(Notation, ReadsMinMaxBracketsAndNamesOfNumbers) {
    const Result<Calculation> result =
        ReadCalculation("min(rear_share, (open_side + 2) * max(1, 2.5))", MakeScope());
    ASSERT_TRUE(result.has_value());
    EXPECT_EQ(result->mKind, CalculationKind::Min);
    ASSERT_EQ(result->mTerms.size(), 2U);
    EXPECT_EQ(result->mTerms[0].mName.mKind, NameKind::Slider);
    const Calculation& product = result->mTerms[1];
    EXPECT_EQ(product.mKind, CalculationKind::Product);
    ASSERT_EQ(product.mTerms.size(), 2U);
    EXPECT_EQ(product.mTerms[0].mKind, CalculationKind::Sum);
    EXPECT_EQ(product.mTerms[0].mTerms[0].mName.mKind, NameKind::Choice);
    EXPECT_EQ(product.mTerms[1].mKind, CalculationKind::Max);
    EXPECT_EQ(product.mTerms[1].mTerms[1].mNumber, 2.5);
}

TEST(Notation, GivesNotALooserBindingThanComparisons) {
    const Result<Condition> result =
        ReadCondition("joined is yes and not yard is hook", MakeScope());
    ASSERT_TRUE(result.has_value());
    EXPECT_EQ(result->mKind, ConditionKind::And);
    ASSERT_EQ(result->mParts.size(), 2U);
    EXPECT_EQ(result->mParts[0].mKind, ConditionKind::IsWord);
    EXPECT_EQ(result->mParts[0].mName.mText, "joined");
    EXPECT_EQ(result->mParts[0].mWord, "yes");
    const Condition& negation = result->mParts[1];
    EXPECT_EQ(negation.mKind, ConditionKind::Not);
    EXPECT_EQ(negation.mOffset, 18U);
    EXPECT_EQ(negation.mNots, 1U);
    ASSERT_EQ(negation.mParts.size(), 1U);
    EXPECT_EQ(negation.mParts[0].mKind, ConditionKind::IsWord);
    EXPECT_EQ(negation.mParts[0].mWord, "hook");
}

TEST(Notation, BindsAndMoreTightlyThanOr) {
    const Result<Condition> result =
        ReadCondition("lot.corner or street.main and (block.park or street.park)", MakeScope());
    ASSERT_TRUE(result.has_value());
    EXPECT_EQ(result->mKind, ConditionKind::Or);
    ASSERT_EQ(result->mParts.size(), 2U);
    EXPECT_EQ(result->mParts[0].mKind, ConditionKind::Fact);
    EXPECT_EQ(result->mParts[1].mKind, ConditionKind::And);
    EXPECT_EQ(result->mParts[1].mParts[1].mKind, ConditionKind::Or);
}

TEST(Notation, ComparesCalculations) {
    const Result<Condition> result = ReadCondition(
        "(street.width + 2) / 2 >= lot.depth and side.number is open_side", MakeScope());
    ASSERT_TRUE(result.has_value());
    ASSERT_EQ(result->mParts.size(), 2U);
    EXPECT_EQ(result->mParts[0].mKind, ConditionKind::Compare);
    EXPECT_EQ(result->mParts[0].mComparison, Comparison::GreaterOrEqual);
    EXPECT_EQ(result->mParts[1].mComparison, Comparison::Is);
    ExpectRead(ReadCondition("side.number is first_corner + 2", MakeScope()));
    ExpectRead(ReadCondition("lot.width < 10 or lot.width <= 5 or lot.width > 2", MakeScope()));
}

TEST(Notation, ReportsComparisonsInAChain) {
    ExpectMistake(ReadCondition("1 < lot.width < 3", MakeScope()), 15, "don't chain");
}

TEST(Notation, ReadsShares) {
    const Result<Shares> result = ReadShares("rear_share: yes | 20.5%: 4 | rest: no", MakeScope());
    ASSERT_TRUE(result.has_value());
    ASSERT_EQ(result->mParts.size(), 3U);
    EXPECT_EQ(result->mParts[0].mKind, ShareKind::Slider);
    EXPECT_EQ(result->mParts[0].mSlider.mIndex, 0U);
    EXPECT_EQ(std::get<std::string>(result->mParts[0].mResult), "yes");
    EXPECT_EQ(result->mParts[1].mKind, ShareKind::Percent);
    EXPECT_EQ(result->mParts[1].mPercent, 20.5);
    EXPECT_EQ(std::get<double>(result->mParts[1].mResult), 4.0);
    EXPECT_EQ(result->mParts[2].mKind, ShareKind::Rest);
    EXPECT_EQ(result->mParts[2].mOffset, 29U);
}

TEST(Notation, AddsSharesExactly) {
    // In doubles, 33.3 + 33.3 + 33.4 is not 100.
    ExpectRead(ReadShares("33.3%: a | 33.3%: b | 33.4%: c", MakeScope()));
    ExpectMistake(ReadShares("33.3%: a | 33.3%: b | 33.3%: c", MakeScope()), 1,
                  "shares add up to 99.9");
    ExpectMistake(ReadShares("0.1%: a | 99.9001%: b", MakeScope()), 1, "shares add up to 100.0001");
}

TEST(Notation, LetRestTakeWhatIsMissingEvenNothing) {
    ExpectRead(ReadShares("30%: a | rest: b", MakeScope()));
    ExpectRead(ReadShares("100%: a | rest: b", MakeScope()));
    ExpectMistake(ReadShares("70%: a | 40%: b | rest: c", MakeScope()), 1,
                  "shares add up to 110, more than 100");
}

TEST(Notation, ReadsCuts) {
    const Result<Rule> result =
        ReadRule("across from entry_side { rest: Green | 14: Front | repeat lot.width / 2: Bay | "
                 "at least 3: Garage | rest: Green }",
                 MakeScope());
    ASSERT_TRUE(result.has_value());
    EXPECT_EQ(result->mKind, RuleKind::Cut);
    EXPECT_EQ(result->mDirection, CutDirection::Across);
    ASSERT_TRUE(result->mFrom.has_value());
    EXPECT_EQ(result->mFrom->mKind, SideKind::Choice);
    EXPECT_EQ(result->mFrom->mChoice.mText, "entry_side");
    ASSERT_EQ(result->mParts.size(), 5U);
    EXPECT_EQ(result->mParts[0].mKind, SizeKind::Rest);
    EXPECT_TRUE(result->mParts[0].mSizes.empty());
    EXPECT_EQ(result->mParts[1].mKind, SizeKind::Length);
    EXPECT_EQ(result->mParts[1].mShape.mKind, NameKind::Shape);
    EXPECT_EQ(result->mParts[2].mKind, SizeKind::Repeat);
    EXPECT_EQ(result->mParts[2].mSizes.size(), 1U);
    EXPECT_EQ(result->mParts[3].mKind, SizeKind::AtLeast);
    EXPECT_EQ(result->mParts[4].mKind, SizeKind::Rest);

    const Result<Rule> rectangle =
        ReadRule("up from left { 5.5 x 12: SideWing | rest: Court }", MakeScope());
    ASSERT_TRUE(rectangle.has_value());
    EXPECT_EQ(rectangle->mFrom->mKind, SideKind::Left);
    EXPECT_EQ(rectangle->mParts[0].mKind, SizeKind::Rectangle);
    EXPECT_EQ(rectangle->mParts[0].mSizes.size(), 2U);
    EXPECT_EQ(rectangle->mParts[1].mShape.mKind, NameKind::Rule);
}

TEST(Notation, ReadsAShapeAloneAsARule) {
    const Result<Rule> result = ReadRule("Courtyard", MakeScope());
    ASSERT_TRUE(result.has_value());
    EXPECT_EQ(result->mKind, RuleKind::Shape);
    EXPECT_EQ(result->mShape.mKind, NameKind::Shape);
    ExpectMistake(ReadRule("Window", MakeScope()), 1, "`Window` can't be used here");
    ExpectMistake(ReadRule("Gren", MakeScope()), 1, "Did you mean `Green`?");
}

// ---- Each mistake, and next to it a correct text

TEST(Notation, ReportsAChoiceAfterFromWithResultsOtherThanLeftAndRight) {
    ExpectMistake(ReadRule("across from wing_side { 3: Front | rest: Green }", MakeScope()), 13,
                  "`wing_side` has results other than `left` and `right`");
    ExpectMistake(ReadRule("across from yard { 3: Front | rest: Green }", MakeScope()), 13,
                  "other than `left` and `right`");
    ExpectRead(ReadRule("across from entry_side { 3: Front | rest: Green }", MakeScope()));
    ExpectMistake(ReadRule("across from lot.width { 3: Front }", MakeScope()), 13, "is not a side");
    ExpectMistake(ReadRule("across from entry_sid { 3: Front }", MakeScope()), 13,
                  "Did you mean `entry_side`?");
}

TEST(Notation, ReportsTheSideWordsOutsidePlacement) {
    ExpectMistake(ReadRule("up from left { 3: Window }", MakeScope(Section::Buildings)), 9,
                  "`left` exists only in Placement");
    ExpectRead(ReadRule("up from left { 3: Front }", MakeScope()));
}

TEST(Notation, ReportsAroundOutsidePlacement) {
    ExpectMistake(ReadRule("around { 3: Window | rest: Shops }", MakeScope(Section::Buildings)), 1,
                  "`around` exists only in Placement");
    ExpectRead(ReadRule("around { 3: Green | 14: Front | rest: Court }", MakeScope()));
}

TEST(Notation, ReportsAroundWithFromRepeatOrX) {
    ExpectMistake(ReadRule("around from left { 3: Green | rest: Court }", MakeScope()), 8,
                  "`around` takes no `from`");
    ExpectMistake(ReadRule("around { repeat 3: Green | rest: Court }", MakeScope()), 10,
                  "`around` takes no `repeat`");
    ExpectMistake(ReadRule("around { 3 x 4: Green | rest: Court }", MakeScope()), 12,
                  "`around` takes no `x`");
    ExpectRead(ReadRule("around { 3: Green | at least 4: Front | rest: Court }", MakeScope()));
    ExpectRead(
        ReadRule("back from left { repeat 3: Green | 3 x 4: Bay | rest: Court }", MakeScope()));
}

TEST(Notation, ReportsSliderSharesWithoutRest) {
    ExpectMistake(ReadShares("rear_share: yes | 50%: no", MakeScope()), 1,
                  "shares with a Slider need a `rest`");
    ExpectRead(ReadShares("rear_share: yes | rest: no", MakeScope()));
}

TEST(Notation, ReportsASliderShareThatIsNotInPercent) {
    ExpectMistake(ReadShares("10%: a | front_depth: b | rest: c", MakeScope()), 10,
                  "`front_depth` is in metres, but a share needs a Slider in %");
    ExpectRead(ReadShares("10%: a | rear_share: b | rest: c", MakeScope()));
    ExpectMistake(ReadShares("rear_shar: a | rest: c", MakeScope()), 1,
                  "no Slider called `rear_shar`. Did you mean `rear_share`?");
    ExpectMistake(ReadShares("open_side: a | rest: c", MakeScope()), 1, "is not a Slider");
}

TEST(Notation, ReportsSliderSharesAbove100AtTheirMax) {
    // 30 + 60 + 20 at the Sliders' max.
    ExpectMistake(ReadShares("rear_share: a | wide_share: b | 20%: c | rest: d", MakeScope()), 1,
                  "shares add up to 110 with every Slider at its `max`");
    ExpectRead(ReadShares("rear_share: a | wide_share: b | 10%: c | rest: d", MakeScope()));
}

TEST(Notation, AddsTheMaxOfSlidersExactly) {
    // As doubles, 15.9 + 83.4 + 0.7 come to a little more than 100.
    Scope scope = MakeScope();
    scope.mSliders = {
        {.mName = "big_share", .mUnit = SliderUnit::Percent, .mMax = 83.4},
        {.mName = "small_share", .mUnit = SliderUnit::Percent, .mMax = 0.7},
    };
    ExpectRead(ReadShares("15.9%: a | big_share: b | small_share: c | rest: d", scope));
    ExpectMistake(ReadShares("16%: a | big_share: b | small_share: c | rest: d", scope), 1,
                  "shares add up to 100.1 with every Slider at its `max`");
}

TEST(Notation, ReportsRestTwiceInShares) {
    ExpectMistake(ReadShares("50%: a | rest: b | rest: c", MakeScope()), 20,
                  "`rest` can stand only once in shares");
    ExpectRead(ReadShares("50%: a | rest: b", MakeScope()));
}

TEST(Notation, ReportsAFactOfAnotherSection) {
    ExpectMistake(ReadCondition("building.storeys > 3", MakeScope()), 1,
                  "`building.storeys` can't be used here");
    ExpectRead(ReadCondition("building.storeys > 3", MakeScope(Section::Buildings)));
    ExpectRead(ReadCondition("lot.width > 3", MakeScope()));
}

TEST(Notation, ReportsAKnownFactOrChoiceThatIsNotAllowedHere) {
    ExpectMistake(ReadCalculation("street.width - lot.width", MakeScope(Section::Lots)), 16,
                  "`lot.width` can't be used here");
    ExpectRead(ReadCalculation("street.width - block.depth", MakeScope(Section::Lots)));
    ExpectMistake(ReadCalculation("2 * secret", MakeScope()), 5, "`secret` can't be used here");
    ExpectRead(ReadCalculation("2 * open_side", MakeScope()));
}

TEST(Notation, ReportsANumberComparedWithAName) {
    ExpectMistake(ReadCondition("rank is 3", MakeScope()), 9,
                  "`rank` has words as values and can't be compared with a number");
    ExpectMistake(ReadCondition("street.width is big_city", MakeScope()), 17,
                  "`street.width` is a number and can't be compared with the word `big_city`");
    ExpectMistake(ReadCondition("rank < 3", MakeScope()), 1, "only `is` can compare it");
    ExpectMistake(ReadCondition("street.width is rank", MakeScope()), 17,
                  "which has words as values");
    ExpectRead(ReadCondition("rank is big_city", MakeScope()));
    ExpectRead(ReadCondition("colour is brick", MakeScope()));
    ExpectRead(ReadCondition("street.width is 12", MakeScope()));
}

TEST(Notation, ReportsAnUnknownNameAfterAComparisonThatTakesNoWords) {
    // Only `is` can take a word, so after `<` a name that doesn't exist is no word but a mistake.
    ExpectMistake(ReadCondition("lot.width < foo", MakeScope()), 13,
                  "no Slider, choice or fact called `foo`");
    ExpectMistake(ReadCondition("lot.width >= foo + 1", MakeScope()), 14,
                  "no Slider, choice or fact called `foo`");
    ExpectRead(ReadCondition("lot.width < front_depth", MakeScope()));
}

TEST(Notation, ReportsAWordThatIsNotAValueOfItsName) {
    ExpectMistake(ReadCondition("rank is big_cty", MakeScope()), 9,
                  "`big_cty` is not a value of `rank`. Did you mean `big_city`?");
    ExpectMistake(ReadCondition("colour is wood", MakeScope()), 11,
                  "`wood` is not a value of `colour`");
    ExpectRead(ReadCondition("rank is village or region is north", MakeScope()));
}

TEST(Notation, ReportsAWordChoiceInACalculation) {
    ExpectMistake(ReadCalculation("colour + 1", MakeScope()), 1,
                  "`colour` has words as values and can't be used in a calculation");
    ExpectMistake(ReadCalculation("1 + rank", MakeScope()), 5, "can't be used in a calculation");
    ExpectMistake(ReadCalculation("lot.width + lot.corner", MakeScope()), 13,
                  "`lot.corner` is yes or no");
    ExpectRead(ReadCalculation("open_side + 1", MakeScope()));
}

TEST(Notation, ReportsNamesOfTheWrongKindInConditions) {
    ExpectMistake(ReadCondition("lot.width", MakeScope()), 1, "is a number, not yes or no");
    ExpectMistake(ReadCondition("rank", MakeScope()), 1, "as in `rank is village`");
    ExpectMistake(ReadCondition("street.main is 1", MakeScope()), 1, "stands alone");
    ExpectMistake(ReadCondition("colur is brick", MakeScope()), 1,
                  "no Slider, choice or fact called `colur`. Did you mean `colour`?");
    ExpectRead(ReadCondition("not street.main", MakeScope()));
}

TEST(Notation, ReadsBracketsNested100Deep) {
    const std::string hundred =
        Repeated("(", kMostBrackets) + "lot.width" + Repeated(")", kMostBrackets);
    ExpectRead(ReadCalculation(hundred, MakeScope()));
    const std::string more = "(" + hundred + ")";
    ExpectMistake(ReadCalculation(more, MakeScope()), 101, "brackets nest more than 100 deep");
    const std::string minimums =
        Repeated("min(1, ", kMostBrackets) + "2" + Repeated(")", kMostBrackets);
    ExpectRead(ReadCalculation(minimums, MakeScope()));
    ExpectMistake(ReadCalculation("(" + minimums + ")", MakeScope()), 698, "more than 100 deep");
    const std::string conditions =
        Repeated("(not ", kMostBrackets) + "street.main" + Repeated(")", kMostBrackets);
    ExpectRead(ReadCondition(conditions, MakeScope()));
}

TEST(Notation, ReportsTheMistakeThatStartsFirst) {
    // The unknown name comes before the bad colour, which comes before the missing colon.
    ExpectMistake(ReadRule("back { widht: Front | 3: Yrad | rest Green }", MakeScope()), 8,
                  "no Slider, choice or fact called `widht`");
    ExpectMistake(ReadRule("back { 3: Front | 3: Yrad | rest Green }", MakeScope()), 22,
                  "no shape called `Yrad`");
    // A side that is wrong as soon as its comparison or `min` is seen comes before what follows.
    ExpectMistake(ReadCondition("rank < (", MakeScope()), 1, "only `is` can compare it");
    ExpectMistake(ReadCalculation("min(colour 1", MakeScope()), 5,
                  "can't be used in a calculation");
    // After a mistake of syntax, nothing is looked for: the sum is never checked.
    ExpectMistake(ReadShares("80%: 4 | 30% 5", MakeScope()), 14, "expected `:`");
}

TEST(Notation, ReportsCharactersOutsideTheNotation) {
    ExpectMistake(ReadCalculation("lot.width # 2", MakeScope()), 11,
                  "`#` is not part of the notation");
    ExpectMistake(ReadCalculation("lot.width +", MakeScope()), 12, "but the text ends");
    ExpectMistake(ReadCalculation("lot.width 2", MakeScope()), 11, "found `2`");
    ExpectMistake(ReadCalculation("1.5.2", MakeScope()), 4, "`.` is not part of the notation");
    ExpectMistake(ReadCalculation("3 + \xC3(", MakeScope()), 5, "not valid UTF-8");
    ExpectMistake(ReadCalculation(Repeated("9", 400), MakeScope()), 1, "too large a number");
    ExpectMistake(ReadCalculation("min + 1", MakeScope()), 5, "`(` after `min`");
    ExpectMistake(ReadRule("back { at 3: Front }", MakeScope()), 11, "`least` after `at`");
    ExpectMistake(ReadRule("rest", MakeScope()), 1, "or the name of a shape");
}

// ---- Texts that must not crash

TEST(Notation, ReadsTenThousandNotsInARow) {
    const Result<Condition> result =
        ReadCondition(Repeated("not ", 10'000) + "street.main", MakeScope());
    ASSERT_TRUE(result.has_value());
    EXPECT_EQ(result->mKind, ConditionKind::Not);
    EXPECT_EQ(result->mNots, 10'000U);
    ExpectMistake(ReadCondition(Repeated("not ", 10'000), MakeScope()), 40'001,
                  "but the text ends");
}

TEST(Notation, ReadsASumOfAHundredThousandTerms) {
    const Result<Calculation> result =
        ReadCalculation("1" + Repeated(" + lot.width", 99'999), MakeScope());
    ASSERT_TRUE(result.has_value());
    EXPECT_EQ(result->mTerms.size(), 100'000U);
    const Result<Condition> condition =
        ReadCondition(Repeated("street.main and ", 99'999) + "lot.corner", MakeScope());
    ASSERT_TRUE(condition.has_value());
    EXPECT_EQ(condition->mParts.size(), 100'000U);
}

TEST(Notation, GivesATreeOrAMistakeForEveryPrefix) {
    enum class Form : std::uint8_t { Calculation, Condition, Shares, Rule };
    Scope scope = MakeScope();
    scope.mRules.emplace_back("Frönt");
    const std::vector<std::pair<Form, std::string>> texts = {
        {Form::Rule, "back { 12.5: Front | rest: Yrad }"},
        {Form::Rule, "back { 12.5: Frönt | rest: Yrad }"},
        {Form::Calculation, "street.widht / 3.6"},
        {Form::Rule, "back { 11: Court | rest Green }"},
        {Form::Shares, "80%: 4 | 30%: 5"},
        {Form::Rule, "across from wing_side { 3: Front | rest: Green }"},
        {Form::Rule, "around from left { repeat 3 x 4: Green | at least 2: Bay | rest: Court }"},
        {Form::Shares, "rear_share: yes | 50%: no"},
        {Form::Shares, "rear_share: a | wide_share: b | front_depth: c | rest: d | rest: e"},
        {Form::Condition, "joined is yes and not yard is hook or building.storeys > 3"},
        {Form::Condition, "rank is big_cty or street.width is big_city or rank < 3"},
        {Form::Calculation, "min(colour, max(open_side, secret)) + (street.width - 1) * 2"},
        {Form::Calculation,
         Repeated("(", kMostBrackets + 1) + "1" + Repeated(")", kMostBrackets + 1)},
    };
    std::size_t prefixes = 0;
    for (const auto& [form, text] : texts) {
        for (std::size_t length = 0; length <= text.size(); ++length) {
            const std::string_view prefix = std::string_view(text).substr(0, length);
            bool read = false;
            std::int32_t column = 0;
            const auto check = [&](const auto& result) {
                read = result.has_value();
                column = read ? 1 : result.error().mColumn;
                if (!read) {
                    EXPECT_EQ(result.error().mCode, ErrorCode::RuleFileInvalid);
                    EXPECT_FALSE(result.error().mMessage.empty()) << prefix;
                }
            };
            switch (form) {
            case Form::Calculation:
                check(ReadCalculation(prefix, scope));
                break;
            case Form::Condition:
                check(ReadCondition(prefix, scope));
                break;
            case Form::Shares:
                check(ReadShares(prefix, scope));
                break;
            case Form::Rule:
                check(ReadRule(prefix, scope));
                break;
            }
            EXPECT_GE(column, 1) << prefix;
            EXPECT_LE(static_cast<std::size_t>(column), length + 1) << prefix;
            ++prefixes;
        }
    }
    EXPECT_GT(prefixes, 600U);
}

TEST(Notation, CallsResultsTheSameOnlyWhenBothAreTheSameNumberOrTheSameWord) {
    using CityGrammar::Detail::NumberOrWord;
    using CityGrammar::Detail::SameResult;
    EXPECT_TRUE(SameResult(NumberOrWord(2.0), NumberOrWord(2.0)));
    EXPECT_FALSE(SameResult(NumberOrWord(2.0), NumberOrWord(3.0)));
    EXPECT_TRUE(SameResult(NumberOrWord(std::string("brick")), NumberOrWord(std::string("brick"))));
    EXPECT_FALSE(
        SameResult(NumberOrWord(std::string("brick")), NumberOrWord(std::string("ochre"))));
    // A number is never a word, not even one that spells it.
    EXPECT_FALSE(SameResult(NumberOrWord(2.0), NumberOrWord(std::string("2"))));
    EXPECT_FALSE(SameResult(NumberOrWord(std::string("2")), NumberOrWord(2.0)));
}
