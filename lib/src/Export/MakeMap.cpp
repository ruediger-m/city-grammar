#include "Export/Map.hpp"
#include "Layout/Layout.hpp"
#include "Plan/DrawLayout.hpp"
#include "Plan/Legend.hpp"
#include "Settlement/SettlementAccess.hpp"

#include <CityGrammar/Export.hpp>
#include <CityGrammar/Log.hpp>
#include <CityGrammar/Plan.hpp>
#include <CityGrammar/Result.hpp>
#include <CityGrammar/Settlement.hpp>
#include <CityGrammar/SettlementSettings.hpp>

#include <algorithm>
#include <cstdint>
#include <format>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace CityGrammar {

namespace {

bool IsStyle(PlanStyle style) noexcept {
    return style == PlanStyle::Coloured || style == PlanStyle::BlackPlan ||
           style == PlanStyle::ByEra;
}

// The kind of place that `settlement` is, the title of a Map without one: a Borough, or else what
// the Rank of its last Phase makes it.
std::string_view KindOfPlace(const Settlement& settlement) noexcept {
    if (Detail::SettlementAccess::OriginOf(settlement).mSettings.mBorough) {
        return "Borough";
    }
    const std::span<const SettlementPhase> phases = settlement.Phases();
    switch (phases.empty() ? Rank::Village : phases.back().mRank) {
    case Rank::Village:
        return "Village";
    case Rank::SmallTown:
        return "Small town";
    case Rank::MiddleSizedTown:
        return "Town";
    case Rank::BigCity:
        return "Big city";
    }
    return "Village";
}

Result<std::vector<std::uint8_t>> Make(const Settlement& settlement, const MapOptions& options,
                                       LogSink* logSink) {
    if (!IsStyle(options.mStyle)) {
        return Unexpected(
            Error{.mCode = ErrorCode::OutOfRange,
                  .mMessage = std::format("The style {} is none of coloured, black_plan and by_era",
                                          static_cast<int>(options.mStyle)),
                  .mKeyPath = "style"});
    }
    if (std::ranges::find(Detail::kPapers, options.mPaper) == Detail::kPapers.end()) {
        return Unexpected(
            Error{.mCode = ErrorCode::OutOfRange,
                  .mMessage = std::format("The paper {} is none of A4, A3, A2, A1 and A0",
                                          static_cast<int>(options.mPaper)),
                  .mKeyPath = "paper"});
    }
    const Detail::Layout& layout = Detail::SettlementAccess::LayoutOf(settlement);
    // The Map has a scale bar of its own.
    const Plan plan =
        Detail::DrawLayout(layout, logSink, {.mStyle = options.mStyle, .mScaleBar = false});
    std::uint64_t mainBuildings = 0;
    for (const SettlementPhase& phase : settlement.Phases()) {
        mainBuildings +=
            static_cast<std::uint64_t>(std::max<std::int64_t>(0, phase.mMainBuildingsMade));
    }
    const Detail::MapContent content{
        .mTitle = options.mTitle.empty() ? std::string(KindOfPlace(settlement)) : options.mTitle,
        .mMainBuildingCount = mainBuildings,
        .mLegend = Detail::LegendOf(layout, options.mStyle),
        .mOriginValues = OriginValuesOf(settlement),
        .mPaper = options.mPaper};
    return Detail::EncodeMap(plan, content);
}

} // namespace

Result<std::vector<std::uint8_t>> MakeMap(const Settlement& settlement, const MapOptions& options,
                                          LogSink* logSink) noexcept {
    try {
        return Make(settlement, options, logSink);
    } catch (...) {
        return Unexpected(Error{.mCode = ErrorCode::FileWriteFailed,
                                .mMessage = "There was not enough memory to make the Map"});
    }
}

} // namespace CityGrammar
