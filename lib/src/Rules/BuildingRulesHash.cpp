#include "Rules/BuildingRulesHash.hpp"

#include "Basics/Assert.hpp"
#include "Basics/Hash.hpp"
#include "Basics/WordHash.hpp"
#include "Rules/Notation.hpp"
#include "Rules/RuleFile.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <type_traits>
#include <variant>
#include <vector>

namespace CityGrammar::Detail {

namespace {

// Mixes the texts of one District Kind into a hash. Every struct it takes apart names all its
// fields in a structured binding, so that a new field doesn't compile until it is mixed in or
// named here as left out, with its reason: a value that is forgotten would leave an old building
// standing after an edit, and nobody would notice.
class RulesHasher {
public:
    RulesHasher(WordHash& hash, const RuleFile& file) noexcept : mHash(hash), mFile(file) {}

    void Add(std::uint64_t word) { mHash.Add(word); }
    void Add(double number) { mHash.Add(number); }
    void Add(bool yes) { mHash.Add(static_cast<std::uint64_t>(yes ? 1U : 0U)); }

    template <class Enum>
        requires std::is_enum_v<Enum>
    void Add(Enum value) {
        mHash.Add(static_cast<std::uint64_t>(value));
    }

    void Add(std::string_view text) {
        mHash.Add(static_cast<std::uint64_t>(text.size()));
        mHash.Add(HashText(text));
    }

    void Add(const std::string& text) { Add(std::string_view(text)); }

    void Add(const Name& name) {
        // mText says what mIndex says, and mOffset is where the name stands in its text.
        const auto& [kind, index, text, offset] = name;
        Add(kind);
        Add(static_cast<std::uint64_t>(index));
        if (kind != NameKind::Slider) {
            // A choice and a rule go in by their number, since all of them go in, in their order.
            // A fact and a shape are the same in every Rule File.
            return;
        }
        CITY_GRAMMAR_ASSERT(index < mFile.mSliders.size(), "the Slider exists");
        // Only the value counts where a text names a Slider: its name, limits, step, unit and
        // label never change what a building looks like.
        const auto& [sliderName, value, min, max, step, unit, label, position, valuePosition] =
            mFile.mSliders[index];
        Add(value);
    }

    void Add(const NumberOrWord& result) {
        Add(static_cast<std::uint64_t>(result.index()));
        if (const double* number = std::get_if<double>(&result)) {
            Add(*number);
        } else if (const std::string* word = std::get_if<std::string>(&result)) {
            Add(*word);
        }
    }

    // Calculations, conditions and rules nest, so they are taken apart with a list of what is
    // still to see, not by recursion, as Notation.hpp asks. Each node gives its number of
    // children, so that two trees that differ can't give the same words.
    void Add(const Calculation& calculation) {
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

    void Add(const Condition& condition) {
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

    void Add(const Shares& shares) {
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

    void Add(const Rule& rule) {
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

    // A storey count, a roof, a colour or a tower top: a word of the file, or shares.
    template <class... Kinds>
    void Add(const std::variant<Kinds...>& value) {
        Add(static_cast<std::uint64_t>(value.index()));
        (AddIfHeld<Kinds>(value), ...);
    }

    template <class T>
    void Add(const Located<T>& located) {
        // Where it stands, and whether it stands as it is, only point at the file.
        const auto& [value, position, exact] = located;
        Add(value);
    }

    template <class T>
    void Add(const Cases<T>& cases) {
        Add(static_cast<std::uint64_t>(cases.size()));
        for (const Case<T>& next : cases) {
            const auto& [when, chance, what] = next;
            Add(when.has_value());
            if (when.has_value()) {
                Add(*when);
            }
            Add(chance.has_value());
            if (chance.has_value()) {
                Add(*chance);
            }
            Add(what);
        }
    }

    void Add(const ChoiceDefinition& choice) {
        // The name goes in: it is a word of every roll of the choice, and Lot::mKeptChoices finds
        // the choice by it.
        const auto& [name, per, from, results] = choice;
        Add(name);
        Add(per);
        Add(from);
        Add(static_cast<std::uint64_t>(results.size()));
        for (const NumberOrWord& result : results) {
            Add(result);
        }
    }

    void Add(const RuleDefinition& rule) {
        // The name goes in: it is a word of the rolls of the rule's cases, and the surfaces start
        // from rules with certain names. The key paths only say where a mistake stands, and a
        // District that is taken over had none.
        const auto& [name, cases, caseKeyPaths] = rule;
        Add(name);
        Add(cases);
    }

    // The first `church` line of `amenities`, whose `tower_top` the top of a church's tower comes
    // from, and whether there is one.
    void AddChurch(const std::vector<AmenityDefinition>& amenities) {
        const auto church =
            std::ranges::find(amenities, AmenityKind::Church, &AmenityDefinition::mKind);
        Add(church != amenities.end());
        if (church == amenities.end()) {
            return;
        }
        // Everything but `tower_top` says how much land a church takes and where, which is in the
        // Layout, and the height of its tower is the eaves of its Footprint.
        const auto& [kind, name, position, onePer, atMost, where, when, widthM, lengthM,
                     areaSquareM, towerHeightM, towerTop] = *church;
        Add(towerTop);
    }

    void AddKind(const DistrictKind& kind) {
        const auto& [name, position, basedOn, belongs, streets, lots, choices, mainBuildingsFit,
                     storeys, storeysAtMost, roof, roofPitch, baseHeightM, groundFloorHeightM,
                     storeyHeightM, atticHeightM, wallColour, groundFloorColour, roofColour,
                     upperRoofColour, frameColour, eavesOverhangM, plinthHeightM, windowWidthM,
                     windowHeightM, windowSillM, setBackFloorM, placementRules, buildingsRules,
                     amenities] = kind;
        // Left out: the name and where it stands, because no roll and no rule reads them;
        // `based_on`, because what it takes over is in the other fields; `belongs`, `streets`,
        // `lots` and how many Main Buildings fit, which only Growth and the Lots step read;
        // the storeys, the roof, its pitch and the four heights, which Placement works out into
        // each Footprint (Rules/BuildingValues.hpp); and the rules of Placement. What these give
        // is in the Layout, and it goes in on its side.
        Add(static_cast<std::uint64_t>(choices.size()));
        for (const ChoiceDefinition& choice : choices) {
            Add(choice);
        }
        for (const Cases<WordOrShares<std::size_t>>* colour :
             {&wallColour, &groundFloorColour, &roofColour, &upperRoofColour, &frameColour}) {
            Add(*colour);
        }
        for (const Cases<Calculation>* size : {&eavesOverhangM, &plinthHeightM, &windowWidthM,
                                               &windowHeightM, &windowSillM, &setBackFloorM}) {
            Add(*size);
        }
        Add(static_cast<std::uint64_t>(buildingsRules.size()));
        for (const RuleDefinition& rule : buildingsRules) {
            Add(rule);
        }
        AddChurch(amenities);
    }

private:
    template <class Kind, class... Kinds>
    void AddIfHeld(const std::variant<Kinds...>& value) {
        if (const Kind* held = std::get_if<Kind>(&value)) {
            Add(*held);
        }
    }

    WordHash& mHash;
    const RuleFile& mFile;
};

} // namespace

void AddBuildingRules(WordHash& hash, const RuleFile& file, const DistrictKind& kind) {
    // The Era and the Sliders go in only where a text names them, and the other District Kinds not
    // at all: a District's buildings follow only its own.
    const auto& [era, sliders, districtKinds] = file;
    CITY_GRAMMAR_ASSERT(
        std::ranges::any_of(districtKinds,
                            [&kind](const DistrictKind& one) { return &one == &kind; }),
        "the District Kind is one of the file's");
    RulesHasher(hash, file).AddKind(kind);
}

} // namespace CityGrammar::Detail
