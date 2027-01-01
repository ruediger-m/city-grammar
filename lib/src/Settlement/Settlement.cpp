#include "Basics/Assert.hpp"
#include "Basics/Stop.hpp"
#include "Layout/Layout.hpp"
#include "Plan/DrawLayout.hpp"
#include "Rules/Facts.hpp"
#include "Settlement/SettlementAccess.hpp"

#include <CityGrammar/Plan.hpp>
#include <CityGrammar/Progress.hpp>
#include <CityGrammar/Settlement.hpp>
#include <CityGrammar/SettlementSettings.hpp>

#include <algorithm>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <string_view>
#include <utility>
#include <vector>

namespace CityGrammar {

class Settlement::Data {
public:
    Data(Detail::Layout layout, Detail::SettlementOrigin origin)
        : mPhases(Detail::PhasesOf(layout)), mLayout(std::move(layout)),
          mOrigin(std::move(origin)) {}

    std::vector<SettlementPhase> mPhases;
    Detail::Layout mLayout;
    // Beside the Layout, not in it, so that the Layout and its hash stay as they are.
    Detail::SettlementOrigin mOrigin;
};

Settlement::Settlement(std::unique_ptr<Data> data) noexcept : mData(std::move(data)) {}

Settlement::~Settlement() = default;

Settlement::Settlement(Settlement&& other) noexcept = default;

Settlement& Settlement::operator=(Settlement&& other) noexcept = default;

std::span<const SettlementPhase> Settlement::Phases() const noexcept {
    if (mData == nullptr) {
        return {};
    }
    return mData->mPhases;
}

std::string_view ToString(Step step) noexcept {
    switch (step) {
    case Step::Growth:
        return "Growth";
    case Step::Streets:
        return "Streets";
    case Step::Blocks:
        return "Blocks";
    case Step::Lots:
        return "Lots";
    case Step::Placement:
        return "Placement";
    case Step::Buildings:
        return "Buildings";
    case Step::Ground:
        return "Ground";
    case Step::Encoding:
        return "Encoding";
    case Step::Plan:
        return "Plan";
    }
    return "Unknown";
}

Plan MakePlan(const Settlement& settlement, const PlanOptions& options, LogSink* logSink,
              ProgressRef progress, const std::atomic<bool>* stop) noexcept {
    CITY_GRAMMAR_ASSERT(Detail::IsPlanStyle(options.mStyle),
                        "the style is one of the values of PlanStyle");
    if (Detail::IsStopped(stop)) {
        return Plan{};
    }
    progress({.mStep = Step::Plan, .mShare = 0.0});
    Plan plan = Detail::DrawLayout(Detail::LayoutOf(settlement), logSink, options, stop);
    // A Plan that was stopped is incomplete, so the host hears no end of the step.
    if (!Detail::IsStopped(stop)) {
        progress({.mStep = Step::Plan, .mShare = 1.0});
    }
    return plan;
}

namespace Detail {

std::vector<SettlementPhase> PhasesOf(const Layout& layout) {
    std::vector<SettlementPhase> phases;
    for (const Phase& phase : layout.mPhases) {
        const std::optional<Rank> rank = RankOfWord(phase.mRank);
        CITY_GRAMMAR_ASSERT(rank.has_value(), "a Phase's Rank is a word of the fact rank");
        phases.push_back({.mEra = phase.mEra,
                          .mRank = rank.value_or(Rank::Village),
                          .mMainBuildingsAsked = phase.mMainBuildingsAsked,
                          .mMainBuildingsMade = phase.mMainBuildingsMade});
    }
    for (const District& district : layout.mDistricts) {
        CITY_GRAMMAR_ASSERT(district.mPhase < phases.size(), "a District names a Phase");
        if (district.mPhase < phases.size()) {
            phases[district.mPhase].mDistrictKinds.push_back(district.mDistrictKind);
        }
    }
    return phases;
}

Settlement SettlementAccess::Make(Layout layout, SettlementOrigin origin) {
    return Settlement(std::make_unique<Settlement::Data>(std::move(layout), std::move(origin)));
}

const Layout& SettlementAccess::LayoutOf(const Settlement& settlement) noexcept {
    CITY_GRAMMAR_ASSERT(settlement.mData != nullptr, "the Settlement was not moved from");
    return settlement.mData->mLayout;
}

const SettlementOrigin& SettlementAccess::OriginOf(const Settlement& settlement) noexcept {
    CITY_GRAMMAR_ASSERT(settlement.mData != nullptr, "the Settlement was not moved from");
    return settlement.mData->mOrigin;
}

} // namespace Detail

} // namespace CityGrammar
