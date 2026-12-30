#pragma once

#include <CityGrammar/Executor.hpp>
#include <CityGrammar/Result.hpp>
#include <CityGrammar/RuleFiles.hpp>
#include <CityGrammar/Settlement.hpp>
#include <CityGrammar/SettlementSettings.hpp>

#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

// The Settlements that the tests of what a host asks the library are asked about, made once for
// all of them, with public headers only: a village of 150, and a grown and a planned old town
// centre of 130, which takes over the Placement of grown_town with `based_on`.

namespace HostSettlements {

/// The texts of the Rule Files that ship, in their order.
inline const std::vector<std::string_view>& ShippedTexts() {
    static const std::vector<std::string_view> texts = [] {
        std::vector<std::string_view> all;
        for (const CityGrammar::BuiltInRuleFile& file : CityGrammar::BuiltInRuleFiles()) {
            all.push_back(file.mText);
        }
        return all;
    }();
    return texts;
}

/// The text of the Rule File that ships for `era`, or empty.
inline std::string_view ShippedText(std::string_view era) {
    for (const CityGrammar::BuiltInRuleFile& file : CityGrammar::BuiltInRuleFiles()) {
        if (file.mEra == era) {
            return file.mText;
        }
    }
    return {};
}

/// A Pre-industrial Settlement of seed 1 with `mainBuildings` of `districtKind`, or nothing when
/// it can't be made.
inline std::shared_ptr<const CityGrammar::Settlement>
Make(std::int64_t mainBuildings, std::optional<std::string> districtKind) {
    CityGrammar::ThreadPool pool(8);
    const CityGrammar::SettlementSettings settings{
        .mSeed = 1,
        .mPhases = {CityGrammar::PhaseSettings{.mEra = "Pre-industrial",
                                               .mMainBuildings = mainBuildings,
                                               .mDistrictKind = std::move(districtKind)}}};
    CityGrammar::Result<CityGrammar::Settlement> made =
        CityGrammar::MakeSettlement(settings, ShippedTexts(), &pool, nullptr);
    if (!made.has_value()) {
        return nullptr;
    }
    return std::make_shared<const CityGrammar::Settlement>(std::move(made).value());
}

/// A village of 150 Main Buildings.
inline const std::shared_ptr<const CityGrammar::Settlement>& Village() {
    static const std::shared_ptr<const CityGrammar::Settlement> settlement =
        Make(150, std::nullopt);
    return settlement;
}

/// A grown old town centre of 130 Main Buildings.
inline const std::shared_ptr<const CityGrammar::Settlement>& GrownTown() {
    static const std::shared_ptr<const CityGrammar::Settlement> settlement =
        Make(130, "grown_town");
    return settlement;
}

/// A planned old town centre of 130 Main Buildings.
inline const std::shared_ptr<const CityGrammar::Settlement>& PlannedTown() {
    static const std::shared_ptr<const CityGrammar::Settlement> settlement =
        Make(130, "planned_town");
    return settlement;
}

} // namespace HostSettlements
