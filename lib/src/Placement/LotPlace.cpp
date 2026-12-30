#include "Placement/LotPlace.hpp"

#include "Basics/Assert.hpp"
#include "Geometry/Grid.hpp"
#include "Geometry/Polygon.hpp"
#include "Layout/Layout.hpp"
#include "Layout/LotsFacts.hpp"
#include "Placement/LotFrame.hpp"
#include "Rules/Evaluation.hpp"
#include "Rules/Notation.hpp"
#include "Rules/RuleFile.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <optional>

namespace CityGrammar::Detail {

std::size_t NumberInBlock(const Layout& layout, std::uint32_t lot) noexcept {
    CITY_GRAMMAR_ASSERT(lot < layout.mLots.size(), "the Lot exists");
    std::size_t number = 0;
    for (std::uint32_t i = 0; i < lot; ++i) {
        if (layout.mLots[i].mBlock == layout.mLots[lot].mBlock) {
            ++number;
        }
    }
    return number;
}

Place PlaceOfLot(const Layout& layout, std::uint32_t lot, std::size_t phase) noexcept {
    CITY_GRAMMAR_ASSERT(lot < layout.mLots.size(), "the Lot exists");
    const Lot& theLot = layout.mLots[lot];
    CITY_GRAMMAR_ASSERT(theLot.mBlock < layout.mBlocks.size(), "the Lot's Block exists");
    CITY_GRAMMAR_ASSERT(!theLot.mPartner.has_value() || *theLot.mPartner < layout.mLots.size(),
                        "the Lot's partner exists");
    return Place{.mPhase = phase,
                 .mDistrict = layout.mBlocks[theLot.mBlock].mDistrict,
                 .mBlock = theLot.mBlock,
                 .mLot = NumberInBlock(layout, lot),
                 .mPartner =
                     theLot.mPartner.has_value()
                         ? std::optional<std::size_t>(NumberInBlock(layout, *theLot.mPartner))
                         : std::nullopt};
}

void KeepChoicesOfLot(Evaluator& evaluator, const DistrictKind& kind, const Lot& lot,
                      const Place& place) {
    for (const KeptChoice& kept : lot.mKeptChoices) {
        for (std::size_t choice = 0; choice < kind.mChoices.size(); ++choice) {
            const ChoiceDefinition& definition = kind.mChoices[choice];
            if (definition.mName == kept.mChoice &&
                std::ranges::any_of(definition.mResults, [&kept](const NumberOrWord& result) {
                    return SameResult(result, kept.mResult);
                })) {
                evaluator.Keep(choice, place, kept.mResult);
            }
        }
    }
}

FactValues LotsFactsOfLot(const Layout& layout, std::uint32_t lot,
                          const std::optional<LotFrame>& frame, const PhaseFacts& phase,
                          const GridPoint& centre) {
    CITY_GRAMMAR_ASSERT(lot < layout.mLots.size(), "the Lot exists");
    const Lot& theLot = layout.mLots[lot];
    CITY_GRAMMAR_ASSERT(!frame.has_value() || !theLot.mArea.empty(), "a Lot with a frame has land");
    const std::optional<GridPoint> centroid = Centroid(theLot.mArea);
    GridPoint inLot = centroid.value_or(centre);
    GridPoint atStreet = inLot;
    if (frame.has_value() && !theLot.mArea.empty()) {
        const Ring& outline = theLot.mArea.front();
        const GridPoint& from = outline[frame->mFrontEdge];
        const GridPoint& to = outline[(frame->mFrontEdge + 1) % outline.size()];
        atStreet = {.mEast = from.mEast + ((to.mEast - from.mEast) / 2),
                    .mNorth = from.mNorth + ((to.mNorth - from.mNorth) / 2)};
        inLot = centroid.value_or(frame->mOrigin);
    }
    return LotsFacts(layout, theLot.mBlock, phase,
                     {.mCentre = centre, .mInLot = inLot, .mAtStreet = atStreet});
}

} // namespace CityGrammar::Detail
