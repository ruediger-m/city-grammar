#pragma once

#include "Layout/Layout.hpp"

#include <cstdint>

// One number for a whole Layout, so that a test can pin what generation makes and see at once
// whether it stays the same with every executor and on every system (ADR 0001).

namespace CityGrammar::Detail {

/// A 64-bit hash of every part of `layout`: its Phases, Centre, Districts, streets, Blocks, Lots,
/// Footprints, open land, walls, trees, footpaths and water, each list with its length, so that no
/// two Layouts that differ hash alike by design. Doubles are hashed by their bits, text by its
/// UTF-8 bytes. It leaves out Footprint::mPlacedBy and Footprint::mStoreysFrom, which name rules
/// for people and are part of no hash of the Layout. Built on HashPrefix and MixBits, so it is the
/// same with every compiler and standard library. Changing what it returns changes the hashes that
/// tests pin.
[[nodiscard]] std::uint64_t HashLayout(const Layout& layout) noexcept;

} // namespace CityGrammar::Detail
