#include "Growth/StreetsValues.hpp"

#include "Geometry/Grid.hpp"
#include "Rules/Evaluation.hpp"
#include "Rules/Facts.hpp"
#include "Rules/RuleFile.hpp"

#include <CityGrammar/Result.hpp>

#include <cstddef>
#include <cstdint>
#include <format>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <variant>

namespace CityGrammar::Detail {

ValueReader::ValueReader(const RuleFile& file, std::size_t kind, std::uint64_t seed,
                         FactValues facts, const Place& place)
    : mEvaluator(file, kind, seed), mFacts(std::move(facts)), mPlace(place) {}

std::optional<NumberOrWord> ValueReader::ResultOf(const Cases<Value>& cases, std::string_view key) {
    const std::optional<std::size_t> found = mEvaluator.FirstCase(cases, key, mFacts, mPlace);
    if (!found.has_value()) {
        return std::nullopt;
    }
    return mEvaluator.ValueResult(cases[*found].mDo.mValue, mFacts, mPlace);
}

std::optional<double> ValueReader::Calculate(const Cases<Calculation>& cases,
                                             std::string_view key) {
    const std::optional<std::size_t> found = mEvaluator.FirstCase(cases, key, mFacts, mPlace);
    if (!found.has_value()) {
        return std::nullopt;
    }
    return mEvaluator.Calculate(cases[*found].mDo.mValue, mFacts, mPlace);
}

std::optional<bool> ValueReader::Holds(const Condition& when) {
    return mEvaluator.Holds(when, mFacts, mPlace);
}

std::string StreetTechnique(const DistrictKind& kind, ValueReader& reader) {
    const Cases<Value>* technique = CasesOf(kind.mStreets, "technique");
    const std::optional<NumberOrWord> word = technique != nullptr
                                                 ? reader.ResultOf(*technique, "technique")
                                                 : std::optional<NumberOrWord>();
    const std::string* text = word.has_value() ? std::get_if<std::string>(&*word) : nullptr;
    return text != nullptr ? *text : std::string();
}

Result<double> MainStreetWidth(const DistrictKind& kind, ValueReader& reader) {
    const Cases<Value>* mainStreet = CasesOf(kind.mStreets, "main_street");
    if (mainStreet == nullptr) {
        return Unexpected(
            Error{.mCode = ErrorCode::OutOfRange,
                  .mMessage = std::format("The streets of the District Kind {} lack main_street",
                                          kind.mName)});
    }
    const std::optional<NumberOrWord> width = reader.ResultOf(*mainStreet, "main_street");
    const double* widthM = width.has_value() ? std::get_if<double>(&*width) : nullptr;
    if (widthM == nullptr || !(*widthM > 0.0) || !MetresFitGrid(*widthM)) {
        return Unexpected(
            Error{.mCode = ErrorCode::OutOfRange,
                  .mMessage = std::format("The main_street of the streets of the District Kind "
                                          "{} gives no width above 0",
                                          kind.mName)});
    }
    return *widthM;
}

} // namespace CityGrammar::Detail
