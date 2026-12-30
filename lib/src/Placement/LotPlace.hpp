#pragma once

#include "Geometry/Grid.hpp"
#include "Layout/Layout.hpp"
#include "Layout/LotsFacts.hpp"
#include "Placement/LotFrame.hpp"
#include "Rules/Evaluation.hpp"
#include "Rules/RuleFile.hpp"

#include <cstddef>
#include <cstdint>
#include <optional>

// What keys the rolls of a Lot and gives them their facts, as Placement works it out: the number of
// the Lot in its Block, its Place, the Choices it keeps and the facts of Section::Lots at its
// front. The objects of the buildings roll every Choice again with the same, so that a Choice gives
// a building the same result in both.

namespace CityGrammar::Detail {

/// The number of Lot `lot` among the Lots of its Block, counted from 0 in the order of the
/// Layout's Lots: Place::mLot. Precondition: `lot` indexes a Lot of `layout`.
[[nodiscard]] std::size_t NumberInBlock(const Layout& layout, std::uint32_t lot) noexcept;

/// The Place of the whole Lot `lot` of `layout` in Phase `phase`: its District, Block, number in
/// its Block and that of its partner in its Pair, if it has one, with no building or piece.
/// Precondition: `lot` indexes a Lot of `layout`, and its Block and its partner exist.
[[nodiscard]] Place PlaceOfLot(const Layout& layout, std::uint32_t lot, std::size_t phase) noexcept;

/// Keeps in `evaluator` the results that the Lots step rolled for `lot` (Lot::mKeptChoices), each
/// for the Choice of `kind` with its name, at `place`, the Place of the Lot (PlaceOfLot), so that
/// they aren't rolled again. A result the Choice can't have, after the Rule File changed, isn't
/// kept, and is rolled again. `evaluator` is for `kind`.
void KeepChoicesOfLot(Evaluator& evaluator, const DistrictKind& kind, const Lot& lot,
                      const Place& place);

/// The facts of Section::Lots on Lot `lot` of `layout` in a Phase with `phase`, and with the Centre
/// at `centre`, as Placement asks them: `centre.distance` measured to the Lot's centroid, and the
/// street facts at the middle of the front edge of `frame`, the frame of its front (FrontOfLot).
/// Without a frame both are taken at the centroid, and without a centroid at `frame`'s origin, or
/// else at `centre`. Precondition: `lot` indexes a Lot of `layout`, and `frame` is none when the
/// Lot has no area.
[[nodiscard]] FactValues LotsFactsOfLot(const Layout& layout, std::uint32_t lot,
                                        const std::optional<LotFrame>& frame,
                                        const PhaseFacts& phase, const GridPoint& centre);

} // namespace CityGrammar::Detail
