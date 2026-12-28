#include "Rules/BuildingValues.hpp"

#include "Basics/Assert.hpp"
#include "Rules/CaseValues.hpp"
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

// Any finite number, which the caller rounds or bounds itself.
constexpr auto kAnyNumber = [](double /*number*/) {
    return true;
};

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
        const std::optional<FoundNumber> storeys = FirstNumber(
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
        const std::optional<FoundNumber> atMost = FirstCalculated(
            evaluator, kind.mStoreysAtMost, "storeys_at_most", here, place, kAnyNumber);
        if (atMost.has_value()) {
            values.mStoreys = std::min(values.mStoreys, WholeStoreys(atMost->mValue));
        }
    }

    // The roof comes before its slope, which may ask about it.
    const std::optional<RoofKind> roof =
        FirstWord(evaluator, kind.mRoof, "roof", here, place,
                  [](const std::string& name) -> std::optional<RoofKind> {
                      const auto found = std::ranges::find(RoofNames(), name);
                      if (found == RoofNames().end()) {
                          return std::nullopt;
                      }
                      return static_cast<RoofKind>(found - RoofNames().begin());
                  });
    values.mRoof = roof.value_or(RoofKind::Flat);
    here.Set("building.roof", std::string(RoofNames()[static_cast<std::size_t>(values.mRoof)]));
    if (values.mRoof != RoofKind::Flat) {
        const std::optional<FoundNumber> pitch =
            FirstCalculated(evaluator, kind.mRoofPitch, "roof_pitch", here, place,
                            [](double slope) { return IsAtLeast(slope, Lowest::AboveZero); });
        values.mRoofPitch = pitch.has_value() ? pitch->mValue : kRoofPitch;
    }

    values.mBaseHeightM = FirstSize(evaluator, kind.mBaseHeightM, "base_height", here, place, 0.0);
    values.mStoreyHeightM = FirstSize(evaluator, kind.mStoreyHeightM, "storey_height", here, place,
                                      kDefaultStoreyHeightM);
    values.mGroundFloorHeightM =
        FirstSize(evaluator, kind.mGroundFloorHeightM, "ground_floor_height", here, place,
                  values.mStoreyHeightM);
    values.mAtticHeightM =
        FirstSize(evaluator, kind.mAtticHeightM, "attic_height", here, place, 0.0);
    values.mEavesHeightM = values.mBaseHeightM + values.mGroundFloorHeightM +
                           (values.mStoreyHeightM * static_cast<double>(values.mStoreys - 1)) +
                           values.mAtticHeightM;
    return values;
}

} // namespace CityGrammar::Detail
