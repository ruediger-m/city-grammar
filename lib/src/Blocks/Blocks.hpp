#pragma once

#include "Layout/Layout.hpp"

#include <CityGrammar/Log.hpp>

#include <cstdint>

// The Blocks step, the third of the six (ADR 0004): it finds the Blocks between the streets of a
// District. Code alone decides it, so it reads nothing from a Rule File.

namespace CityGrammar::Detail {

/// How far AddBlocks shrinks a piece on each side to see whether it is wide enough for a Block, in
/// metres: a piece of which nothing is left is nowhere wider than twice this, and holds no Lot.
inline constexpr double kThinBlockShrinkM = 2.0;

/// Adds the Blocks of District `district` to the end of `layout.mBlocks`, and changes nothing that
/// is already in the Layout (ADR 0005).
///
/// The Blocks are the District's outline without the land of all the Layout's streets
/// (StreetLand) and without the Blocks the District already has, such as those of the Amenities
/// that Growth lays out at the Centre: each connected piece is one Block, its outer ring first and
/// then its holes, as BooleanAreas gives them, with no point where a ring runs straight on. Where
/// no street runs along the District's edge, a Block reaches to the outline. A piece of which
/// nothing is left after shrinking it by kThinBlockShrinkM is too thin to use, and is left out, as
/// is the strip between the old edge and the border street of a later Phase. So is a sliver that
/// rounding to the grid leaves on a piece where a street crosses the outline, so that its ring
/// would meet itself. Where a Block the District already has shares an edge with a street, rounding
/// to the grid can leave a hair between them. When it joins two Blocks, or a Block's ring meets
/// itself there, the land within kRoundingGu of both counts as taken, so the two are Blocks of
/// their own. The Blocks come in the order of their outer rings, from their geometry alone, so the
/// order of the streets never shows.
///
/// When Clipper2 fails, which on the grid is our bug, it logs an error under
/// `LogSource::Settlement` to `logSink`, if there is one, and the District gets no Blocks.
/// Preconditions: `district` indexes a District of the Layout, and the Layout's streets meet
/// StreetLand's preconditions.
void AddBlocks(Layout& layout, std::uint32_t district, LogSink* logSink = nullptr) noexcept;

} // namespace CityGrammar::Detail
