#pragma once

#include "Geometry/Grid.hpp"
#include "Layout/BlockSides.hpp"
#include "Layout/Layout.hpp"
#include "Layout/LotsFacts.hpp"
#include "Rules/RuleFile.hpp"

#include <CityGrammar/Result.hpp>

#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

// The Placement step, the fifth of the six (ADR 0004): it carries out the Placement rules of a
// District Kind on a Lot, and so cuts the Lot into Footprints, open land and the lines of walls.
// It handles a Lot with its street on one side, a corner Lot, a Lot of any shape and a Lot that is
// a whole Block, with `around`, makes a Church and a Bay, and lays out the shared courtyard of a
// whole Block in the Contemporary Era.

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
    /// The facts of the Phase: its Rank, Region and the Main Buildings it asks for.
    PhaseFacts mPhaseFacts = {};
    /// The Centre.
    GridPoint mCentre = {};
    /// What each side of each Block of the Layout faces (FindBlockSides), in the order of
    /// Layout::mBlocks, for the facts `block.park` and `street.park`. A Block beyond its end is at
    /// no park.
    std::vector<SidesOfBlock> mBlockSides = {};
};

/// What Placement makes of one Lot, to be added to the Layout with AddLotPlacement.
struct LotPlacement {
    /// The Footprints. A Footprint's mMainBuilding is an index into this list.
    std::vector<Footprint> mFootprints = {};
    /// The open land: of each kind, each connected piece once.
    std::vector<OpenLand> mOpenLand = {};
    /// The lines of the walls.
    std::vector<WallLine> mWalls = {};
    /// The trees of a shared courtyard (AddSharedCourtyard).
    std::vector<Tree> mTrees = {};
    /// The footpaths of a shared courtyard (AddSharedCourtyard).
    std::vector<Footpath> mFootpaths = {};
};

/// Carries out the Placement rules of the District Kind of Lot `lot`'s District, found in `file`
/// by District::mDistrictKind, on that Lot, starting from the rule `Lot`. Changes nothing in the
/// Layout, so that Lots can be placed in parallel.
///
/// The Lot's front is its longest edge at a street (FrameOfLot), of those that face the way of
/// LotDraw::mFacing on a Lot cut by Draws, and its facts are those of Placement there.
/// `lot.cut_for` says what such a Lot was cut for (LotDraw::mCutFor), and is `none` on any other.
/// `lot.corner` holds when its street front turns by more than 45 degrees (CornerEdges), but never
/// on a Lot cut by Draws, which keeps to the street of its side (FrontOfLot). On a
/// corner Lot, `back` measures from all the edges of that street front together (StreetFront), so a
/// piece is the band between its two distances from all of them, while `across`, `lot.width` and
/// `lot.depth` keep to the longest of them. The distance from an edge is that from the line it lies
/// on, so where the front bends inwards, a piece may also hold land near such a line but away from
/// every street. Another street front, such as a street at the back, changes nothing. The Choices
/// it keeps (Lot::mKeptChoices) aren't rolled again. The rule `Lot` cuts all the land from the
/// front to the Lot's deepest point (LotFrame::mBackM), which lies further back than `lot.depth`,
/// the smallest depth, on a Lot that isn't a rectangle. Along `across`, it cuts the whole frame,
/// but a Lot cut by Draws that isn't a whole Block only its street front
/// where the frame reaches more than kBeyondFrontM beyond it (FrontAcrossM), and `lot.width` is the
/// width so cut: at the slanted end of a Block, such a Lot can be much wider behind than at its
/// street, and its building stands in the middle of its front (#299). Parts at a side of the Lot
/// still take its land beyond the front. A cut splits the length of its piece from its `from` side:
/// fixed parts take their size, `at least` parts their size or more, `repeat` as many parts as fit,
/// and `rest` what is left. A case whose cut doesn't fit, or one of whose sizes gives no value,
/// doesn't apply, and when none does, the land stays green. A building that reaches across the
/// whole Lot takes the Lot's shape. Any other has to be a rectangle that lies on the Lot and
/// overlaps no other building: when it doesn't, it is tried at 90, 80 and 68 % of its size, keeping
/// the middle of its front, and at each size, also its own, 1.5, 3 and 5 m further back. Where such
/// a rectangle reaches more than half a grid unit beyond the Lot, which rounding can explain, that
/// side is pulled back until half a grid unit is left, so that it doesn't overlap a neighbour that
/// reaches as far over the side they share. On a corner Lot of an old town centre, a District Kind
/// with a `market_square` among its Amenities, also one it takes over through `based_on`, whatever
/// its name and Era, a building is cut back to at most 12 m along each of the two streets, from its
/// end nearer the corner. In no other District Kind is it cut. A building that takes the shape of
/// its land loses any loop that rounding explains where its outline meets itself. A building that
/// is under 2 m either way, whose outline has fewer than 3 or more than 12 corners or isn't simple,
/// on a Lot of a whole Block one whose outline is thinner than half a metre, as twice its area over
/// its length round it, or that doesn't fit by then, is left out, and its land stays green. The
/// land of its piece that a building leaves stays green, and no open land lies under a building
/// that left its piece, nor does a wall run through it. A building that isn't a Main Building
/// belongs to the Main Building of the Lot that it touches, else to the nearest by centroid.
///
/// `Wall` draws a line through the middle of its piece, along its longer side, cut to the Lot: of
/// the parts left on it, the longest counts, the first of them when two are as long, and an end
/// that the cut moves by no more than kRoundingGu stays where it was, so that on a rectangle
/// the line reaches from side to side. When that is longer than 5 m, a gate of 3 m stands in its
/// middle.
///
/// `lot.amenity` is the name of the Lot's Amenity (Lot::mAmenity), or `none`. On a Lot with an
/// Amenity, every building is a Main Building, except the parts of a Church, a Bay, and a side wing
/// or a rear building, which belong to their Main Building as on any other Lot. When no building
/// that is kept on such a Lot is a Main Building, as where it has no `Front`, its side wings and
/// rear buildings are Main Buildings too.
///
/// `Church` makes a church of width B and length L, from the first applying cases of `width` and
/// `length` of the District Kind's `church` line of `amenities`, each above 0. With only a width, L
/// is 2B; with only a length, B is L / 2; with neither, but an area, B is sqrt(area / 2) and L is
/// 2B; with none, it is 26 x 50 m. Its long axis u runs along the Lot's longest side, the first of
/// them in its canonical ring when two are as long, in the direction of the ring, and n is the
/// left-hand normal of u. Centred on the centroid of its piece's land, it is, in metres from there
/// along u and with w = 0.36B: a tower, 9.6 m square, from -L/2 along u and 4.8 m to either side;
/// the nave with its choir, of the 8 corners (-L/2 + 9.6, +-w), (L/2 - 7, +-w), (L/2 - 7, +-0.75w)
/// and (L/2, +-0.6w); and, when L is 40 m or more, two arms from 0.08L to 0.08L + 0.42B along u,
/// from w to B/2 to either side. The nave is a Main Building, the others are side wings that
/// belong to it. All take the building values of a `main_building`, except that the tower's eaves
/// lie at the church's first applying `tower_height` that is above 0 on the grid, else at twice the
/// nave's. A church that doesn't lie on its piece's land, or overlaps another building, is tried at
/// 90, 80 and 68 % of B and L, keeping the middle of its side at -n, and at each size also its
/// own, 1.5, 3 and 5 m further along n. When nothing fits, all of that is tried again with u turned
/// a quarter to the left, exactly, as on a churchyard whose long sides follow a bending street in
/// many short edges. Its nave is at least 2 m long. When nothing fits then either, its land stays
/// green, and so does the land of its piece that it leaves.
///
/// `Bay` makes a building as other Shapes do, but with the part BuildingPart::Bay, on the first
/// other building, in the order they were placed, that it touches, which needn't be placed before
/// it. It copies that building's storeys, heights and roof, and belongs to its Main Building: the
/// building itself when it is one, else the Main Building it belongs to. It touches a building when
/// they share a stretch of wall, up to rounding, however short, and not just a corner. A Bay that
/// touches no other building but a Bay is left out, and its land stays green.
///
/// A Lot that is a whole Block, whose area equals its Block's, measures `back` and `across` from
/// its longest side instead, the first of them in its canonical ring when two are as long, and is
/// no corner Lot, though `lot.corner` still says whether its street front turns.
///
/// `around` cuts rings from the edge of its piece's land inwards, outermost first, each part its
/// size deep, by OffsetRings with mitre joins; `at least` is its size, and the first `rest` takes
/// the inner area, with no part after it. It fits when land is left inside all the sizes, and
/// without `rest`, that land stays green. Each side of the land, an edge of one of its rings, makes
/// a ring piece of its own: the part of the ring within the band of that side and not within the
/// band of the next side, so that it owns its first corner. In a ring piece `across` runs along its
/// side and `back` inwards from it, a building takes the shape of its land, and `side.number` is 1
/// on the longest side, the first of them when two are as long, and counts on round the rings, so
/// counter-clockwise round a Block. In the inner area, `back` and `across` measure from its longest
/// side, and `side.number` is 0, as outside any ring.
///
/// `block.park` holds on a Lot whose Block lies at a park (SidesOfBlock::mAtPark of
/// PlacementSettings::mBlockSides). `street.park` holds where the Lot's front, the edge its frame
/// starts from, lies along a side of its Block that faces a park (EdgeFacesPark); in a ring piece
/// of `around`, where the side of that piece does. Its inner area keeps the facts of the land it
/// lies in.
///
/// On a Lot that is a whole Block, in the order the buildings were placed, a building nearer than 6
/// m to an earlier kept one that it doesn't touch is left out, unless a third kept building touches
/// both, as at the corner of a row. Then a building in the middle, in the `rest` of an `around`, is
/// left out when it comes nearer than 14.5 m to any other kept building. A church counts as one
/// building here, kept or left out with all its parts. A Bay counts as part of the building it
/// touches: it needs no distance, and no building is left out because of it. The land of a building
/// left out stays green.
///
/// A Lot that is a whole Block, has no Amenity, Lot::mAmenity, and at least one building, and
/// whose District Kind has `whole_block` as the technique of its `lots` (CutsWholeBlocks), gets a
/// shared courtyard once its buildings stand, as in the Contemporary Era: a playground cut out of
/// its green land, footpaths from its edges at a street to the playground, and trees, in
/// LotPlacement::mTrees and LotPlacement::mFootpaths (AddSharedCourtyard in
/// Placement/SharedCourtyards.hpp). No rule of the Rule File says anything about it, and no other
/// Lot gets one.
///
/// A Lot of a rain basin or a playground gets nothing: AddLotAmenities in
/// Placement/LotAmenities.hpp gave it its land.
///
/// A Lot with no edge at a street, or whose District Kind has no rule `Lot`, stays green as a
/// whole, except a Lot of an Amenity that is a whole Block, such as a churchyard on the green: it
/// measures from its longest side as any whole Block does. When Clipper2 fails, which on the grid
/// is our bug, the piece it worked on is left out, and when it fails to grow the land of the
/// streets, no edge is at a street and the whole Lot stays green.
///
/// Returns ErrorCode::RuleFileInvalid, with the position and key path of a rule's case, when rules
/// call each other more than kMostRuleLevels deep or make more than kMostPartsOnLot parts.
/// Preconditions: `lot` indexes a Lot of the Layout, its Block and District exist, `file` has its
/// District Kind, and the words of `settings` are words of their facts.
[[nodiscard]] Result<LotPlacement> PlaceLot(const Layout& layout, std::uint32_t lot,
                                            const RuleFile& file,
                                            const PlacementSettings& settings) noexcept;

/// PlaceLot, with the Lot's edges at a street found against `streetReach` instead of the
/// StreetReach of the whole Layout, so that a caller that places many Lots works that land out
/// once. `streetReach` is StreetReach(layout), or those of its rings whose rectangles touch the
/// Lot's, since a ring winds around no point outside its rectangle; empty when StreetReach fails,
/// so that no edge is at a street and the whole Lot stays green.
[[nodiscard]] Result<LotPlacement> PlaceLot(const Layout& layout, std::uint32_t lot,
                                            const RuleFile& file, const PlacementSettings& settings,
                                            std::span<const Ring> streetReach) noexcept;

/// Adds what PlaceLot made to the end of the Layout's lists, its trees and footpaths included, with
/// each mMainBuilding turned into an index of Layout::mFootprints, and changes nothing that is
/// already there (ADR 0005).
void AddLotPlacement(Layout& layout, LotPlacement placement) noexcept;

} // namespace CityGrammar::Detail
