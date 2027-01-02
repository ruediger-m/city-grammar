#pragma once

#include "Basics/WordHash.hpp"
#include "Rules/Notation.hpp"
#include "Rules/RuleFile.hpp"

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <type_traits>
#include <variant>
#include <vector>

// Mixes the texts of a Rule File into a WordHash, for the hashes that tell after an edit what has
// to be made again: of the 3D buildings (Rules/BuildingRulesHash.hpp) and of the steps of a Phase
// (Rules/PhaseRulesHash.hpp). Every struct it takes apart names all its fields in a structured
// binding, so that a new field doesn't compile until it is mixed in or named as left out, with its
// reason: a value that is forgotten would leave an old building or street standing after an edit,
// and nobody would notice.

namespace CityGrammar::Detail {

/// How a RulesHasher mixes in a name of a choice.
enum class ChoiceNames : std::uint8_t {
    /// By its number, for a hash that mixes in all choices of the District Kind, in their order.
    ByNumber,
    /// By the choice itself, for a hash that mixes in only what some of the texts name.
    ByDefinition,
};

/// Mixes the notation, cases, choices and rules of a Rule File into a WordHash.
///
/// Left out everywhere: where anything stands in the file, comments, and of a Slider all but its
/// value, which goes in wherever a text names the Slider. A Slider that no text mixed in names
/// counts nothing.
class RulesHasher {
public:
    /// Mixes into `hash` from `file`, whose Sliders the names of its texts index. Both have to
    /// outlive it.
    RulesHasher(WordHash& hash, const RuleFile& file,
                ChoiceNames choices = ChoiceNames::ByNumber) noexcept
        : mHash(hash), mFile(file), mChoiceNames(choices) {}

    /// Names of choices index the choices of `kind`, one of the District Kinds of the file.
    void SetKind(const DistrictKind& kind) noexcept { mKind = &kind; }

    /// Mixes in a word, such as a count.
    void Add(std::uint64_t word) { mHash.Add(word); }
    /// Mixes in a whole number of the file.
    void Add(std::int64_t number) { mHash.Add(static_cast<std::uint64_t>(number)); }
    /// Mixes in a number of the file, by its bits.
    void Add(double number) { mHash.Add(number); }
    /// Mixes in whether something is so.
    void Add(bool yes) { mHash.AddFlag(yes); }

    /// Mixes in a value of an enum, by its number.
    template <class Enum>
        requires std::is_enum_v<Enum>
    void Add(Enum value) {
        mHash.Add(static_cast<std::uint64_t>(value));
    }

    /// Mixes in a text, such as a word of the file, with its length.
    void Add(std::string_view text) { mHash.AddText(text); }

    /// Mixes in a text, as Add(std::string_view) does.
    void Add(const std::string& text) { Add(std::string_view(text)); }

    /// Mixes in what a name of a text stands for: a Slider by its value, a choice as ChoiceNames
    /// says, and a fact, a rule or a shape by its number. Precondition for a choice mixed in
    /// ByDefinition: SetKind was called, and no choice is being mixed in.
    void Add(const Name& name);

    /// Mixes in the result of a choice, a number or a word.
    void Add(const NumberOrWord& result) { mHash.AddHeld(result); }

    // Calculations and conditions nest, so they are taken apart with a list of what is still to
    // see, not by recursion, as Notation.hpp asks. Each node gives its number of children, so that
    // two trees that differ can't give the same words.
    /// Mixes in a calculation, with the names in it.
    void Add(const Calculation& calculation);
    /// Mixes in a condition, with the names in it.
    void Add(const Condition& condition);
    /// Mixes in shares: each share and what it is of.
    void Add(const Shares& shares);
    /// Mixes in a rule: a shape, or a cut with its direction, the side it starts from and its
    /// parts.
    void Add(const Rule& rule);
    /// Mixes in a choice of a District Kind: its name, what it is rolled per and from, and its
    /// results.
    void Add(const ChoiceDefinition& choice);
    /// Mixes in a rule of Placement or of Buildings: its name and its cases.
    void Add(const RuleDefinition& rule);
    /// Mixes in a value: a number, a calculation, a name or a word, whichever it holds.
    void Add(const Value& value);
    /// Mixes in a technique: the key and the cases of each of its values.
    void Add(const Technique& technique);
    /// Mixes in a line of `amenities`, but for `tower_top`, which only the 3D buildings read.
    void Add(const AmenityDefinition& amenity);

    /// Mixes in a storey count, a roof, a colour or a tower top: which of its kinds it holds, a
    /// word of the file or shares, and that.
    template <class... Kinds>
    void Add(const std::variant<Kinds...>& value) {
        Add(static_cast<std::uint64_t>(value.index()));
        (AddIfHeld<Kinds>(value), ...);
    }

    /// Mixes in a value of the file, without where it stands.
    template <class T>
    void Add(const Located<T>& located) {
        // Where it stands, and whether it stands as it is, only point at the file.
        const auto& [value, position, exact] = located;
        Add(value);
    }

    /// Mixes in whether `maybe` holds a value, and that value.
    template <class T>
    void Add(const std::optional<T>& maybe) {
        Add(maybe.has_value());
        if (maybe.has_value()) {
            Add(*maybe);
        }
    }

    /// Mixes in cases: how many, and of each its condition, its chance and its value.
    template <class T>
    void Add(const Cases<T>& cases) {
        Add(static_cast<std::uint64_t>(cases.size()));
        for (const Case<T>& next : cases) {
            const auto& [when, chance, what] = next;
            Add(when);
            Add(chance);
            Add(what);
        }
    }

    /// Mixes in a list: how long it is, and each of its elements in order.
    template <class T>
    void Add(const std::vector<T>& list) {
        Add(static_cast<std::uint64_t>(list.size()));
        for (const T& element : list) {
            Add(element);
        }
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
    ChoiceNames mChoiceNames;
    const DistrictKind* mKind = nullptr;
    // Whether a choice is being mixed in, whose texts can name no other choice (RuleFile.cpp).
    bool mInChoice = false;
};

} // namespace CityGrammar::Detail
