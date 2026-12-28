#include "Rules/BuildingValues.hpp"

#include "Basics/Assert.hpp"
#include "Rules/Evaluation.hpp"
#include "Rules/Facts.hpp"
#include "Rules/Notation.hpp"
#include "Rules/RuleFile.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <variant>

namespace CityGrammar::Detail {

namespace {

// The slope of a sloping roof whose District Kind says none: 45 degrees.
constexpr double kRoofPitch = 1.0;

// A number that a case gave, and the case.
struct Found {
    double mValue = 0.0;
    std::size_t mCase = 0;
};

// The number that the first case of `cases` gives that applies and whose number `usable` accepts.
// `numberOf` works out what a case gives, or none. `key` is the key of the cases, which keys their
// rolls.
template <class T, class NumberOf, class Usable>
std::optional<Found> FirstNumber(Evaluator& evaluator, const Cases<T>& cases, std::string_view key,
                                 const FactValues& facts, const Place& place, NumberOf numberOf,
                                 Usable usable) {
    std::optional<std::size_t> at = evaluator.FirstCase(cases, key, facts, place);
    while (at.has_value()) {
        const std::optional<double> number = numberOf(cases[*at].mDo.mValue, *at);
        if (number.has_value() && std::isfinite(*number) && usable(*number)) {
            return Found{.mValue = *number, .mCase = *at};
        }
        at = evaluator.FirstCase(cases, key, facts, place, *at + 1);
    }
    return std::nullopt;
}

// The number that the first case of the calculations `cases` gives that applies and whose number
// `usable` accepts.
template <class Usable>
std::optional<Found> FirstCalculated(Evaluator& evaluator, const Cases<Calculation>& cases,
                                     std::string_view key, const FactValues& facts,
                                     const Place& place, Usable usable) {
    return FirstNumber(
        evaluator, cases, key, facts, place,
        [&](const Calculation& calculation, std::size_t /*caseNumber*/) {
            return evaluator.Calculate(calculation, facts, place);
        },
        usable);
}

// Any finite number, which the caller rounds or bounds itself.
constexpr auto kAnyNumber = [](double /*number*/) {
    return true;
};

// A height in metres from `cases`, or `fallback` when none applies with a number of at least 0.
double Height(Evaluator& evaluator, const Cases<Calculation>& cases, std::string_view key,
              const FactValues& facts, const Place& place, double fallback) {
    const std::optional<Found> found = FirstCalculated(evaluator, cases, key, facts, place,
                                                       [](double height) { return height >= 0.0; });
    return found.has_value() ? found->mValue : fallback;
}

// A number of storeys: rounded down, at least 1, and within std::int32_t.
std::int32_t WholeStoreys(double storeys) noexcept {
    const double whole = std::clamp(std::floor(storeys), 1.0,
                                    static_cast<double>(std::numeric_limits<std::int32_t>::max()));
    return static_cast<std::int32_t>(whole);
}

} // namespace

BuildingValues WorkOutBuildingValues(const RuleFile& file, std::size_t districtKind,
                                     std::uint64_t seed, const FactValues& facts,
                                     std::string_view part, const Place& place) noexcept {
    CITY_GRAMMAR_ASSERT(districtKind < file.mDistrictKinds.size(), "the District Kind exists");
    Evaluator evaluator(file, districtKind, seed);
    return WorkOutBuildingValues(evaluator, file, districtKind, facts, part, place);
}

BuildingValues WorkOutBuildingValues(Evaluator& evaluator, const RuleFile& file,
                                     std::size_t districtKind, const FactValues& facts,
                                     std::string_view part, const Place& place) noexcept {
    CITY_GRAMMAR_ASSERT(districtKind < file.mDistrictKinds.size(), "the District Kind exists");
    const std::span<const std::string_view> parts = FindFact("building.part")->mWords;
    CITY_GRAMMAR_ASSERT(std::ranges::find(parts, part) != parts.end(),
                        "the part is a word of `building.part`");
    const DistrictKind& kind = file.mDistrictKinds[districtKind];
    FactValues here = facts;
    here.Set("building.part", std::string(part));
    BuildingValues values;

    // A garage and a shed are never built higher, whatever the District Kind's storeys.
    if (part != "garage" && part != "shed") {
        const std::optional<Found> storeys = FirstNumber(
            evaluator, kind.mStoreys, "storeys", here, place,
            [&](const Storeys& value, std::size_t caseNumber) -> std::optional<double> {
                if (const auto* shares = std::get_if<Shares>(&value)) {
                    const NumberOrWord picked =
                        evaluator.Pick(*shares, "storeys", caseNumber, place);
                    // The reader allows only numbers as the results of `storeys`.
                    const double* number = std::get_if<double>(&picked);
                    return number != nullptr ? std::optional<double>(*number) : std::nullopt;
                }
                const auto* calculation = std::get_if<Calculation>(&value);
                return calculation != nullptr ? evaluator.Calculate(*calculation, here, place)
                                              : std::nullopt;
            },
            kAnyNumber);
        if (storeys.has_value()) {
            values.mStoreys = WholeStoreys(storeys->mValue);
            values.mStoreysFrom = CaseSource{.mDistrictKind = kind.mName,
                                             .mSection = Section::Placement,
                                             .mName = "storeys",
                                             .mCase = static_cast<std::uint32_t>(storeys->mCase)};
        }
        const std::optional<Found> atMost = FirstCalculated(
            evaluator, kind.mStoreysAtMost, "storeys_at_most", here, place, kAnyNumber);
        if (atMost.has_value()) {
            values.mStoreys = std::min(values.mStoreys, WholeStoreys(atMost->mValue));
        }
    }

    // The roof comes before its slope, which may ask about it.
    const std::optional<std::size_t> roof = evaluator.FirstCase(kind.mRoof, "roof", here, place);
    if (roof.has_value()) {
        const WordOrShares<RoofKind>& value = kind.mRoof[*roof].mDo.mValue;
        if (const auto* word = std::get_if<RoofKind>(&value)) {
            values.mRoof = *word;
        } else if (const auto* shares = std::get_if<Shares>(&value)) {
            const NumberOrWord picked = evaluator.Pick(*shares, "roof", *roof, place);
            // The reader allows only the names of roofs as the results of `roof`.
            const auto* name = std::get_if<std::string>(&picked);
            const auto found =
                name != nullptr ? std::ranges::find(RoofNames(), *name) : RoofNames().end();
            CITY_GRAMMAR_ASSERT(found != RoofNames().end(), "the shares picked a roof");
            if (found != RoofNames().end()) {
                values.mRoof = static_cast<RoofKind>(found - RoofNames().begin());
            }
        }
    }
    here.Set("building.roof", std::string(RoofNames()[static_cast<std::size_t>(values.mRoof)]));
    if (values.mRoof != RoofKind::Flat) {
        const std::optional<Found> pitch =
            FirstCalculated(evaluator, kind.mRoofPitch, "roof_pitch", here, place,
                            [](double slope) { return slope > 0.0; });
        values.mRoofPitch = pitch.has_value() ? pitch->mValue : kRoofPitch;
    }

    values.mBaseHeightM = Height(evaluator, kind.mBaseHeightM, "base_height", here, place, 0.0);
    values.mStoreyHeightM =
        Height(evaluator, kind.mStoreyHeightM, "storey_height", here, place, kDefaultStoreyHeightM);
    values.mGroundFloorHeightM = Height(evaluator, kind.mGroundFloorHeightM, "ground_floor_height",
                                        here, place, values.mStoreyHeightM);
    values.mAtticHeightM = Height(evaluator, kind.mAtticHeightM, "attic_height", here, place, 0.0);
    values.mEavesHeightM = values.mBaseHeightM + values.mGroundFloorHeightM +
                           (values.mStoreyHeightM * static_cast<double>(values.mStoreys - 1)) +
                           values.mAtticHeightM;
    return values;
}

} // namespace CityGrammar::Detail
