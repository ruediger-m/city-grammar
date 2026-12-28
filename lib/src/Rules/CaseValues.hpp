#pragma once

#include "Basics/Assert.hpp"
#include "Rules/Evaluation.hpp"
#include "Rules/Notation.hpp"
#include "Rules/RuleFile.hpp"

#include <cmath>
#include <cstddef>
#include <optional>
#include <string>
#include <string_view>
#include <variant>

// What the keys of a District Kind give one building: the first case of a key that applies and
// whose value is usable. BuildingValues.hpp and BuildingLook.hpp share it, so that both try cases
// the same way.

namespace CityGrammar::Detail {

/// A number that a case gave, and the number of the case, counted from 0.
struct FoundNumber {
    /// The number.
    double mValue = 0.0;
    /// The case that gave it.
    std::size_t mCase = 0;
};

/// The number that the first case of `cases` gives that applies at `place` with `facts` and whose
/// number is finite and accepted by `usable`, or none. `numberOf(value, caseNumber)` works out what
/// the `do` of a case gives, or none, in which case the next case is tried. `key` is the key of
/// the cases, which keys their rolls.
template <class T, class NumberOf, class Usable>
[[nodiscard]] std::optional<FoundNumber>
FirstNumber(Evaluator& evaluator, const Cases<T>& cases, std::string_view key,
            const FactValues& facts, const Place& place, NumberOf numberOf, Usable usable) {
    std::optional<std::size_t> at = evaluator.FirstCase(cases, key, facts, place);
    while (at.has_value()) {
        const std::optional<double> number = numberOf(cases[*at].mDo.mValue, *at);
        if (number.has_value() && std::isfinite(*number) && usable(*number)) {
            return FoundNumber{.mValue = *number, .mCase = *at};
        }
        at = evaluator.FirstCase(cases, key, facts, place, *at + 1);
    }
    return std::nullopt;
}

/// The number that the first case of the calculations `cases` gives that applies and whose number
/// is finite and accepted by `usable`, or none.
template <class Usable>
[[nodiscard]] std::optional<FoundNumber>
FirstCalculated(Evaluator& evaluator, const Cases<Calculation>& cases, std::string_view key,
                const FactValues& facts, const Place& place, Usable usable) {
    return FirstNumber(
        evaluator, cases, key, facts, place,
        [&](const Calculation& calculation, std::size_t /*caseNumber*/) {
            return evaluator.Calculate(calculation, facts, place);
        },
        usable);
}

/// A size in metres from `cases`: the first that applies with a number not below `lowest`, the
/// limit that the reader set for the key. `fallbackM` when none does.
[[nodiscard]] inline double FirstSize(Evaluator& evaluator, const Cases<Calculation>& cases,
                                      std::string_view key, const FactValues& facts,
                                      const Place& place, double fallbackM,
                                      Lowest lowest = Lowest::Zero) {
    const std::optional<FoundNumber> found =
        FirstCalculated(evaluator, cases, key, facts, place,
                        [lowest](double sizeM) { return IsAtLeast(sizeM, lowest); });
    return found.has_value() ? found->mValue : fallbackM;
}

/// The word that the first case of `cases` that applies gives, or none. Shares are picked with the
/// roll of their key and case. `wordOf` turns the result that shares pick into a Word; the reader
/// allows only words that it knows, so it gives one.
template <class Word, class WordOf>
[[nodiscard]] std::optional<Word>
FirstWord(Evaluator& evaluator, const Cases<WordOrShares<Word>>& cases, std::string_view key,
          const FactValues& facts, const Place& place, WordOf wordOf) {
    const std::optional<std::size_t> at = evaluator.FirstCase(cases, key, facts, place);
    if (!at.has_value()) {
        return std::nullopt;
    }
    const WordOrShares<Word>& value = cases[*at].mDo.mValue;
    if (const auto* word = std::get_if<Word>(&value)) {
        return *word;
    }
    const auto* shares = std::get_if<Shares>(&value);
    if (shares == nullptr) {
        return std::nullopt;
    }
    const NumberOrWord picked = evaluator.Pick(*shares, key, *at, place);
    const auto* name = std::get_if<std::string>(&picked);
    const std::optional<Word> word = name != nullptr ? wordOf(*name) : std::nullopt;
    CITY_GRAMMAR_ASSERT(word.has_value(), "the shares picked a word of the key");
    return word;
}

} // namespace CityGrammar::Detail
