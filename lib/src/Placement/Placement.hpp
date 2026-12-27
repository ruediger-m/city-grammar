#pragma once

#include "Geometry/Grid.hpp"
#include "Layout/Layout.hpp"
#include "Rules/RuleFile.hpp"

#include <CityGrammar/Result.hpp>

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

// The Placement step, the fifth of the six (ADR 0004): it carries out the Placement rules of a
// District Kind on a Lot, and so cuts the Lot into Footprints, open land and the lines of walls.
// It handles a Lot with its street on one side. Corner Lots, Lots that aren't rectangles, whole
// Blocks with `around`, `Bay` and the Church come later: their land stays green for now.

namespace CityGrammar::Detail {

/// How deep rules may call each other on one Lot. A Rule File that goes deeper has a mistake.
inline constexpr std::size_t kMostRuleLevels = 64;

/// How many parts the cuts may make on one Lot. A Rule File that makes more has a mistake.
inline constexpr std::size_t kMostPartsOnLot = 10'000;

/// How much a repeated part may be too long and still count as fitting, in metres.
inline constexpr double kRepeatSlackM = 0.02;

/// What Placement needs to know beyond the Layout and the Rule File.
struct PlacementSettings {
    /// The Settlement's seed.
    std::uint64_t mSeed = 0;
    /// The number of the Phase that places the Lot.
    std::size_t mPhase = 0;
    /// The Rank, one of the words of the fact `rank`.
    std::string mRank = "village";
    /// The Region, one of the words of the fact `region`.
    std::string mRegion = "north";
    /// The Centre.
    GridPoint mCentre = {};
    /// The number of Main Buildings the Phase asks for, the fact `phase.main_buildings`.
    double mPhaseMainBuildings = 0.0;
    /// The indices in Layout::mBlocks of the Blocks that are parks, for the fact `block.park`.
    std::vector<std::uint32_t> mParkBlocks = {};
};

/// What Placement makes of one Lot, to be added to the Layout with AddLotPlacement.
struct LotPlacement {
    /// The Footprints. A Footprint's mMainBuilding is an index into this list.
    std::vector<Footprint> mFootprints = {};
    /// The open land: of each kind, each connected piece once.
    std::vector<OpenLand> mOpenLand = {};
    /// The lines of the walls.
    std::vector<WallLine> mWalls = {};
};

/// Carries out the Placement rules of the District Kind of Lot `lot`'s District, found in `file`
/// by District::mDistrictKind, on that Lot, starting from the rule `Lot`. Changes nothing in the
/// Layout, so that Lots can be placed in parallel.
///
/// The Lot's front is its longest edge at a street (FrameOfLot), and its facts are those of
/// Placement there. The Choices it keeps (Lot::mKeptChoices) aren't rolled again. A cut splits the
/// length of its piece from its `from` side: fixed parts take their size, `at least` parts their
/// size or more, `repeat` as many parts as fit, and `rest` what is left. A case whose cut doesn't
/// fit, or one of whose sizes gives no value, doesn't apply, and when none does, the land stays
/// green. A building that is under 2 m either way, that has fewer than 3 or more than 12 corners,
/// that isn't a rectangle on the Lot, unless it reaches across the whole Lot, or that overlaps
/// another one, is left out, and its land stays green as well. A building that isn't a Main
/// Building belongs to the Main Building of the Lot that it touches, else to the nearest by
/// centroid.
///
/// A Lot with no edge at a street, or whose District Kind has no rule `Lot`, stays green as a
/// whole. When Clipper2 fails, which on the grid is our bug, the piece it worked on is left out,
/// and when it fails to grow the land of the streets, no edge is at a street and the whole Lot
/// stays green.
///
/// Returns ErrorCode::RuleFileInvalid, with the position and key path of a rule's case, when rules
/// call each other more than kMostRuleLevels deep or make more than kMostPartsOnLot parts.
/// Preconditions: `lot` indexes a Lot of the Layout, its Block and District exist, `file` has its
/// District Kind, and the words of `settings` are words of their facts.
[[nodiscard]] Result<LotPlacement> PlaceLot(const Layout& layout, std::uint32_t lot,
                                            const RuleFile& file,
                                            const PlacementSettings& settings) noexcept;

/// Adds what PlaceLot made to the end of the Layout's lists, with each mMainBuilding turned into an
/// index of Layout::mFootprints, and changes nothing that is already there (ADR 0005).
void AddLotPlacement(Layout& layout, LotPlacement placement) noexcept;

} // namespace CityGrammar::Detail
