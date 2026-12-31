#pragma once

#include <CityGrammar/Executor.hpp>
#include <CityGrammar/Result.hpp>
#include <CityGrammar/RuleFiles.hpp>
#include <CityGrammar/Settlement.hpp>
#include <CityGrammar/SettlementSettings.hpp>

#include <algorithm>
#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

// The finished Layouts whose ground the tests and the GLB tool of the ground look at: the four
// Settlements of one Pre-industrial Phase that MakeSettlement makes, and which of the nets of
// WholeDistricts. Nothing here needs gtest.
namespace GroundLayouts {

/// The Era and the Region of the four Settlements.
inline constexpr std::string_view kEra = "Pre-industrial";
inline constexpr CityGrammar::Region kRegion = CityGrammar::Region::CentreAndSouth;

/// One of the four Settlements: its name, the Main Buildings it asks for, and its District Kind,
/// or none for the one that `belongs` picks.
struct SettlementCase {
    std::string_view mName;
    std::int64_t mMainBuildings = 0;
    std::optional<std::string_view> mDistrictKind;
};

/// The four Settlements: a village of 150, with lanes, one of 20 round a green, and a grown and a
/// planned old town centre of 130.
inline constexpr std::array<SettlementCase, 4> kSettlements = {
    SettlementCase{.mName = "village", .mMainBuildings = 150, .mDistrictKind = std::nullopt},
    SettlementCase{
        .mName = "green_village", .mMainBuildings = 20, .mDistrictKind = "green_village"},
    SettlementCase{.mName = "grown_town", .mMainBuildings = 130, .mDistrictKind = "grown_town"},
    SettlementCase{.mName = "planned_town", .mMainBuildings = 130, .mDistrictKind = "planned_town"},
};

/// The Settlement called `name` of kSettlements, or none.
inline std::optional<SettlementCase> FindSettlement(std::string_view name) {
    const auto found = std::ranges::find(kSettlements, name, &SettlementCase::mName);
    if (found == kSettlements.end()) {
        return std::nullopt;
    }
    return *found;
}

/// The texts of the Rule Files that ship.
inline std::vector<std::string_view> ShippedTexts() {
    std::vector<std::string_view> texts;
    for (const CityGrammar::BuiltInRuleFile& file : CityGrammar::BuiltInRuleFiles()) {
        texts.push_back(file.mText);
    }
    return texts;
}

/// The Settlement `settlement` with the seed `seed`, and with `river` if it is given, made by
/// MakeSettlement with the Rule Files that ship, or its mistake.
inline CityGrammar::Result<CityGrammar::Settlement>
MakeOne(const SettlementCase& settlement, std::uint64_t seed, CityGrammar::Executor* executor,
        std::optional<CityGrammar::RiverSettings> river = std::nullopt) {
    std::optional<std::string> kind;
    if (settlement.mDistrictKind.has_value()) {
        kind = std::string(*settlement.mDistrictKind);
    }
    const CityGrammar::SettlementSettings settings{
        .mSeed = seed,
        .mBorough = false,
        .mRegion = kRegion,
        .mRiver = river,
        .mPhases = {CityGrammar::PhaseSettings{.mEra = std::string(kEra),
                                               .mMainBuildings = settlement.mMainBuildings,
                                               .mDistrictKind = std::move(kind)}}};
    const std::vector<std::string_view> texts = ShippedTexts();
    return CityGrammar::MakeSettlement(settings, texts, executor, nullptr);
}

/// The District Kinds whose nets the tests check.
inline constexpr std::array<std::string_view, 2> kNetKinds = {"tenements", "apartments"};

/// The nets the tests check, by their seeds of BentNet.
inline constexpr std::uint64_t kFirstNet = 1;
inline constexpr std::uint64_t kLastNet = 5;

} // namespace GroundLayouts
