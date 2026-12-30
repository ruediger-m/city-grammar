#include "Basics/Assert.hpp"
#include "Layout/Layout.hpp"
#include "Plan/DrawLayout.hpp"
#include "Rules/Facts.hpp"
#include "Settlement/SettlementAccess.hpp"

#include <CityGrammar/Plan.hpp>
#include <CityGrammar/Settlement.hpp>
#include <CityGrammar/SettlementSettings.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <span>
#include <string_view>
#include <utility>
#include <vector>

namespace CityGrammar {

class Settlement::Data {
public:
    explicit Data(Detail::Layout layout)
        : mPhases(Detail::PhasesOf(layout)), mLayout(std::move(layout)) {}

    std::vector<SettlementPhase> mPhases;
    Detail::Layout mLayout;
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
    }
    return "Unknown";
}

Plan MakePlan(const Settlement& settlement, LogSink* logSink) noexcept {
    return Detail::DrawLayout(Detail::LayoutOf(settlement), logSink,
                              {.mStyle = Detail::PlanStyle::Coloured, .mScaleBar = true});
}

namespace Detail {

std::vector<SettlementPhase> PhasesOf(const Layout& layout) {
    std::vector<SettlementPhase> phases;
    for (const Phase& phase : layout.mPhases) {
        const std::span<const std::string_view> ranks = RankWords();
        const auto rank = std::ranges::find(ranks, phase.mRank);
        CITY_GRAMMAR_ASSERT(rank != ranks.end(), "a Phase's Rank is a word of the fact rank");
        phases.push_back(
            {.mEra = phase.mEra,
             .mRank = static_cast<Rank>(rank == ranks.end() ? 0 : rank - ranks.begin()),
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

Settlement SettlementAccess::Make(Layout layout) {
    return Settlement(std::make_unique<Settlement::Data>(std::move(layout)));
}

const Layout& SettlementAccess::LayoutOf(const Settlement& settlement) noexcept {
    CITY_GRAMMAR_ASSERT(settlement.mData != nullptr, "the Settlement was not moved from");
    return settlement.mData->mLayout;
}

} // namespace Detail

} // namespace CityGrammar
