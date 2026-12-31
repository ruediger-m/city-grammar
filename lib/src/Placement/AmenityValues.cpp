#include "Placement/AmenityValues.hpp"

#include "Growth/Phases.hpp"
#include "Rules/Facts.hpp"

#include <cmath>

namespace CityGrammar::Detail {

double SettlementMainBuildingsUpTo(const Layout& layout, std::uint32_t phase) noexcept {
    double sum = 0.0;
    for (std::uint32_t i = 0; i <= phase && i < layout.mPhases.size(); ++i) {
        sum += static_cast<double>(layout.mPhases[i].mMainBuildingsAsked);
    }
    return sum;
}

FactValues PhaseFacts(const Layout& layout, std::uint32_t phase, Region region) {
    const Phase& thePhase = layout.mPhases[phase];
    // A Rank that is no word of the fact counts as a village: CheckLayout's data checks don't rule
    // it out.
    return EverywhereFacts(RankOfWord(thePhase.mRank).value_or(Rank::Village), region,
                           static_cast<double>(thePhase.mMainBuildingsAsked),
                           SettlementMainBuildingsUpTo(layout, phase));
}

AmenityValues::AmenityValues(const Layout& layout, std::uint32_t district, const RuleFile& file,
                             std::size_t kind, const SettlementSettings& settings)
    : mEvaluator(file, kind, settings.mSeed),
      mPlace{.mPhase = layout.mDistricts[district].mPhase, .mDistrict = district},
      mSettlementMainBuildings(
          SettlementMainBuildingsUpTo(layout, layout.mDistricts[district].mPhase)) {
    mFacts = PhaseFacts(layout, layout.mDistricts[district].mPhase, settings.mRegion);
}

bool AmenityValues::Holds(const AmenityDefinition& amenity) {
    return !amenity.mWhen.has_value() ||
           mEvaluator.Holds(amenity.mWhen->mValue, mFacts, mPlace) == true;
}

std::optional<double> AmenityValues::Number(const Cases<Calculation>& cases, std::string_view key) {
    std::optional<std::size_t> at = mEvaluator.FirstCase(cases, key, mFacts, mPlace);
    while (at.has_value()) {
        const std::optional<double> number =
            mEvaluator.Calculate(cases[*at].mDo.mValue, mFacts, mPlace);
        if (number.has_value() && std::isfinite(*number) && *number > 0.0) {
            return number;
        }
        at = mEvaluator.FirstCase(cases, key, mFacts, mPlace, *at + 1);
    }
    return std::nullopt;
}

} // namespace CityGrammar::Detail
