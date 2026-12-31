#pragma once

#include "Rules/Evaluation.hpp"
#include "Rules/Facts.hpp"
#include "Rules/RuleFile.hpp"

#include <CityGrammar/Result.hpp>

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

// What Growth reads from the `streets` and Amenities of a District Kind, with the facts for
// everywhere of a Phase: the first Phase (Growth/Growth.hpp) and those after it
// (Growth/LaterPhase.hpp) read the same values the same way.

namespace CityGrammar::Detail {

/// Works out the values of one District Kind with the facts for everywhere of a Phase.
class ValueReader {
public:
    /// A reader for District Kind `kind` of `file`, which rolls with `seed`, at `place`.
    ValueReader(const RuleFile& file, std::size_t kind, std::uint64_t seed, FactValues facts,
                const Place& place);

    /// What the first case of `cases` that applies gives: a number or a word, or none. `key`
    /// names the cases in what the Evaluator reports.
    [[nodiscard]] std::optional<NumberOrWord> ResultOf(const Cases<Value>& cases,
                                                       std::string_view key);

    /// What the first case of `cases` that applies calculates, or none.
    [[nodiscard]] std::optional<double> Calculate(const Cases<Calculation>& cases,
                                                  std::string_view key);

    /// Whether `when` holds, or none.
    [[nodiscard]] std::optional<bool> Holds(const Condition& when);

private:
    Evaluator mEvaluator;
    FactValues mFacts;
    Place mPlace;
};

/// The word that the `technique` of the streets of `kind` gives, or empty when it has none or
/// gives no word.
[[nodiscard]] std::string StreetTechnique(const DistrictKind& kind, ValueReader& reader);

/// The width that `main_street` of the streets of `kind` gives, in metres, or
/// ErrorCode::OutOfRange when it lacks `main_street` or gives no width above 0 that fits the grid.
[[nodiscard]] Result<double> MainStreetWidth(const DistrictKind& kind, ValueReader& reader);

} // namespace CityGrammar::Detail
