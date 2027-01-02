#pragma once

#include "Growth/Phases.hpp"
#include "Layout/Layout.hpp"
#include "Rules/RuleFile.hpp"

#include <cstdint>
#include <span>
#include <vector>

// What the two halves of each Phase are made from, as hashes, so that an edit can tell which of
// them it keeps (Settlement/KeptPhases.hpp). The first half of a Phase is its Growth, Streets and
// Blocks; the second its Lots and Placement.

namespace CityGrammar::Detail {

/// What the halves of a Phase were made from, besides the settings of the Settlement and the
/// ResolvedPhase.
struct PhaseKeys {
    /// What its first half reads of the Rule Files: AddFirstHalfRules of the Rule File of it and of
    /// each Phase before it, in their order.
    std::uint64_t mFirstHalf = 0;
    /// What either half reads of the Rule Files: AddPhaseRules of the same Rule Files.
    std::uint64_t mWhole = 0;
    /// What its first half reads of the Layout of the Phases before it, of what their second
    /// halves made: FirstHalfReads of that Layout.
    std::uint64_t mOlderReads = 0;

    friend bool operator==(const PhaseKeys&, const PhaseKeys&) = default;
};

/// PhaseKeys::mFirstHalf and PhaseKeys::mWhole of each of `phases`, whose Rule Files are among
/// `files`, with mOlderReads 0. A Phase reads the Rule Files of the Phases before it too, for
/// example to count their Amenities, and never those of later ones. Precondition: each Phase of
/// `phases` names one of `files`.
[[nodiscard]] std::vector<PhaseKeys> KeysOfPhases(std::span<const RuleFile> files,
                                                  std::span<const ResolvedPhase> phases);

/// What the first half of the next Phase reads of `layout`, of what the second halves of its
/// Phases made, as a hash: of the Lots, their Block and their Amenity, which the Amenities are
/// counted by and tell which Blocks have Lots; of the Footprints, their Lot and whether
/// they are Main Buildings, which the Amenities count, and their outlines, which the streets
/// beside an older road keep off (OlderRoads in Growth/BesideOlderRoads.hpp); the Blocks that open
/// land and walls name, whose corners CutBlockCorners leaves as they are; and the station. What
/// the first halves made is left out, since it only changes when a first half does, as is the
/// rest of what the second halves made, which no first half reads: the trees, the footpaths, the
/// areas, partners, Draws and kept choices of the Lots, the storeys, heights, roofs and walls of
/// the Footprints, and the Main Buildings counted in each Phase.
[[nodiscard]] std::uint64_t FirstHalfReads(const Layout& layout);

} // namespace CityGrammar::Detail
