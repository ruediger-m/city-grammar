#pragma once

#include "Geometry/Grid.hpp"
#include "Growth/ConvexPieces.hpp"
#include "Growth/CutInTwo.hpp"
#include "Growth/GridStreets.hpp"
#include "Growth/ParkAndAxis.hpp"
#include "Growth/PieceStreets.hpp"
#include "Growth/PlainRows.hpp"
#include "Layout/Layout.hpp"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <utility>
#include <variant>
#include <vector>

// Fills one side of new land of a later Phase with streets: cuts it into convex pieces, shares
// them out among the District Kinds of the Phase, and fills each piece with the street technique
// of its kind (Growth/GridStreets.hpp, Growth/CutInTwo.hpp, Growth/PlainRows.hpp). The sketch is in
// metres, with doubles, and every point is on the grid as soon as it is decided (ADR 0009). Every
// random value comes from Hash(seed, StreamId::LandShares, Phase, first piece, ...) or, in a piece,
// Hash(seed, StreamId::PieceStreets, Phase, piece, ...) (ADR 0001).

namespace CityGrammar::Detail {

/// How long a piece may be in one direction, in metres, before a street kLongPieceCutM wide cuts
/// it across its middle.
inline constexpr double kLongestPieceM = 900.0;
inline constexpr double kLongPieceCutM = 20.0;

/// The same for a Phase whose District Kinds all lay out `plain_rows`, in metres.
inline constexpr double kLongestPlainPieceM = 330.0;
inline constexpr double kLongPlainPieceCutM = 10.0;

/// How deep a piece of `plain_rows` may be at most in some direction, in metres, for its rows to
/// run along its longest edge whatever that edge lies on (PlainRowsEdge).
inline constexpr double kThinPlainPieceM = 104.0;

/// A piece whose land without its streets is smaller than this, in square metres, or less deep
/// on average, in metres, gets no streets and stays green.
inline constexpr double kLeastPieceSquareM = 1500.0;
inline constexpr double kLeastPieceDepthM = 27.0;

/// How deep on average the land of a piece has to be for streets in a Phase whose District Kinds
/// all lay out `plain_rows`, in metres: a row of houses on one side, as Lots cut that deep get
/// them, rather than green. Fixed, as kPlainBlockDepthM is.
inline constexpr double kLeastPlainPieceDepthM = 16.0;

/// How much wider than the widest `side_street` or `street` of the District Kinds a street is that
/// cuts a piece between two of them, in metres.
inline constexpr double kShareCutWiderM = 5.0;

/// The least rest of a piece, in square metres, that is worth a cut between two District Kinds.
inline constexpr double kLeastShareRestSquareM = 9000.0;

/// The street technique of a District Kind with its values worked out:
/// `grids_between_main_streets`, `cut_in_two` or `plain_rows`.
using PieceTechnique = std::variant<GridValues, CutValues, PlainRowsValues>;

/// A District Kind of the Phase, as far as its streets go.
struct LandKind {
    /// Its street technique.
    PieceTechnique mTechnique = GridValues{};
    /// Its share of the land, from 0 to 1.
    double mShare = 1.0;
};

/// Where FillLand takes its random values from, and what it numbers the pieces from.
struct LandKey {
    std::uint64_t mSeed = 0;
    /// The index of the Phase.
    std::size_t mPhase = 0;
    /// The Centre of the Settlement.
    GridPoint mCentre = {};
    /// The number of the first piece, so that the pieces of several sides of one Phase get
    /// different numbers.
    std::size_t mFirstPiece = 0;
};

/// How long a piece may be before a street cuts it across, how wide that street is, and how deep
/// its land has to be on average for streets, in metres.
struct PieceLimits {
    double mLongestM = kLongestPieceM;
    double mCutM = kLongPieceCutM;
    double mLeastDepthM = kLeastPieceDepthM;
};

/// The PieceLimits of a Phase whose District Kinds all lay out `plain_rows`.
inline constexpr PieceLimits kPlainPieceLimits = {.mLongestM = kLongestPlainPieceM,
                                                  .mCutM = kLongPlainPieceCutM,
                                                  .mLeastDepthM = kLeastPlainPieceDepthM};

/// A convex piece of the land that a District Kind fills with streets.
struct FilledPiece {
    /// Its ring: its corners, counter-clockwise, convex, no three on a line. Slight corners of the
    /// land (LandSketch::Corners) give it a straight line instead.
    Ring mRing = {};
    /// Its District Kind, as an index into the kinds given to FillLand.
    std::size_t mKind = 0;
    /// Its number in the Phase, from LandKey::mFirstPiece on.
    std::size_t mNumber = 0;
    /// Its streets: the first index of them in FilledLand::mStreets, and how many follow.
    std::size_t mFirstStreet = 0;
    std::size_t mStreetCount = 0;
};

/// What FillLand laid out.
struct FilledLand {
    /// The new streets, none of them a Main Street: first those that cut the land, then those of
    /// the pieces, piece by piece. Each holds every point where another new one ends on it.
    std::vector<Street> mStreets = {};
    /// How many of FilledLand::mStreets, from the first, cut the land.
    std::size_t mLandCuts = 0;
    /// The points on the edges of the land where a new street ends, by edge and then along it,
    /// which the street of that edge has to hold.
    std::vector<LandEdgePoint> mEdgePoints = {};
    /// The pieces, by their numbers.
    std::vector<FilledPiece> mPieces = {};
    /// The land that stays green because no Block fits there, each a ring counter-clockwise.
    std::vector<Ring> mGreen = {};
};

/// The width of the streets of `technique` that cut the land: `side_street` or `street`, in metres.
[[nodiscard]] double StreetWidthM(const PieceTechnique& technique) noexcept;

/// The edge of `piece` whose direction the rows of `plain_rows` take: its longest edge when the
/// piece is less than kThinPlainPieceM deep across some edge, measured square to it from the edge
/// to the furthest corner; else its longest edge on the border to the older District (`onBorder`),
/// else its longest on a Main Street (`onMainStreet`), else its longest with a street, that is,
/// not on the outer edge of the Settlement, else its longest edge. Of edges as long, the first.
/// Preconditions: as for PieceSketch, and `onBorder` and `onMainStreet` have an entry for each
/// edge.
[[nodiscard]] std::size_t PlainRowsEdge(const StreetPiece& piece, std::span<const bool> onBorder,
                                        std::span<const bool> onMainStreet);

/// Fills `land` with the streets of `kinds`, with every random value from `key`:
/// - Inward corners: the land is cut at its sharpest inward corner, by a street as wide as
///   StreetWidthM of the first kind, and the parts again, until all are convex
///   (LandSketch::MakeConvex). Tried are the middle between the two edges, each edge carried on, a
///   right angle to each edge longer than kRightAngleEdgeM, and the direction of every older street
///   that arrives within kOlderNearCornerM. The best avoids, in this order, leaving only one part,
///   a street that reaches no other, a part under kLeastPartSquareM and one less than
///   kLeastPartDepthM deep on average, and then has the sharpest corner, at the inward corner and
///   where it ends, the least sharp, by its sine up to 90 degrees; going on from an older street
///   counts kGoesOnCounts more. A slight corner (LandSketch::Corners) gets no street. At an edge
///   without a street, a cut runs on out of the land.
/// - Pieces: a piece longer than PieceLimits::mLongestM in the direction of its longest edge or
///   at a right angle to it is cut across, by a street PieceLimits::mCutM wide, where it halves
///   its area. A piece whose land without its streets is under kLeastPieceSquareM, or less than
///   PieceLimits::mLeastDepthM deep on average along its longest edge, stays green, and so does a
///   part that no cut makes convex.
/// - Shares: the pieces are handed out round the Centre, in one stretch for each kind in the order
///   of `kinds`, until it has its share of the area of the pieces. The walk starts in the middle of
///   the widest gap between the directions of the pieces from the Centre, and the seed picks which
///   way round it goes. Each step takes, of the pieces that touch those of the kind, else those
///   that touch any handed out, else all, one that leaves the rest hanging together, the first
///   round the Centre. A piece larger than what is left of a share and kLeastShareRestSquareM more
///   is cut so that its first part fills the share, by a street kShareCutWiderM wider than the
///   widest StreetWidthM of `kinds`: running away from the Centre, or, where that leaves a part too
///   small for streets, across, the share on the side of the Centre. Where neither cut works, or
///   what is left of the share is under kLeastShareRestSquareM, the piece goes whole to the kind
///   whose part is the larger. With one kind, it gets all.
/// - Filling: each piece is filled by its kind's technique alone, without `green_axis`, along the
///   edge that BestLongSide picks, starting from its longest edge on a Main Street, else on the
///   border to the older District, else its longest edge; `plain_rows` along the edge that
///   PlainRowsEdge picks. An edge of a piece stands for the stretches of the land it spans, and has
///   no street only where none of them has one, so that `plain_rows` lays a field row there. An
///   older street that arrives at the land
///   goes on in the piece where it arrives. Where a piece has a straight line for slight corners,
///   its streets end on the real edge, where their last stretch crosses it.
/// Preconditions: as for LandSketch, `kinds` has at least one entry and its shares add up to 1,
/// and every value of a technique is above 0.
[[nodiscard]] FilledLand FillLand(const NewLand& land, std::span<const LandKind> kinds,
                                  const LandKey& key, const PieceLimits& pieceLimits = {});

/// The streets that a caller laid out for one piece of a SharedLand, which SharedLand::Fill takes
/// in place of those of the piece's technique, such as those of the park and its piece
/// (Growth/ParkAndAxis.hpp).
struct PieceFill {
    /// The index of the piece, as for SharedLand::DistrictPieceOf.
    std::size_t mPiece = 0;
    /// Its streets, laid out in the piece that SharedLand::DistrictPieceOf gives.
    PieceStreets mStreets = {};
};

/// FillLand in its two steps, so that the pieces of all sides of a Phase are known before any is
/// filled: the park of a Contemporary Phase is chosen among them all (Growth/PhasePark.hpp).
class SharedLand {
public:
    /// The steps of FillLand up to its pieces and their shares: inward corners, pieces and shares.
    /// `land` has to outlive it. Preconditions: those of FillLand.
    SharedLand(const NewLand& land, std::span<const LandKind> kinds, const LandKey& key,
               const PieceLimits& pieceLimits = {});

    /// How many pieces the kinds got.
    [[nodiscard]] std::size_t PieceCount() const noexcept { return mShared.size(); }

    /// The District Kind of piece `piece`, as an index into the kinds given.
    [[nodiscard]] std::size_t KindOf(std::size_t piece) const noexcept {
        return mShared[piece].second;
    }

    /// Piece `piece` as the street techniques see it, numbered from LandKey::mFirstPiece on, with
    /// what lies beyond each edge: a Main Street, else the border to the older District, else the
    /// outer edge where none of the stretches of the land it stands for has a street, else
    /// something else. Precondition: `piece` is below PieceCount.
    [[nodiscard]] DistrictPiece DistrictPieceOf(std::size_t piece) const;

    /// The last step of FillLand, filling, and what FillLand gives. The piece of `laidOut`, if
    /// given, takes its streets, which end on the real ring and are held by the streets there as
    /// those of any piece; every other piece is filled as FillLand fills it. Call it once.
    [[nodiscard]] FilledLand Fill(const std::optional<PieceFill>& laidOut);

private:
    LandSketch mSketch;
    std::vector<LandKind> mKinds;
    LandKey mKey;
    std::vector<std::pair<LandPart, std::size_t>> mShared;
    // The green found while sharing.
    FilledLand mFilled;
};

} // namespace CityGrammar::Detail
