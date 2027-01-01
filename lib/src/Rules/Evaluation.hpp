#pragma once

#include "Basics/CopySafeVariant.hpp"
#include "Basics/Hash.hpp"
#include "Rules/Facts.hpp"
#include "Rules/Notation.hpp"
#include "Rules/RuleFile.hpp"

#include <compare>
#include <cstddef>
#include <cstdint>
#include <map>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

// Works out what the trees of Notation.hpp and the Cases of RuleFile.hpp give at a place: the
// numbers of calculations, the yes or no of conditions, which case applies, what shares pick and
// the result of each Choice. It knows no geometry: the step that applies a rule says where it is
// applied, with the facts there and the indices that key its rolls.
//
// A calculation that divides by zero, or whose result isn't finite, gives no value, and so does a
// condition that asks such a calculation, or a Choice that has no result there. A case whose
// condition or chance gives no value doesn't apply.
//
// Every roll is ToUnitDouble(Hash(seed, StreamId, ...)) * 100, a number in [0, 100) (ADR 0001).
// Its words are indices of the Layout, which stay right when a later Phase adds more, and names
// hashed with HashText. Nothing hashes a position in a list of the Rule File, so adding a Choice
// or a rule rolls no other again.

namespace CityGrammar::Detail {

/// The value of a fact: a number, yes or no, or one of the fact's words.
using FactValue = CopySafeVariant<double, bool, std::string>;

/// The facts at a place.
struct FactValues {
    /// One value for each entry of Facts(), in its order, empty where the place doesn't have it.
    std::vector<std::optional<FactValue>> mValues =
        std::vector<std::optional<FactValue>>(Facts().size());

    /// Gives the fact called `name` its value. The fact exists, and the value is of its kind: a
    /// double for a number, a bool for yes or no, and one of its words for words.
    void Set(std::string_view name, FactValue value) noexcept;

    /// The value of the fact at `fact` in Facts(). The place has it, because the reader refused
    /// every text that asks about a fact where it doesn't exist: asking for another is a mistake
    /// in our code.
    [[nodiscard]] const FactValue& Get(std::size_t fact) const noexcept;

    /// The value of the fact called `name`. The fact exists and the place has it: anything else is
    /// a mistake in our code.
    [[nodiscard]] const FactValue& Get(std::string_view name) const noexcept;
};

/// Where a rule is applied: the indices of the elements around it, which key its rolls. What a
/// place lacks, such as a Lot for a whole Block, stays 0.
struct Place {
    /// The Phase.
    std::size_t mPhase = 0;
    /// The District's index in the Layout.
    std::size_t mDistrict = 0;
    /// The Block's index in the Layout.
    std::size_t mBlock = 0;
    /// The Lot's number among the Lots of its Block, in the order of the Layout's Lots.
    std::size_t mLot = 0;
    /// The number of the Lot's partner in its Pair, the same way, if it has one.
    std::optional<std::size_t> mPartner = std::nullopt;
    /// The key of the innermost repeated part around the place, from KeyOfRepeatedPart, or 0 when
    /// there is none. It is the building of a Choice per building.
    std::uint64_t mBuilding = 0;
    /// The key of the piece the rule is applied to, from KeyOfPart and KeyOfRepeatedPart, with
    /// every part from the Lot's rule down. The whole Lot is 0.
    std::uint64_t mPiece = 0;
};

/// The key of part `part`, counted from 0 in the order of its cut, of the piece keyed `parent`.
/// The whole Lot is 0. Changing what this returns changes every Settlement, so the values are
/// pinned by a test.
[[nodiscard]] constexpr std::uint64_t KeyOfPart(std::uint64_t parent, std::size_t part) noexcept {
    // Counted from 1, because MixBits keeps 0 as 0.
    return MixBits(parent ^ ((static_cast<std::uint64_t>(part) + 1U) * kGoldenGamma));
}

/// The key of the copy `copy`, counted from 0, of the repeated part `part` of the piece keyed
/// `parent`. Each copy is a building of its own. Its values are pinned too.
[[nodiscard]] constexpr std::uint64_t KeyOfRepeatedPart(std::uint64_t parent, std::size_t part,
                                                        std::size_t copy) noexcept {
    return MixBits(KeyOfPart(parent, part) ^
                   ((static_cast<std::uint64_t>(copy) + 1U) * kGoldenGamma));
}

/// The result that `shares` pick for the roll `roll`, in [0, 100), with the Sliders at their
/// values in `sliders`. Going through the parts in order and adding up their percentages, a
/// Slider's being its value and `rest` 100 minus the others, it is the first part where `roll` is
/// below the sum. When rounding leaves none, it is the last part with a share above 0.
[[nodiscard]] NumberOrWord PickShare(const Shares& shares,
                                     std::span<const SliderDefinition> sliders, double roll);

/// Carries out the texts of one District Kind of a Rule File, for one seed. It keeps the result of
/// each Choice for each element once it is rolled, so that every rule that asks this Evaluator gets
/// the same one. The first that asks decides, because the `from` cases are worked out with its
/// facts. Another Evaluator makes the same roll, but asked with other facts, such as another
/// `centre.distance`, it can take another case and give the same element another result.
///
/// It refers to the Rule File, which outlives it. A result that is kept doesn't follow a Slider, so
/// a moved Slider needs a new Evaluator. That one makes the same rolls, so only the number changes.
class Evaluator {
public:
    /// An Evaluator for the District Kind at `districtKind` in `file`, which exists.
    Evaluator(const RuleFile& file, std::size_t districtKind, std::uint64_t seed);

    /// The number that `calculation` gives with `facts` at `place`, or none when it divides by
    /// zero, a result isn't finite, or a Choice it names has no result.
    [[nodiscard]] std::optional<double> Calculate(const Calculation& calculation,
                                                  const FactValues& facts, const Place& place);

    /// Whether `condition` holds with `facts` at `place`, or none when any calculation or Choice
    /// in it gives no value, even where `and` or `or` would not need it.
    [[nodiscard]] std::optional<bool> Holds(const Condition& condition, const FactValues& facts,
                                            const Place& place);

    /// The result of the Choice at `choice` in the District Kind's choices for the element around
    /// `place` that it is picked once for. The first time, it is rolled, with its `from` cases
    /// worked out with `facts`, and kept for the element. None when no case applies.
    [[nodiscard]] std::optional<NumberOrWord>
    ChoiceResult(std::size_t choice, const FactValues& facts, const Place& place);

    /// What `value`, the `do` of a case, gives with `facts` at `place`: its number or word, what
    /// its calculation gives, or the value of the Slider or the result of the Choice it names. None
    /// when the calculation or the Choice gives none, or it names anything else.
    [[nodiscard]] std::optional<NumberOrWord>
    ValueResult(const Value& value, const FactValues& facts, const Place& place);

    /// Keeps `result` as the result of the Choice at `choice` in the District Kind's choices for
    /// the element around `place` that it is picked once for, as if it had been rolled, so that
    /// ChoiceResult gives it and doesn't roll. A result that is already kept for that element
    /// stays. For a result rolled before, such as that of a Choice per Lot before the Lot was cut.
    void Keep(std::size_t choice, const Place& place, NumberOrWord result);

    /// The result kept for the Choice at `choice` in the District Kind's choices for the element
    /// around `place` that it is picked once for, if ChoiceResult rolled it or Keep kept it there,
    /// so that a step can hand on what it rolled; none when neither did, or when no case applied.
    [[nodiscard]] std::optional<NumberOrWord> Kept(std::size_t choice,
                                                   const Place& place) const noexcept;

    /// The number of the first case of `cases` that applies at `place`, counted from 0, or none.
    /// `when` is asked first, then `chance` is rolled: the case applies when the roll is below
    /// it. The roll belongs to the piece, the rule `ruleName` and the case. For the keys of
    /// Placement, such as `storeys`, the key is the rule's name. The search starts at the case
    /// `from`, so that a caller can go on after a case whose result it can't use.
    template <class T>
    [[nodiscard]] std::optional<std::size_t>
    FirstCase(const Cases<T>& cases, std::string_view ruleName, const FactValues& facts,
              const Place& place, std::size_t from = 0) {
        for (std::size_t i = from; i < cases.size(); ++i) {
            if (Applies(cases[i].mWhen, cases[i].mChance,
                        RuleRoll(StreamId::Chance, place, ruleName, i), facts, place)) {
                return i;
            }
        }
        return std::nullopt;
    }

    /// What `shares` without a name pick at `place`, in the case `caseNumber` of the rule
    /// `ruleName`, whose roll belongs to the piece, the rule and the case, as FirstCase says.
    [[nodiscard]] NumberOrWord Pick(const Shares& shares, std::string_view ruleName,
                                    std::size_t caseNumber, const Place& place) const;

private:
    // Which element a Choice's result is kept for: the indices that its ChoicePer leaves 0. They
    // are the words of its rolls, so the Phase is one of them.
    struct ChoiceKey {
        std::size_t mChoice = 0;
        std::size_t mPhase = 0;
        std::size_t mDistrict = 0;
        std::size_t mBlock = 0;
        std::size_t mLot = 0;
        std::uint64_t mBuilding = 0;

        friend auto operator<=>(const ChoiceKey&, const ChoiceKey&) = default;
    };

    // The element around `place` that the Choice at `choice`, picked once per `per`, is kept for.
    [[nodiscard]] static ChoiceKey ElementOf(std::size_t choice, ChoicePer per,
                                             const Place& place) noexcept;

    // The words of a roll of `stream` for the Choice `definition` of the element `key`, after the
    // seed and the stream: the Phase, its ChoicePer, the indices of its element and its name.
    [[nodiscard]] HashPrefix ChoiceWords(StreamId stream, const ChoiceDefinition& definition,
                                         const ChoiceKey& key) const noexcept;

    // Whether a case with `when` and `chance` applies, rolling `roll` for the chance.
    [[nodiscard]] bool Applies(const std::optional<Located<Condition>>& when,
                               const std::optional<Located<Calculation>>& chance,
                               std::uint64_t roll, const FactValues& facts, const Place& place);

    // The hash of a roll of `stream` for the rule `ruleName` and its case `caseNumber`.
    [[nodiscard]] std::uint64_t RuleRoll(StreamId stream, const Place& place,
                                         std::string_view ruleName,
                                         std::size_t caseNumber) const noexcept;

    const RuleFile* mFile;
    const DistrictKind* mKind;
    std::uint64_t mSeed;
    std::map<ChoiceKey, std::optional<NumberOrWord>> mChoiceResults = {};
};

/// The share of each District Kind of `file` in percent, in its order, by `everywhere`, the facts
/// for everywhere, and the Sliders at their current values. The share is of the Main Buildings of a
/// Phase, not of its land. It comes from the first case of `belongs` that applies, and the shares
/// are scaled so that they add up to 100. A District Kind without `belongs`, or with no case that
/// applies, gets 0: it is only used when a person names it. When none has a share above 0, all are
/// 0.
[[nodiscard]] std::vector<double> BelongsShares(const RuleFile& file,
                                                const FactValues& everywhere) noexcept;

/// The index of the District Kind of `file` that the shares of BelongsShares() pick, by
/// `everywhere`, for a roll from `hash`, as PickShare() picks: the kinds are taken in file order.
/// None when no District Kind has a share above 0.
[[nodiscard]] std::optional<std::size_t>
PickBelongs(const RuleFile& file, const FactValues& everywhere, std::uint64_t hash) noexcept;

} // namespace CityGrammar::Detail
