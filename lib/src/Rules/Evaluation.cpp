#include "Rules/Evaluation.hpp"

#include "Basics/Assert.hpp"
#include "Basics/Hash.hpp"
#include "Rules/Facts.hpp"
#include "Rules/Notation.hpp"
#include "Rules/RuleFile.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

namespace CityGrammar::Detail {

namespace {

// The index in Facts() of `fact`, an entry of it.
std::size_t IndexOf(const Fact& fact) noexcept {
    return static_cast<std::size_t>(&fact - Facts().data());
}

// A roll in [0, 100) from a hash.
double Roll(std::uint64_t hash) noexcept {
    return ToUnitDouble(hash) * 100.0;
}

// `value`, or none when it isn't finite.
std::optional<double> Finite(double value) noexcept {
    if (!std::isfinite(value)) {
        return std::nullopt;
    }
    return value;
}

// The smaller of the two numbers of a Pair, so that both partners roll the same. A Lot without a
// partner is a Pair by itself.
std::size_t PairNumber(const Place& place) noexcept {
    return place.mPartner.has_value() ? std::min(place.mLot, *place.mPartner) : place.mLot;
}

// Whether a number compares as `comparison` says.
bool Compare(Comparison comparison, double left, double right) noexcept {
    switch (comparison) {
    case Comparison::Is:
        return left == right;
    case Comparison::Less:
        return left < right;
    case Comparison::LessOrEqual:
        return left <= right;
    case Comparison::Greater:
        return left > right;
    case Comparison::GreaterOrEqual:
        break;
    }
    return left >= right;
}

// The percentage of a part of shares, with the Sliders at their values; `rest` is none.
std::optional<double> PercentOf(const Share& share,
                                std::span<const SliderDefinition> sliders) noexcept {
    switch (share.mKind) {
    case ShareKind::Percent:
        return share.mPercent;
    case ShareKind::Slider:
        CITY_GRAMMAR_ASSERT(share.mSlider.mIndex < sliders.size(), "the Slider exists");
        return sliders[share.mSlider.mIndex].mValue;
    case ShareKind::Rest:
        break;
    }
    return std::nullopt;
}

// The index of the first of `count` percentages, each `percentAt(index)`, where `roll` is below
// their sum so far. When rounding leaves none, it is the last above 0, and when none is above 0,
// none.
template <typename PercentAt>
std::optional<std::size_t> PickIndex(std::size_t count, PercentAt percentAt, double roll) noexcept {
    double sum = 0.0;
    std::optional<std::size_t> lastAboveZero;
    for (std::size_t index = 0; index < count; ++index) {
        const double percent = percentAt(index);
        sum += percent;
        if (roll < sum) {
            return index;
        }
        if (percent > 0.0) {
            lastAboveZero = index;
        }
    }
    return lastAboveZero;
}

} // namespace

void FactValues::Set(std::string_view name, FactValue value) noexcept {
    const Fact* fact = FindFact(name);
    CITY_GRAMMAR_ASSERT(fact != nullptr, "the fact exists");
    if (fact == nullptr) {
        return;
    }
    switch (fact->mKind) {
    case FactKind::Number:
        CITY_GRAMMAR_ASSERT(std::holds_alternative<double>(value), "a number fact gets a number");
        break;
    case FactKind::YesNo:
        CITY_GRAMMAR_ASSERT(std::holds_alternative<bool>(value), "a yes-or-no fact gets a bool");
        break;
    case FactKind::Words:
        CITY_GRAMMAR_ASSERT(std::get_if<std::string>(&value) != nullptr &&
                                std::ranges::find(fact->mWords, *std::get_if<std::string>(
                                                                    &value)) != fact->mWords.end(),
                            "a fact with words gets one of its words");
        break;
    }
    mValues[IndexOf(*fact)] = std::move(value);
}

const FactValue& FactValues::Get(std::size_t fact) const noexcept {
    CITY_GRAMMAR_ASSERT(fact < mValues.size() && mValues[fact].has_value(),
                        "the place has the fact");
    // NOLINTNEXTLINE(bugprone-unchecked-optional-access): asserted above, as the comment says.
    return *mValues[fact];
}

const FactValue& FactValues::Get(std::string_view name) const noexcept {
    const Fact* fact = FindFact(name);
    CITY_GRAMMAR_ASSERT(fact != nullptr, "the fact exists");
    return Get(fact != nullptr ? IndexOf(*fact) : mValues.size());
}

NumberOrWord PickShare(const Shares& shares, std::span<const SliderDefinition> sliders,
                       double roll) noexcept {
    CITY_GRAMMAR_ASSERT(!shares.mParts.empty(), "shares have parts");
    double others = 0.0;
    for (const Share& share : shares.mParts) {
        others += PercentOf(share, sliders).value_or(0.0);
    }
    const std::optional<std::size_t> picked = PickIndex(
        shares.mParts.size(),
        [&](std::size_t part) {
            return PercentOf(shares.mParts[part], sliders).value_or(100.0 - others);
        },
        roll);
    CITY_GRAMMAR_ASSERT(picked.has_value(), "a part of the shares is above 0");
    return shares.mParts[picked.value_or(shares.mParts.size() - 1)].mResult;
}

Evaluator::Evaluator(const RuleFile& file, std::size_t districtKind, std::uint64_t seed) noexcept
    : mFile(&file), mKind(nullptr), mSeed(seed) {
    CITY_GRAMMAR_ASSERT(districtKind < file.mDistrictKinds.size(), "the District Kind exists");
    mKind = &file.mDistrictKinds[districtKind];
}

std::optional<double> Evaluator::Calculate(const Calculation& calculation, const FactValues& facts,
                                           const Place& place) {
    switch (calculation.mKind) {
    case CalculationKind::Number:
        return Finite(calculation.mNumber);
    case CalculationKind::Name: {
        const Name& name = calculation.mName;
        switch (name.mKind) {
        case NameKind::Slider:
            CITY_GRAMMAR_ASSERT(name.mIndex < mFile->mSliders.size(), "the Slider exists");
            return Finite(mFile->mSliders[name.mIndex].mValue);
        case NameKind::Choice: {
            const std::optional<NumberOrWord> result = ChoiceResult(name.mIndex, facts, place);
            if (!result.has_value()) {
                return std::nullopt;
            }
            CITY_GRAMMAR_ASSERT(std::holds_alternative<double>(*result),
                                "a Choice in a calculation gives numbers");
            const double* number = std::get_if<double>(&*result);
            return number != nullptr ? Finite(*number) : std::nullopt;
        }
        case NameKind::Fact: {
            const FactValue& value = facts.Get(name.mIndex);
            CITY_GRAMMAR_ASSERT(std::holds_alternative<double>(value),
                                "a fact in a calculation is a number");
            const double* number = std::get_if<double>(&value);
            return number != nullptr ? Finite(*number) : std::nullopt;
        }
        case NameKind::Rule:
        case NameKind::Shape:
            break;
        }
        CITY_GRAMMAR_ASSERT(false, "a calculation names only Sliders, Choices and facts");
        return std::nullopt;
    }
    case CalculationKind::Sum:
    case CalculationKind::Product: {
        CITY_GRAMMAR_ASSERT(!calculation.mTerms.empty() &&
                                calculation.mOperators.size() + 1 == calculation.mTerms.size(),
                            "an operator stands between each two terms");
        std::optional<double> result = Calculate(calculation.mTerms.front(), facts, place);
        for (std::size_t i = 1; i < calculation.mTerms.size() && result.has_value(); ++i) {
            const std::optional<double> term = Calculate(calculation.mTerms[i], facts, place);
            if (!term.has_value()) {
                return std::nullopt;
            }
            switch (calculation.mOperators[i - 1]) {
            case Operator::Plus:
                result = Finite(*result + *term);
                break;
            case Operator::Minus:
                result = Finite(*result - *term);
                break;
            case Operator::Times:
                result = Finite(*result * *term);
                break;
            case Operator::Divide:
                // A division by zero gives no value, so the case that asked doesn't apply.
                result = *term == 0.0 ? std::nullopt : Finite(*result / *term);
                break;
            }
        }
        return result;
    }
    case CalculationKind::Min:
    case CalculationKind::Max:
        break;
    }
    CITY_GRAMMAR_ASSERT(calculation.mTerms.size() == 2, "min and max have two terms");
    const std::optional<double> left = Calculate(calculation.mTerms[0], facts, place);
    const std::optional<double> right = Calculate(calculation.mTerms[1], facts, place);
    if (!left.has_value() || !right.has_value()) {
        return std::nullopt;
    }
    return calculation.mKind == CalculationKind::Min ? std::min(*left, *right)
                                                     : std::max(*left, *right);
}

std::optional<bool> Evaluator::Holds(const Condition& condition, const FactValues& facts,
                                     const Place& place) {
    switch (condition.mKind) {
    case ConditionKind::Fact: {
        CITY_GRAMMAR_ASSERT(condition.mName.mKind == NameKind::Fact, "the name is a fact");
        const FactValue& value = facts.Get(condition.mName.mIndex);
        CITY_GRAMMAR_ASSERT(std::holds_alternative<bool>(value), "the fact is yes or no");
        const bool* yes = std::get_if<bool>(&value);
        return yes != nullptr ? std::optional<bool>(*yes) : std::nullopt;
    }
    case ConditionKind::Compare: {
        CITY_GRAMMAR_ASSERT(condition.mSides.size() == 2, "a comparison has two sides");
        const std::optional<double> left = Calculate(condition.mSides[0], facts, place);
        const std::optional<double> right = Calculate(condition.mSides[1], facts, place);
        if (!left.has_value() || !right.has_value()) {
            return std::nullopt;
        }
        return Compare(condition.mComparison, *left, *right);
    }
    case ConditionKind::IsWord: {
        const Name& name = condition.mName;
        if (name.mKind == NameKind::Choice) {
            const std::optional<NumberOrWord> result = ChoiceResult(name.mIndex, facts, place);
            if (!result.has_value()) {
                return std::nullopt;
            }
            const std::string* word = std::get_if<std::string>(&*result);
            CITY_GRAMMAR_ASSERT(word != nullptr, "the Choice gives words");
            return word != nullptr && *word == condition.mWord;
        }
        CITY_GRAMMAR_ASSERT(name.mKind == NameKind::Fact, "the name is a fact or a Choice");
        const std::string* word = std::get_if<std::string>(&facts.Get(name.mIndex));
        CITY_GRAMMAR_ASSERT(word != nullptr, "the fact has words");
        return word != nullptr && *word == condition.mWord;
    }
    case ConditionKind::Not: {
        CITY_GRAMMAR_ASSERT(condition.mParts.size() == 1, "`not` has one part");
        const std::optional<bool> part = Holds(condition.mParts.front(), facts, place);
        if (!part.has_value()) {
            return std::nullopt;
        }
        return condition.mNots % 2 == 0 ? *part : !*part;
    }
    case ConditionKind::And:
    case ConditionKind::Or:
        break;
    }
    // Every part is asked, so that a part without a value makes the whole condition have none,
    // whatever the other parts say.
    const bool all = condition.mKind == ConditionKind::And;
    bool result = all;
    for (const Condition& part : condition.mParts) {
        const std::optional<bool> holds = Holds(part, facts, place);
        if (!holds.has_value()) {
            return std::nullopt;
        }
        result = all ? (result && *holds) : (result || *holds);
    }
    return result;
}

std::optional<NumberOrWord> Evaluator::ChoiceResult(std::size_t choice, const FactValues& facts,
                                                    const Place& place) {
    CITY_GRAMMAR_ASSERT(choice < mKind->mChoices.size(), "the Choice exists");
    const ChoiceDefinition& definition = mKind->mChoices[choice];
    const ChoiceKey key = ElementOf(choice, definition.mPer, place);
    if (const auto kept = mChoiceResults.find(key); kept != mChoiceResults.end()) {
        return kept->second;
    }
    std::optional<NumberOrWord> result = std::nullopt;
    // A Choice's own chance belongs to its element and name, and to the case, as a rule's does, so
    // that the chances of two cases are not rolled with the same number.
    const HashPrefix chanceWords = ChoiceWords(StreamId::Chance, definition, key);
    for (std::size_t i = 0; i < definition.mFrom.size(); ++i) {
        const Case<Shares>& fromCase = definition.mFrom[i];
        if (Applies(fromCase.mWhen, fromCase.mChance, chanceWords.Hash(i), facts, place)) {
            const double roll = Roll(ChoiceWords(StreamId::Choice, definition, key).Hash());
            result = PickShare(fromCase.mDo.mValue, mFile->mSliders, roll);
            break;
        }
    }
    mChoiceResults.emplace(key, result);
    return result;
}

void Evaluator::Keep(std::size_t choice, const Place& place, NumberOrWord result) {
    CITY_GRAMMAR_ASSERT(choice < mKind->mChoices.size(), "the Choice exists");
    mChoiceResults.emplace(ElementOf(choice, mKind->mChoices[choice].mPer, place),
                           std::move(result));
}

std::optional<NumberOrWord> Evaluator::ValueResult(const Value& value, const FactValues& facts,
                                                   const Place& place) {
    switch (value.mKind) {
    case ValueKind::Number:
        return value.mNumber;
    case ValueKind::Calculation:
        if (const std::optional<double> number = Calculate(value.mCalculation, facts, place)) {
            return *number;
        }
        return std::nullopt;
    case ValueKind::Name:
        if (value.mName.mKind == NameKind::Slider) {
            return mFile->mSliders[value.mName.mIndex].mValue;
        }
        if (value.mName.mKind == NameKind::Choice) {
            return ChoiceResult(value.mName.mIndex, facts, place);
        }
        return std::nullopt;
    case ValueKind::Word:
        return value.mWord;
    }
    return std::nullopt;
}

std::optional<NumberOrWord> Evaluator::Kept(std::size_t choice, const Place& place) const noexcept {
    CITY_GRAMMAR_ASSERT(choice < mKind->mChoices.size(), "the Choice exists");
    const auto kept = mChoiceResults.find(ElementOf(choice, mKind->mChoices[choice].mPer, place));
    return kept == mChoiceResults.end() ? std::nullopt : kept->second;
}

Evaluator::ChoiceKey Evaluator::ElementOf(std::size_t choice, ChoicePer per,
                                          const Place& place) noexcept {
    ChoiceKey key{.mChoice = choice, .mPhase = place.mPhase};
    switch (per) {
    case ChoicePer::District:
        key.mDistrict = place.mDistrict;
        break;
    case ChoicePer::Block:
        key.mBlock = place.mBlock;
        break;
    case ChoicePer::Lot:
        key.mBlock = place.mBlock;
        key.mLot = place.mLot;
        break;
    case ChoicePer::Pair:
        key.mBlock = place.mBlock;
        key.mLot = PairNumber(place);
        break;
    case ChoicePer::Building:
        key.mBlock = place.mBlock;
        key.mLot = place.mLot;
        key.mBuilding = place.mBuilding;
        break;
    }
    return key;
}

HashPrefix Evaluator::ChoiceWords(StreamId stream, const ChoiceDefinition& definition,
                                  const ChoiceKey& key) const noexcept {
    const auto per = static_cast<std::uint64_t>(definition.mPer);
    const std::uint64_t name = HashText(definition.mName);
    switch (definition.mPer) {
    case ChoicePer::District:
        return {mSeed, stream, key.mPhase, per, key.mDistrict, name};
    case ChoicePer::Block:
        return {mSeed, stream, key.mPhase, per, key.mBlock, name};
    case ChoicePer::Lot:
    case ChoicePer::Pair:
        // For a Pair, mLot is already the smaller number of the two partners.
        return {mSeed, stream, key.mPhase, per, key.mBlock, key.mLot, name};
    case ChoicePer::Building:
        break;
    }
    return {mSeed, stream, key.mPhase, per, key.mBlock, key.mLot, key.mBuilding, name};
}

NumberOrWord Evaluator::Pick(const Shares& shares, std::string_view ruleName,
                             std::size_t caseNumber, const Place& place) const noexcept {
    return PickShare(shares, mFile->mSliders,
                     Roll(RuleRoll(StreamId::Shares, place, ruleName, caseNumber)));
}

bool Evaluator::Applies(const std::optional<Located<Condition>>& when,
                        const std::optional<Located<Calculation>>& chance, std::uint64_t roll,
                        const FactValues& facts, const Place& place) {
    if (when.has_value()) {
        const std::optional<bool> holds = Holds(when->mValue, facts, place);
        if (!holds.value_or(false)) {
            return false;
        }
    }
    if (chance.has_value()) {
        const std::optional<double> percent = Calculate(chance->mValue, facts, place);
        // The roll is in [0, 100), so chance 0 never applies and chance 100 always does.
        return percent.has_value() && Roll(roll) < *percent;
    }
    return true;
}

std::uint64_t Evaluator::RuleRoll(StreamId stream, const Place& place, std::string_view ruleName,
                                  std::size_t caseNumber) const noexcept {
    return Hash(mSeed, stream, place.mPhase, place.mBlock, place.mLot, place.mPiece,
                HashText(ruleName), caseNumber);
}

std::vector<double> BelongsShares(const RuleFile& file, const FactValues& everywhere) noexcept {
    std::vector<double> shares(file.mDistrictKinds.size());
    double sum = 0.0;
    for (std::size_t kind = 0; kind < file.mDistrictKinds.size(); ++kind) {
        // `belongs` asks only about the facts for everywhere and the Sliders, so it rolls nothing.
        Evaluator evaluator(file, kind, 0);
        for (const BelongsCase& belongsCase : file.mDistrictKinds[kind].mBelongs) {
            if (evaluator.Holds(belongsCase.mWhen.mValue, everywhere, Place{}).value_or(false)) {
                shares[kind] = belongsCase.mShare.mValue;
                break;
            }
        }
        sum += shares[kind];
    }
    for (double& share : shares) {
        share = sum > 0.0 ? share * 100.0 / sum : 0.0;
    }
    return shares;
}

std::optional<std::size_t> PickBelongs(const RuleFile& file, const FactValues& everywhere,
                                       std::uint64_t hash) noexcept {
    const std::vector<double> shares = BelongsShares(file, everywhere);
    return PickIndex(shares.size(), [&](std::size_t kind) { return shares[kind]; }, Roll(hash));
}

} // namespace CityGrammar::Detail
