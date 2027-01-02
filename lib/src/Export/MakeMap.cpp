#include "Basics/NotEnoughMemory.hpp"
#include "Basics/Stop.hpp"
#include "Export/Map.hpp"
#include "Layout/Layout.hpp"
#include "Plan/DrawLayout.hpp"
#include "Plan/Legend.hpp"
#include "Settlement/SettlementAccess.hpp"
#include "Settlement/SurroundingsAccess.hpp"

#include <CityGrammar/Export.hpp>
#include <CityGrammar/Log.hpp>
#include <CityGrammar/Plan.hpp>
#include <CityGrammar/Progress.hpp>
#include <CityGrammar/Result.hpp>
#include <CityGrammar/Settlement.hpp>
#include <CityGrammar/SettlementSettings.hpp>
#include <CityGrammar/Surroundings.hpp>

#include <algorithm>
#include <atomic>
#include <cstdint>
#include <format>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace CityGrammar {

namespace {

using Detail::IsStopped;
using Detail::StoppedError;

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
                                       LogSink* logSink, ProgressRef progress,
                                       const std::atomic<bool>* stop,
                                       const Detail::Surroundings* surroundings) {
    if (IsStopped(stop)) {
        return Unexpected(StoppedError());
    }
    if (!Detail::IsPlanStyle(options.mStyle)) {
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
    progress({.mStep = Step::Plan, .mShare = 0.0});
    // The Map has a scale bar of its own.
    const Plan plan = Detail::DrawLayout(
        layout, logSink, {.mStyle = options.mStyle, .mScaleBar = false}, stop, surroundings);
    if (IsStopped(stop)) {
        return Unexpected(StoppedError());
    }
    progress({.mStep = Step::Plan, .mShare = 1.0});
    if (IsStopped(stop)) {
        return Unexpected(StoppedError());
    }
    progress({.mStep = Step::Encoding, .mShare = 0.0});
    std::uint64_t mainBuildings = 0;
    for (const SettlementPhase& phase : settlement.Phases()) {
        mainBuildings +=
            static_cast<std::uint64_t>(std::max<std::int64_t>(0, phase.mMainBuildingsMade));
    }
    const Detail::MapContent content{
        .mTitle = options.mTitle.empty() ? std::string(KindOfPlace(settlement)) : options.mTitle,
        .mMainBuildingCount = mainBuildings,
        .mLegend = Detail::LegendOf(layout, options.mStyle, surroundings),
        .mOriginValues = OriginValuesOf(settlement),
        .mPaper = options.mPaper};
    Result<std::vector<std::uint8_t>> bytes = Detail::EncodeMap(plan, content, stop);
    // Writing the Map may have finished, or found a mistake, after the host stopped the work:
    // either way the host asked for nothing more.
    if (IsStopped(stop)) {
        return Unexpected(StoppedError());
    }
    if (!bytes.has_value()) {
        return bytes;
    }
    progress({.mStep = Step::Encoding, .mShare = 1.0});
    // The host may stop the work while it hears that the last step has ended.
    if (IsStopped(stop)) {
        return Unexpected(StoppedError());
    }
    return bytes;
}

} // namespace

Result<std::vector<std::uint8_t>> MakeMap(const Settlement& settlement, const MapOptions& options,
                                          LogSink* logSink, ProgressRef progress,
                                          const std::atomic<bool>* stop,
                                          const Surroundings* surroundings) noexcept {
    try {
        return Make(settlement, options, logSink, progress, stop,
                    Detail::SurroundingsAccess::Of(surroundings, settlement));
    } catch (...) {
        return Unexpected(Detail::NotEnoughMemory("make the Map"));
    }
}

} // namespace CityGrammar
