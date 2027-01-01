#include "Settlement/KeptPhases.hpp"

#include "Growth/Phases.hpp"
#include "Layout/Layout.hpp"
#include "Layout/PhaseEnds.hpp"
#include "Settlement/SettlementAccess.hpp"

#include <CityGrammar/Settlement.hpp>
#include <CityGrammar/SettlementSettings.hpp>

#include <algorithm>
#include <cstddef>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace CityGrammar::Detail {

namespace {

// Whether `last` says what it needs to say for an edit to take over its Phases: how each Phase was
// resolved, the text of its Rule File, and how long the lists were after it, ending with the lists
// of its Layout as they are.
bool KnowsItsPhases(const Layout& layout, const SettlementOrigin& origin) {
    const std::size_t phases = layout.mPhases.size();
    if (phases == 0 || origin.mResolvedPhases.size() != phases ||
        origin.mPhaseEnds.size() != phases || origin.mPhaseEnds.back() != EndOf(layout)) {
        return false;
    }
    return std::ranges::all_of(origin.mResolvedPhases, [&](const ResolvedPhase& phase) {
        return phase.mRuleFile < origin.mRuleFileTexts.size();
    });
}

// Whether the settings of the whole Settlement, apart from its Phases, are the same.
bool SameWhole(const SettlementSettings& first, const SettlementSettings& second) {
    return first.mSeed == second.mSeed && first.mBorough == second.mBorough &&
           first.mRegion == second.mRegion && first.mRiver == second.mRiver &&
           first.mRailway == second.mRailway;
}

// Whether `first` and `second` are the same Phase, wherever their Rule Files stand.
bool SamePhase(const ResolvedPhase& first, const ResolvedPhase& second) {
    ResolvedPhase moved = second;
    moved.mRuleFile = first.mRuleFile;
    return first == moved;
}

} // namespace

std::size_t KeptPhases(const Settlement* last, const SettlementSettings& settings,
                       std::span<const ResolvedPhase> phases,
                       std::span<const std::string_view> texts) {
    if (last == nullptr) {
        return 0;
    }
    const Layout& layout = SettlementAccess::LayoutOf(*last);
    const SettlementOrigin& origin = SettlementAccess::OriginOf(*last);
    if (!KnowsItsPhases(layout, origin) || !SameWhole(origin.mSettings, settings)) {
        return 0;
    }
    const std::size_t most = std::min(phases.size(), origin.mResolvedPhases.size());
    std::size_t kept = 0;
    while (kept < most) {
        const ResolvedPhase& now = phases[kept];
        const ResolvedPhase& before = origin.mResolvedPhases[kept];
        if (!SamePhase(now, before) ||
            texts[now.mRuleFile] != origin.mRuleFileTexts[before.mRuleFile]) {
            break;
        }
        ++kept;
    }
    return kept;
}

TakenOver TakeOverPhases(const Settlement* last, const SettlementSettings& settings,
                         std::span<const ResolvedPhase> phases,
                         std::span<const std::string_view> texts) {
    const std::size_t kept = KeptPhases(last, settings, phases, texts);
    if (kept == 0) {
        return {};
    }
    const std::vector<PhaseEnd>& ends = SettlementAccess::OriginOf(*last).mPhaseEnds;
    return {.mKept = kept,
            .mLayout = LayoutUpTo(SettlementAccess::LayoutOf(*last), ends[kept - 1]),
            .mPhaseEnds = {ends.begin(), ends.begin() + static_cast<std::ptrdiff_t>(kept)}};
}

std::vector<std::string> TextsOfPhases(std::span<const ResolvedPhase> phases,
                                       std::span<const std::string_view> texts) {
    std::vector<std::string> kept(texts.size());
    for (const ResolvedPhase& phase : phases) {
        kept[phase.mRuleFile] = std::string(texts[phase.mRuleFile]);
    }
    return kept;
}

} // namespace CityGrammar::Detail
