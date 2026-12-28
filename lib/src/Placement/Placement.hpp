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
// It handles a Lot with its street on one side, a corner Lot and a Lot of any shape. Whole Blocks
// with `around`, `Bay` and the Church come later: their land stays green for now.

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
/// Placement there. `lot.corner` holds when its street front turns by more than 45 degrees
/// (CornerEdges). On a corner Lot, `back` measures from all the edges of that street front together
/// (StreetFront), so a piece is the band between its two distances from all of them, while
/// `across`, `lot.width` and `lot.depth` keep to the longest of them. The distance from an edge is
/// that from the line it lies on, so where the front bends inwards, a piece may also hold land near
/// such a line but away from every street. Another street front, such as a street at the back,
/// changes nothing. The Choices it keeps (Lot::mKeptChoices) aren't rolled again. A cut splits the
/// length of its piece from its `from` side: fixed parts take their size, `at least` parts their
/// size or more, `repeat` as many parts as fit, and `rest` what is left. A case whose cut doesn't
/// fit, or one of whose sizes gives no value, doesn't apply, and when none does, the land stays
/// green. A building that reaches across the whole Lot takes the Lot's shape. Any other has to be a
/// rectangle that lies on the Lot and overlaps no other building: when it doesn't, it is tried at
/// 90, 80 and 68 % of its size, keeping the middle of its front, and at each size, also its own,
/// 1.5, 3 and 5 m further back. On a corner Lot of a grown town, the District Kind `grown_town` of
/// a Rule File of the Era `Pre-industrial` or one based on it, a building is cut back to at most 12
/// m along each of the two streets, from its end nearer the corner. A building that is under 2 m
/// either way, that has fewer than 3 or more than 12 corners, or that doesn't fit by then, is left
/// out, and its land stays green. The land of its piece that a building leaves stays green, and no
/// open land lies under a building that left its piece. A building that isn't a Main Building
/// belongs to the Main Building of the Lot that it touches, else to the nearest by centroid.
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
