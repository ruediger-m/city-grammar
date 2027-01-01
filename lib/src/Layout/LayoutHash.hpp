#pragma once

#include "Layout/Layout.hpp"

#include <cstdint>
#include <string>
#include <vector>

// One number for a whole Layout, so that a test can pin what generation makes and see at once
// whether it stays the same with every executor and on every system (ADR 0001).

namespace CityGrammar::Detail {

/// A 64-bit hash of every part of `layout`: its Phases, Centre, Districts, streets, Blocks, Lots,
/// Footprints, open land, walls, trees, footpaths, water, Corner land, river, railway, Passages and
/// station, each list with its length, so that no two Layouts that differ hash alike by design. The
/// Corner land, Block::mPartOf and Lot::mDraw count only when there is any, and so do the river,
/// the railway, Layout::mLinesInBorough and the Passages, together, and the station, and
/// Street::mIsGreenAxis only for a street that is one, so that a Layout without them hashes as it
/// did before they came. Doubles are hashed by their bits, text by its UTF-8 bytes. It leaves out
/// Footprint::mPlacedBy and Footprint::mStoreysFrom, which name rules for people and are part of no
/// hash of the Layout. Built on HashPrefix and MixBits, so it is the same with every compiler and
/// standard library. Changing what it returns changes the hashes that tests pin.
[[nodiscard]] std::uint64_t HashLayout(const Layout& layout) noexcept;

/// How `first` and `second`, two Layouts that should be the same, such as those of the same
/// settings made with 1 and with 8 threads, differ: one line for people for each difference, or
/// none when they are the same. It compares them both by HashLayout and by `==`, which also sees
/// what the hash leaves out: a line when their hashes differ, then one for each list, or the
/// Centre, the river, the railway, whether they lie in a Borough, or the station, that differs,
/// with the lengths of a list and its first element that differs, and one for the first street that
/// is a green axis in one and not in the other. Not noexcept, because comparing a Lot compares the
/// std::variant of its kept Choices, as CheckOlderPhasesKept says.
[[nodiscard]] std::vector<std::string> LayoutDifferences(const Layout& first, const Layout& second);

} // namespace CityGrammar::Detail
