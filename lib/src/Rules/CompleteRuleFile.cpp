#include "Rules/CompleteRuleFile.hpp"

#include "Rules/Notation.hpp"
#include "Rules/RuleFile.hpp"
#include "Rules/Suggestion.hpp"
#include "Rules/Techniques.hpp"
#include "Rules/TomlInput.hpp"

#include <CityGrammar/Result.hpp>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <format>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

namespace CityGrammar::Detail {

namespace {

constexpr double kMostPercent = 100.0;

// Whether `a` and `b` are the same place in the file.
bool SamePlace(FilePosition a, FilePosition b) {
    return !Before(a, b) && !Before(b, a);
}

std::string Join(std::string_view path, std::string_view key) {
    return std::format("{}.{}", path, key);
}

// The words as a message lists them, such as "`green`, `join` or `cut`".
std::string OneOf(std::span<const std::string_view> words) {
    std::string text;
    for (std::size_t index = 0; index < words.size(); ++index) {
        if (index > 0) {
            text += index + 1 == words.size() ? " or " : ", ";
        }
        text += std::format("`{}`", words[index]);
    }
    return text;
}

// The names of the techniques of `section`.
std::vector<std::string_view> TechniqueNames(TechniqueSection section) {
    std::vector<std::string_view> names;
    for (const TechniqueDefinition& technique : Techniques()) {
        if (technique.mSection == section) {
            names.push_back(technique.mName);
        }
    }
    return names;
}

// The keys that `technique` takes.
std::vector<std::string_view> KeysOf(const TechniqueDefinition& technique) {
    std::vector<std::string_view> keys;
    for (const TechniqueKey& key : technique.mKeys) {
        keys.push_back(key.mKey);
    }
    return keys;
}

// What `key` is, for a message: "a number above 0", "a percentage from 0 to 100", "one of ...".
std::string WhatItIs(const TechniqueKey& key) {
    switch (key.mKind) {
    case TechniqueValueKind::Number:
        return std::format("a {} {} {}", key.mWhole ? "whole number" : "number",
                           key.mAboveLowest ? "above" : "of at least", key.mLowest);
    case TechniqueValueKind::Percentage:
        return "a percentage from 0 to 100";
    case TechniqueValueKind::Word:
        break;
    }
    return std::format("one of {}", OneOf(key.mWords));
}

// The value of `technique` whose key is "technique", or null.
const TechniqueValue* TechniqueWord(const Technique& technique) {
    const auto found = std::ranges::find(technique.mValues, "technique", &TechniqueValue::mKey);
    return found == technique.mValues.end() ? nullptr : &*found;
}

// The technique that `technique` names as one plain word, in `section`, or null.
const TechniqueDefinition* DefinitionOf(const std::optional<Technique>& technique,
                                        TechniqueSection section) {
    const std::optional<std::string_view> word = PlainWord(CasesOf(technique, "technique"));
    const TechniqueDefinition* found = word.has_value() ? FindTechnique(*word) : nullptr;
    return found != nullptr && found->mSection == section ? found : nullptr;
}

class Checker {
public:
    explicit Checker(const RuleFile& file) : mFile(file) {}

    std::optional<Error> Check() {
        const std::vector<DistrictKind>& kinds = mFile.mDistrictKinds;
        if (kinds.empty()) {
            Report({.mLine = 1, .mColumn = 1}, "",
                   "the file has no District Kind, and a Settlement needs at least one, such as "
                   "`[village]` with `belongs`, `streets`, `lots` and `placement`");
            return mFirst;
        }
        if (std::ranges::all_of(kinds,
                                [](const DistrictKind& kind) { return kind.mBelongs.empty(); })) {
            Report(kinds.front().mPosition, Join(kinds.front().mName, "belongs"),
                   "no District Kind has a `belongs` that isn't empty, so no Phase can use one: "
                   "give at least one a share, such as `belongs = [ { when = \"rank is village\", "
                   "share = 100 } ]`");
        }
        for (const DistrictKind& kind : kinds) {
            CheckKind(kind);
        }
        return mFirst;
    }

private:
    void Report(FilePosition position, std::string path, std::string message) {
        if (!mFirst.has_value() || Before(position, {mFirst->mLine, mFirst->mColumn})) {
            mFirst = Error{.mCode = ErrorCode::RuleFileInvalid,
                           .mMessage = std::move(message),
                           .mKeyPath = std::move(path),
                           .mLine = position.mLine,
                           .mColumn = position.mColumn};
        }
    }

    // The District Kind that `kind` is based on, or null.
    [[nodiscard]] const DistrictKind* BaseOf(const DistrictKind& kind) const {
        if (kind.mBasedOn.empty()) {
            return nullptr;
        }
        const auto found =
            std::ranges::find(mFile.mDistrictKinds, kind.mBasedOn, &DistrictKind::mName);
        return found == mFile.mDistrictKinds.end() ? nullptr : &*found;
    }

    void CheckKind(const DistrictKind& kind) {
        const DistrictKind* base = BaseOf(kind);
        const auto checkSection = [&](const std::optional<Technique>& technique,
                                      const std::optional<Technique>* baseTechnique,
                                      TechniqueSection which) {
            const std::string_view name = SectionName(which);
            if (!technique.has_value()) {
                Report(kind.mPosition, Join(kind.mName, name),
                       std::format("the District Kind `{}` has no `{}`, which says {}", kind.mName,
                                   name, SectionPurpose(which)));
                return;
            }
            // Taken over from the base when its first key stands where the base's does. Then a
            // mistake in it is the base's: reported where it stands, under the base's name, and
            // so only once.
            const bool takenOver = baseTechnique != nullptr && baseTechnique->has_value() &&
                                   !technique->mValues.empty() &&
                                   !(*baseTechnique)->mValues.empty() &&
                                   SamePlace(technique->mValues.front().mPosition,
                                             (*baseTechnique)->mValues.front().mPosition);
            CheckTechnique(kind, takenOver ? *base : kind, *technique, which);
        };
        checkSection(kind.mStreets, base != nullptr ? &base->mStreets : nullptr,
                     TechniqueSection::Streets);
        checkSection(kind.mLots, base != nullptr ? &base->mLots : nullptr, TechniqueSection::Lots);

        if (kind.mStoreys.empty()) {
            Report(kind.mPosition, Join(kind.mName, "placement.storeys"),
                   std::format("the District Kind `{}` has no `storeys` in `placement`, which says "
                               "how many storeys its buildings have, such as `storeys = 3`",
                               kind.mName));
        }
        if (std::ranges::find(kind.mPlacementRules, "Lot", &RuleDefinition::mName) ==
            kind.mPlacementRules.end()) {
            Report(kind.mPosition, Join(kind.mName, "placement.Lot"),
                   std::format("the District Kind `{}` has no rule `Lot` in `placement`, which "
                               "every Lot starts from, such as `Lot = \"back {{ 12: Front | rest: "
                               "Yard }}\"`",
                               kind.mName));
        }
        const TechniqueDefinition* streets = DefinitionOf(kind.mStreets, TechniqueSection::Streets);
        if (!kind.mMainBuildingsFit.has_value()) {
            Report(kind.mPosition, Join(kind.mName, "main_buildings_per_100_m"),
                   std::format("the District Kind `{}` doesn't say how many Main Buildings fit: "
                               "it needs `main_buildings_per_100_m`{}",
                               kind.mName,
                               streets != nullptr && streets->mNeedsPer100M
                                   ? ""
                                   : " or `main_buildings_per_hectare`"));
        } else if (streets != nullptr && streets->mNeedsPer100M &&
                   kind.mMainBuildingsFit->mPer != MainBuildingsPer::HundredMetresOfStreetFront) {
            Report(kind.mPosition, Join(kind.mName, "main_buildings_per_100_m"),
                   std::format("the streets `{}` are laid out by their street front, so the "
                               "District Kind `{}` needs `main_buildings_per_100_m`, not "
                               "`main_buildings_per_hectare`",
                               streets->mName, kind.mName));
        }
    }

    // Checks `technique`, the `section` of `kind`, which `owner` writes: `kind` itself, or the
    // District Kind it is based on when it takes the section over.
    void CheckTechnique(const DistrictKind& kind, const DistrictKind& owner,
                        const Technique& technique, TechniqueSection section) {
        const std::string_view sectionName = SectionName(section);
        const std::string path = Join(owner.mName, sectionName);
        const std::vector<std::string_view> names = TechniqueNames(section);
        const TechniqueValue* named = TechniqueWord(technique);
        if (named == nullptr) {
            Report(owner.mPosition, Join(path, "technique"),
                   std::format("the `{}` of `{}` name no `technique`, such as `technique = "
                               "\"{}\"`",
                               sectionName, owner.mName, names.front()));
            return;
        }
        const std::optional<std::string_view> word = PlainWord(&named->mValue);
        if (!word.has_value()) {
            Report(named->mPosition, Join(path, "technique"),
                   std::format("`technique` is one plain word, such as `{}`, not a choice or a "
                               "list of cases: which values the `{}` need has to be clear "
                               "without a roll",
                               names.front(), sectionName));
            return;
        }
        const FilePosition wordPosition = named->mValue.front().mDo.mPosition;
        const TechniqueDefinition* definition = FindTechnique(*word);
        if (definition == nullptr) {
            Report(wordPosition, Join(path, "technique"),
                   WithSuggestion(std::format("no technique of `{}` called `{}`: it is {}",
                                              sectionName, *word, OneOf(names)),
                                  SuggestName(*word, names)));
            return;
        }
        if (definition->mSection != section) {
            Report(wordPosition, Join(path, "technique"),
                   std::format("`{}` is a technique of `{}`, not of `{}`, whose techniques are {}",
                               *word, SectionName(definition->mSection), sectionName,
                               OneOf(names)));
            return;
        }
        const std::vector<std::string_view> keys = KeysOf(*definition);
        for (const TechniqueValue& value : technique.mValues) {
            if (&value == named) {
                continue;
            }
            const std::string valuePath = Join(path, value.mKey);
            const TechniqueKey* key = FindTechniqueKey(*definition, value.mKey);
            if (key == nullptr) {
                std::string message =
                    std::format("the technique `{}` takes no `{}`", definition->mName, value.mKey);
                const std::optional<std::string_view> suggestion = SuggestName(value.mKey, keys);
                if (suggestion.has_value()) {
                    message = WithSuggestion(std::move(message), suggestion);
                } else {
                    message += keys.empty() ? std::string(": it takes no value besides `technique`")
                                            : std::format(": it takes {}", OneOf(keys));
                }
                Report(value.mPosition, valuePath, std::move(message));
                continue;
            }
            if (key->mPlainWord && !PlainWord(&value.mValue).has_value()) {
                Report(value.mPosition, valuePath,
                       std::format("`{}` is one plain word, {}, not a choice or a list of cases",
                                   key->mKey, OneOf(key->mWords)));
            }
            CheckValue(kind, *key, value.mValue, valuePath);
            if (!key->mWith.empty() && CasesOf(technique, key->mWith) == nullptr) {
                Report(value.mPosition, valuePath,
                       std::format("`{}` goes together with `{}`, which the `{}` of `{}` lack",
                                   key->mKey, key->mWith, sectionName, owner.mName));
            }
            if (!key->mNotWith.empty() && CasesOf(technique, key->mNotWith) != nullptr) {
                Report(value.mPosition, valuePath,
                       std::format("`{}` can't go with `{}`, which the `{}` of `{}` have too: "
                                   "leave one of them out",
                                   key->mKey, key->mNotWith, sectionName, owner.mName));
            }
        }
        for (const TechniqueKey& key : definition->mKeys) {
            if (key.mNeeded && CasesOf(technique, key.mKey) == nullptr) {
                Report(named->mPosition, Join(path, key.mKey),
                       std::format("the `{}` of `{}` lack `{}`, which the technique `{}` needs: "
                                   "{}",
                                   sectionName, owner.mName, key.mKey, definition->mName,
                                   WhatItIs(key)));
            }
        }
    }

    // The mistake in the plain number `number` of `key`, if any. `what` says where it comes from,
    // such as "the choice `size` gives 0, but ".
    [[nodiscard]] static std::optional<std::string>
    NumberMistake(const TechniqueKey& key, double number, const std::string& what) {
        if (key.mKind == TechniqueValueKind::Word) {
            return std::format("{}`{}` is {}, not a number", what, key.mKey, WhatItIs(key));
        }
        const bool tooLow = key.mAboveLowest ? !(number > key.mLowest) : !(number >= key.mLowest);
        const bool tooHigh = key.mKind == TechniqueValueKind::Percentage && number > kMostPercent;
        const bool notWhole = key.mWhole && std::floor(number) != number;
        if (tooLow || tooHigh || notWhole) {
            return std::format("{}`{}` is {}, not {}", what, key.mKey, WhatItIs(key), number);
        }
        return std::nullopt;
    }

    // The mistake in the word `word` of `key`, if any. `what` says where it comes from, such as
    // "the choice `size` can give `wide`, but ", and is empty for a word that stands there.
    [[nodiscard]] static std::optional<std::string>
    WordMistake(const TechniqueKey& key, std::string_view word, const std::string& what) {
        if (key.mKind != TechniqueValueKind::Word) {
            return std::format("{}`{}` is {}", what, key.mKey, WhatItIs(key));
        }
        if (std::ranges::find(key.mWords, word) != key.mWords.end()) {
            return std::nullopt;
        }
        const std::string mistake =
            what.empty() ? std::format("`{}` is {}, not `{}`", key.mKey, WhatItIs(key), word)
                         : std::format("{}`{}` is {}", what, key.mKey, WhatItIs(key));
        return WithSuggestion(mistake, SuggestName(word, key.mWords));
    }

    void CheckValue(const DistrictKind& kind, const TechniqueKey& key, const Cases<Value>& cases,
                    const std::string& path) {
        // A list of cases has an index in its path. One case without `when` and `chance` was
        // most likely a plain value.
        const bool list = cases.size() > 1 ||
                          (cases.size() == 1 &&
                           (cases.front().mWhen.has_value() || cases.front().mChance.has_value()));
        for (std::size_t i = 0; i < cases.size(); ++i) {
            const Located<Value>& located = cases[i].mDo;
            const std::string casePath = list ? std::format("{}[{}].do", path, i) : path;
            if (std::optional<std::string> message = ValueMistake(kind, key, located.mValue)) {
                Report(located.mPosition, casePath, std::move(*message));
            }
        }
    }

    [[nodiscard]] std::optional<std::string>
    ValueMistake(const DistrictKind& kind, const TechniqueKey& key, const Value& value) const {
        const bool word = key.mKind == TechniqueValueKind::Word;
        switch (value.mKind) {
        case ValueKind::Number:
            return NumberMistake(key, value.mNumber, "");
        case ValueKind::Calculation:
            if (word) {
                return std::format("`{}` is {}, not a calculation", key.mKey, WhatItIs(key));
            }
            if (value.mCalculation.mKind == CalculationKind::Number) {
                return NumberMistake(key, value.mCalculation.mNumber, "");
            }
            return std::nullopt;
        case ValueKind::Name:
            return value.mName.mKind == NameKind::Slider ? SliderMistake(key, value.mName)
                                                         : ChoiceMistake(kind, key, value.mName);
        case ValueKind::Word:
            break;
        }
        if (word) {
            return WordMistake(key, value.mWord, "");
        }
        std::vector<std::string_view> names;
        for (const SliderDefinition& slider : mFile.mSliders) {
            names.emplace_back(slider.mName);
        }
        for (const ChoiceDefinition& choice : kind.mChoices) {
            names.emplace_back(choice.mName);
        }
        return WithSuggestion(std::format("`{}` is {}, and `{}` is no Slider or choice", key.mKey,
                                          WhatItIs(key), value.mWord),
                              SuggestName(value.mWord, names));
    }

    [[nodiscard]] std::optional<std::string> SliderMistake(const TechniqueKey& key,
                                                           const Name& name) const {
        if (name.mIndex >= mFile.mSliders.size()) {
            return std::nullopt;
        }
        const SliderDefinition& slider = mFile.mSliders[name.mIndex];
        if (key.mKind == TechniqueValueKind::Word) {
            return std::format("`{}` is {}, and the Slider `{}` gives a number", key.mKey,
                               WhatItIs(key), slider.mName);
        }
        if (key.mKind == TechniqueValueKind::Percentage && slider.mUnit != SliderUnit::Percent) {
            return std::format("`{}` is a percentage, so its Slider has to be one in percent, "
                               "with `unit = \"%\"`, and `{}` is in metres",
                               key.mKey, slider.mName);
        }
        return std::nullopt;
    }

    [[nodiscard]] static std::optional<std::string>
    ChoiceMistake(const DistrictKind& kind, const TechniqueKey& key, const Name& name) {
        if (name.mIndex >= kind.mChoices.size()) {
            return std::nullopt;
        }
        const ChoiceDefinition& choice = kind.mChoices[name.mIndex];
        for (const NumberOrWord& result : choice.mResults) {
            if (const double* number = std::get_if<double>(&result)) {
                const std::string what =
                    std::format("the choice `{}` can give {}, but ", choice.mName, *number);
                if (std::optional<std::string> message = NumberMistake(key, *number, what)) {
                    return message;
                }
                continue;
            }
            const std::string* text = std::get_if<std::string>(&result);
            if (text == nullptr) {
                continue;
            }
            if (std::optional<std::string> message = WordMistake(
                    key, *text,
                    std::format("the choice `{}` can give `{}`, but ", choice.mName, *text))) {
                return message;
            }
        }
        return std::nullopt;
    }

    const RuleFile& mFile;
    std::optional<Error> mFirst;
};

} // namespace

Result<void> CheckComplete(const RuleFile& file) noexcept {
    if (std::optional<Error> mistake = Checker(file).Check()) {
        return Unexpected(std::move(*mistake));
    }
    return {};
}

} // namespace CityGrammar::Detail
