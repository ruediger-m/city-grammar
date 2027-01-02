#include "Rules/RulesHasher.hpp"

#include "Basics/Assert.hpp"
#include "Rules/Notation.hpp"
#include "Rules/RuleFile.hpp"

#include <cstdint>
#include <vector>

namespace CityGrammar::Detail {

void RulesHasher::Add(const Name& name) {
    // mText says what mIndex says, and mOffset is where the name stands in its text.
    const auto& [kind, index, text, offset] = name;
    Add(kind);
    switch (kind) {
    case NameKind::Slider: {
        CITY_GRAMMAR_ASSERT(index < mFile.mSliders.size(), "the Slider exists");
        // Only the value counts where a text names a Slider: its name, limits, step, unit and label
        // never change what is made, nor does its place among the Sliders.
        const auto& [sliderName, value, min, max, step, unit, label, position, valuePosition] =
            mFile.mSliders[index];
        Add(value);
        return;
    }
    case NameKind::Choice:
        if (mChoiceNames == ChoiceNames::ByDefinition) {
            CITY_GRAMMAR_ASSERT(mKind != nullptr && index < mKind->mChoices.size(),
                                "the choice is one of the District Kind's");
            CITY_GRAMMAR_ASSERT(!mInChoice, "a choice names no other choice");
            mInChoice = true;
            Add(mKind->mChoices[index]);
            mInChoice = false;
            return;
        }
        // All choices go in by themselves, in their order, so the number says which.
        Add(static_cast<std::uint64_t>(index));
        return;
    case NameKind::Fact:
    case NameKind::Rule:
    case NameKind::Shape:
        // A rule goes in by its number, since all rules of its section go in, in their order. A
        // fact and a shape are the same in every Rule File.
        Add(static_cast<std::uint64_t>(index));
        return;
    }
}

void RulesHasher::Add(const Calculation& calculation) {
    std::vector<const Calculation*> pending = {&calculation};
    while (!pending.empty()) {
        const Calculation& next = *pending.back();
        pending.pop_back();
        const auto& [kind, offset, number, name, terms, operators] = next;
        Add(kind);
        if (kind == CalculationKind::Number) {
            Add(number);
        } else if (kind == CalculationKind::Name) {
            Add(name);
        }
        Add(static_cast<std::uint64_t>(terms.size()));
        for (const Operator op : operators) {
            Add(op);
        }
        for (auto term = terms.rbegin(); term != terms.rend(); ++term) {
            pending.push_back(&*term);
        }
    }
}

void RulesHasher::Add(const Condition& condition) {
    std::vector<const Condition*> pending = {&condition};
    while (!pending.empty()) {
        const Condition& next = *pending.back();
        pending.pop_back();
        const auto& [kind, offset, name, word, comparison, sides, parts, nots] = next;
        Add(kind);
        switch (kind) {
        case ConditionKind::Fact:
            Add(name);
            break;
        case ConditionKind::IsWord:
            Add(name);
            Add(word);
            break;
        case ConditionKind::Compare:
            Add(comparison);
            break;
        case ConditionKind::Not:
            Add(static_cast<std::uint64_t>(nots));
            break;
        case ConditionKind::And:
        case ConditionKind::Or:
            break;
        }
        Add(static_cast<std::uint64_t>(sides.size()));
        for (const Calculation& side : sides) {
            Add(side);
        }
        Add(static_cast<std::uint64_t>(parts.size()));
        for (auto part = parts.rbegin(); part != parts.rend(); ++part) {
            pending.push_back(&*part);
        }
    }
}

void RulesHasher::Add(const Shares& shares) {
    const auto& [offset, parts] = shares;
    Add(static_cast<std::uint64_t>(parts.size()));
    for (const Share& share : parts) {
        const auto& [kind, partOffset, percent, slider, result] = share;
        Add(kind);
        if (kind == ShareKind::Percent) {
            Add(percent);
        } else if (kind == ShareKind::Slider) {
            Add(slider);
        }
        Add(result);
    }
}

void RulesHasher::Add(const Rule& rule) {
    const auto& [kind, offset, shape, direction, from, parts] = rule;
    Add(kind);
    if (kind == RuleKind::Shape) {
        Add(shape);
        return;
    }
    Add(direction);
    Add(from.has_value());
    if (from.has_value()) {
        const auto& [sideKind, sideOffset, choice] = *from;
        Add(sideKind);
        if (sideKind == SideKind::Choice) {
            Add(choice);
        }
    }
    Add(static_cast<std::uint64_t>(parts.size()));
    for (const CutPart& part : parts) {
        const auto& [sizeKind, partOffset, sizes, partShape] = part;
        Add(sizeKind);
        Add(static_cast<std::uint64_t>(sizes.size()));
        for (const Calculation& size : sizes) {
            Add(size);
        }
        Add(partShape);
    }
}

void RulesHasher::Add(const ChoiceDefinition& choice) {
    // The name goes in: it is a word of every roll of the choice, and Lot::mKeptChoices finds the
    // choice by it.
    const auto& [name, per, from, results] = choice;
    Add(name);
    Add(per);
    Add(from);
    Add(static_cast<std::uint64_t>(results.size()));
    for (const NumberOrWord& result : results) {
        Add(result);
    }
}

void RulesHasher::Add(const RuleDefinition& rule) {
    // The name goes in: it is a word of the rolls of the rule's cases, and the steps start from
    // rules with certain names. The key paths only say where a mistake stands, and a step that is
    // kept had none.
    const auto& [name, cases, caseKeyPaths] = rule;
    Add(name);
    Add(cases);
}

void RulesHasher::Add(const Value& value) {
    const auto& [kind, number, calculation, name, word] = value;
    Add(kind);
    switch (kind) {
    case ValueKind::Number:
        Add(number);
        break;
    case ValueKind::Calculation:
        Add(calculation);
        break;
    case ValueKind::Name:
        Add(name);
        break;
    case ValueKind::Word:
        Add(word);
        break;
    }
}

void RulesHasher::Add(const Technique& technique) {
    const auto& [values] = technique;
    Add(static_cast<std::uint64_t>(values.size()));
    for (const TechniqueValue& value : values) {
        // Where its key stands only points at the file.
        const auto& [key, position, cases] = value;
        Add(key);
        Add(cases);
    }
}

void RulesHasher::Add(const AmenityDefinition& amenity) {
    // Where its name stands only points at the file. The name goes in, since the Amenities of a
    // Phase are counted by it. `tower_top` is left out: only the 3D buildings read it, and
    // BuildingRulesHash.cpp mixes it in by itself (AddChurch).
    const auto& [kind, name, position, onePer, atMost, where, when, widthM, lengthM, areaSquareM,
                 towerHeightM, towerTop] = amenity;
    Add(kind);
    Add(name);
    Add(onePer);
    Add(atMost);
    Add(where);
    Add(when);
    Add(widthM);
    Add(lengthM);
    Add(areaSquareM);
    Add(towerHeightM);
}

} // namespace CityGrammar::Detail
