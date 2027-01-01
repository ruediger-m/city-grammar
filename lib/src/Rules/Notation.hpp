#pragma once

#include "Basics/CopySafeVariant.hpp"
#include "Rules/Facts.hpp"

#include <CityGrammar/Result.hpp>

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

// Reads one text of a Rule File's notation, such as "street.width / 3.6" or
// "back { 12.5: Front | rest: Yard }", into a tree, and checks it against the names its Scope
// allows. Nothing here carries a rule out.
//
// A mistake comes back as an Error with ErrorCode::RuleFileInvalid, a sentence in mMessage, and in
// mColumn the code point of the text where the mistake starts, counted from 1. mLine and mKeyPath
// stay empty: the reader of the whole Rule File fills them in. Of several mistakes, the one that
// starts first in the text wins, and after a mistake of syntax nothing further is looked for.
//
// Nothing that nests can overflow the stack, whether while reading, destroying or later carrying
// out a tree: brackets nest at most kMostBrackets deep, and chains of the same level, such as a sum
// of many terms or many `not` in a row, are kept as flat lists.

namespace CityGrammar::Detail {

/// How deep brackets may nest, those of `min` and `max` included.
inline constexpr std::size_t kMostBrackets = 100;

/// The unit of a Slider.
enum class SliderUnit : std::uint8_t {
    /// Metres.
    Metres,
    /// Percent, from 0 to 100.
    Percent,
};

/// A Slider that a text may use.
struct Slider {
    /// Its name, such as "rear_share".
    std::string mName = {};
    /// Its unit.
    SliderUnit mUnit = SliderUnit::Metres;
    /// The largest value it can take, in its unit: finite and not below 0.
    double mMax = 0.0;
};

/// A number or a word, such as a result of a choice or of shares.
using NumberOrWord = CopySafeVariant<double, std::string>;

/// Whether `first` and `second` are the same number or the same word, as every step compares the
/// results of a Choice or of shares. Unlike ==, it can't throw.
[[nodiscard]] bool SameResult(const NumberOrWord& first, const NumberOrWord& second) noexcept;

/// A choice of the District Kind, which a text may name.
struct Choice {
    /// Its name, such as "paired_side".
    std::string mName = {};
    /// The results it can have, each a number or a word.
    std::vector<NumberOrWord> mResults = {};
    /// Whether this text may use it. A choice that exists but may not be used here is still
    /// passed in, so that the message can say so.
    bool mAllowed = true;
};

/// The names a text may use.
struct Scope {
    /// The Sliders.
    std::vector<Slider> mSliders = {};
    /// The choices of the District Kind, the ones that may not be used here included.
    std::vector<Choice> mChoices = {};
    /// The names of the facts that may be used here, out of Facts(). FactsIn() gives the ones of a
    /// section.
    std::vector<std::string> mFacts = {};
    /// For rules: the section the text stands in.
    Section mSection = Section::Placement;
    /// For rules: the names of the rules of that section.
    std::vector<std::string> mRules = {};
};

/// What a name in a tree stands for.
enum class NameKind : std::uint8_t {
    /// A Slider: Name::mIndex is its index in Scope::mSliders.
    Slider,
    /// A choice: Name::mIndex is its index in Scope::mChoices.
    Choice,
    /// A fact: Name::mIndex is its index in Facts().
    Fact,
    /// A rule of the section: Name::mIndex is its index in Scope::mRules.
    Rule,
    /// A shape from the table: Name::mIndex is its index in Shapes().
    Shape,
};

/// A name in a tree, resolved.
struct Name {
    /// What it stands for.
    NameKind mKind = NameKind::Slider;
    /// Where to find it, as NameKind says.
    std::size_t mIndex = 0;
    /// The name as it stands in the text.
    std::string mText = {};
    /// Where it starts in the text, in code points from 0.
    std::size_t mOffset = 0;
};

/// What a node of a Calculation is.
enum class CalculationKind : std::uint8_t {
    /// A number: Calculation::mNumber.
    Number,
    /// A Slider, a choice whose results are all numbers, or a fact that is a number:
    /// Calculation::mName.
    Name,
    /// Calculation::mTerms, joined by Calculation::mOperators, which are `+` and `-`.
    Sum,
    /// Calculation::mTerms, joined by Calculation::mOperators, which are `*` and `/`.
    Product,
    /// The smaller of the two Calculation::mTerms.
    Min,
    /// The larger of the two Calculation::mTerms.
    Max,
};

/// An operator of a sum or a product.
enum class Operator : std::uint8_t {
    /// `+`
    Plus,
    /// `-`
    Minus,
    /// `*`
    Times,
    /// `/`
    Divide,
};

/// A calculation, such as `street.width / 3.6`, which gives a number: a length in metres, an area
/// in square metres, a count or a percentage.
struct Calculation {
    /// What the node is.
    CalculationKind mKind = CalculationKind::Number;
    /// Where it starts in the text, in code points from 0.
    std::size_t mOffset = 0;
    /// The number, for CalculationKind::Number.
    double mNumber = 0.0;
    /// The name, for CalculationKind::Name.
    Name mName = {};
    /// The terms in order, for Sum and Product, and the two for Min and Max.
    std::vector<Calculation> mTerms = {};
    /// For Sum and Product: mOperators[i] stands between mTerms[i] and mTerms[i + 1].
    std::vector<Operator> mOperators = {};
};

/// What a node of a Condition is.
enum class ConditionKind : std::uint8_t {
    /// A yes-or-no fact alone: Condition::mName.
    Fact,
    /// Two Calculation::mSides compared with Condition::mComparison.
    Compare,
    /// Whether Condition::mName, which has words as values, is Condition::mWord.
    IsWord,
    /// Condition::mParts[0], negated Condition::mNots times.
    Not,
    /// All of Condition::mParts.
    And,
    /// Any of Condition::mParts.
    Or,
};

/// How two numbers are compared.
enum class Comparison : std::uint8_t {
    /// `is`: equal.
    Is,
    /// `<`
    Less,
    /// `<=`
    LessOrEqual,
    /// `>`
    Greater,
    /// `>=`
    GreaterOrEqual,
};

/// A condition, such as `lot.corner or street.main`, which gives yes or no.
struct Condition {
    /// What the node is.
    ConditionKind mKind = ConditionKind::Fact;
    /// Where it starts in the text, in code points from 0.
    std::size_t mOffset = 0;
    /// The yes-or-no fact for Fact, and the name with words as values for IsWord.
    Name mName = {};
    /// The word, for IsWord: one of the values of mName.
    std::string mWord = {};
    /// The comparison, for Compare.
    Comparison mComparison = Comparison::Is;
    /// The left and the right side, for Compare.
    std::vector<Calculation> mSides = {};
    /// The part that is negated, for Not, and the parts in order, for And and Or.
    std::vector<Condition> mParts = {};
    /// How many `not` stand in a row, for Not: an even number cancels out.
    std::size_t mNots = 0;
};

/// What a share is.
enum class ShareKind : std::uint8_t {
    /// A percentage: Share::mPercent.
    Percent,
    /// A Slider in percent: Share::mSlider.
    Slider,
    /// `rest`: what the others leave.
    Rest,
};

/// One part of Shares, such as `80%: 4`.
struct Share {
    /// What the share is.
    ShareKind mKind = ShareKind::Percent;
    /// Where the part starts in the text, in code points from 0.
    std::size_t mOffset = 0;
    /// The percentage, from 0 to 100, for ShareKind::Percent.
    double mPercent = 0.0;
    /// The Slider, for ShareKind::Slider.
    Name mSlider = {};
    /// The result that the share gets, a number or a word.
    NumberOrWord mResult = 0.0;
};

/// Shares, such as `80%: 4 | 20%: 5`, which pick a result by chance.
struct Shares {
    /// Where they start in the text, in code points from 0.
    std::size_t mOffset = 0;
    /// The parts in order.
    std::vector<Share> mParts = {};
};

/// What a Rule is.
enum class RuleKind : std::uint8_t {
    /// The name of a shape alone: Rule::mShape.
    Shape,
    /// A cut into parts: Rule::mDirection, Rule::mFrom and Rule::mParts.
    Cut,
};

/// The way a cut goes.
enum class CutDirection : std::uint8_t {
    /// From the street to the back.
    Back,
    /// Along the street.
    Across,
    /// Upwards, storey by storey.
    Up,
    /// In rings from the edge inwards, outermost first. Only in Placement.
    Around,
};

/// The side a cut starts from, as seen from the street.
enum class SideKind : std::uint8_t {
    /// `paired_side`: the side of the neighbour it pairs with.
    PairedSide,
    /// `left`
    Left,
    /// `right`
    Right,
    /// A choice whose results are only `left` and `right`: Side::mChoice.
    Choice,
};

/// The side after `from`.
struct Side {
    /// Which side.
    SideKind mKind = SideKind::Left;
    /// Where it starts in the text, in code points from 0.
    std::size_t mOffset = 0;
    /// The choice, for SideKind::Choice.
    Name mChoice = {};
};

/// What the size of a part of a cut is.
enum class SizeKind : std::uint8_t {
    /// One calculation, a length in metres.
    Length,
    /// Two calculations with `x` between them, a width and a depth in metres.
    Rectangle,
    /// `repeat` and a calculation: parts of that length as often as they fit.
    Repeat,
    /// `at least` and a calculation, a length in metres.
    AtLeast,
    /// `rest`: what the others leave, shared equally among all `rest`.
    Rest,
};

/// One part of a cut, such as `12.5: Front`.
struct CutPart {
    /// What the size is.
    SizeKind mKind = SizeKind::Rest;
    /// Where the part starts in the text, in code points from 0.
    std::size_t mOffset = 0;
    /// The calculations of the size: none for Rest, two for Rectangle, else one.
    std::vector<Calculation> mSizes = {};
    /// The shape the part becomes: a rule of the section or a shape from the table.
    Name mShape = {};
};

/// A rule, such as `back { 12.5: Front | rest: Yard }` or `Court`.
struct Rule {
    /// What the rule is.
    RuleKind mKind = RuleKind::Shape;
    /// Where it starts in the text, in code points from 0.
    std::size_t mOffset = 0;
    /// The shape, for RuleKind::Shape: a rule of the section or a shape from the table.
    Name mShape = {};
    /// The way the cut goes, for RuleKind::Cut.
    CutDirection mDirection = CutDirection::Back;
    /// The side after `from`, for RuleKind::Cut, when there is one.
    std::optional<Side> mFrom = std::nullopt;
    /// The parts, for RuleKind::Cut, in order.
    std::vector<CutPart> mParts = {};
};

/// The words of a side after `from`, such as "paired_side", in the order of SideKind. The kind
/// SideKind::Choice has none.
[[nodiscard]] std::span<const std::string_view> SideWords() noexcept;

/// Reads a calculation, such as `street.width / 3.6`. Its names must be numbers: number facts,
/// Sliders, and choices whose results are all numbers. Returns ErrorCode::RuleFileInvalid on a
/// mistake, as the top of this file says.
[[nodiscard]] Result<Calculation> ReadCalculation(std::string_view text,
                                                  const Scope& scope) noexcept;

/// Reads a condition, such as `lot.corner or street.main` or `rank is big_city`. Returns
/// ErrorCode::RuleFileInvalid on a mistake, as the top of this file says.
[[nodiscard]] Result<Condition> ReadCondition(std::string_view text, const Scope& scope) noexcept;

/// Reads shares, such as `80%: 4 | 20%: 5` or `rear_share: yes | rest: no`. Without `rest` the
/// percentages add up to exactly 100. With it, they and every Slider at its max add up to at most
/// 100. Returns ErrorCode::RuleFileInvalid on a mistake, as the top of this file says.
[[nodiscard]] Result<Shares> ReadShares(std::string_view text, const Scope& scope) noexcept;

/// Reads a rule of Scope::mSection: a cut, such as `back { 12.5: Front | rest: Yard }`, or the name
/// of a shape alone. Returns ErrorCode::RuleFileInvalid on a mistake, as the top of this file says.
[[nodiscard]] Result<Rule> ReadRule(std::string_view text, const Scope& scope) noexcept;

} // namespace CityGrammar::Detail
