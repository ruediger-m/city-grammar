#pragma once

#include "Geometry/Grid.hpp"
#include "Growth/CutInTwo.hpp"
#include "Growth/PieceStreets.hpp"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <vector>

// The park and the green axis of a Contemporary District: along one edge of one of its convex
// pieces, a strip of land becomes the park, with a street beside it, and `cut_in_two` fills the
// rest of that piece, its first cut the green axis, which leads to the park. The caller decides
// whether a park is due at all, and fills the other pieces, whose streets don't depend on it.
// Sketched in metres and rounded to the grid at the end, as the street techniques of a piece are
// (ADR 0009).

namespace CityGrammar::Detail {

/// What lies beyond an edge of a piece of the land of a District.
enum class BeyondEdge : std::uint8_t {
    /// A Main Street.
    MainStreet,
    /// An older District.
    OlderDistrict,
    /// The outer edge of the Settlement.
    OuterEdge,
    /// Something else, such as another piece of the same District.
    Other,
};

/// A convex piece of the land of a District, with what lies beyond each of its edges and where
/// the random values of its streets come from.
struct DistrictPiece {
    StreetPiece mPiece = {};
    /// For each edge, numbered as for StreetPiece::mHalfWidthGuOfEachEdge, what lies beyond it.
    std::vector<BeyondEdge> mBeyondEachEdge = {};
    PieceKey mKey = {};
};

/// How long an edge has to be, at least, for the park to lie along it: longer than this, in
/// metres, measured along its centre line.
inline constexpr double kParkEdgeM = 90.0;

/// The width of the street along the park, in metres.
inline constexpr double kParkStreetM = 10.0;

/// How large the land of the rest of the piece has to be for its first cut to be the green axis:
/// more than this, in square metres.
inline constexpr double kGreenAxisSquareM = 60'000.0;

/// Along which edge of which piece the park lies.
struct ParkSide {
    /// The index of the piece.
    std::size_t mPiece = 0;
    /// The edge, numbered as for StreetPiece::mHalfWidthGuOfEachEdge.
    std::size_t mEdge = 0;

    friend bool operator==(const ParkSide&, const ParkSide&) = default;
};

/// The park of a District and the streets of its piece.
struct Park {
    /// Where it lies.
    ParkSide mSide = {};
    /// Its area on the grid, in canonical form: one outer ring and any holes. Empty when Clipper2
    /// failed, which on the grid is our bug.
    Rings mArea = {};
    /// The rest of the piece beyond the park, which `cut_in_two` fills: a convex piece whose edge
    /// mParkStreetEdge is the centre line of the street along the park, and whose other edges lie
    /// on those of the piece, with their streets and the older streets that end at them beyond the
    /// land of the street along the park.
    StreetPiece mRest = {};
    /// The edge of mRest that is the centre line of the street along the park.
    std::size_t mParkStreetEdge = 0;
    /// The streets of the whole piece: first the street along the park, kParkStreetM wide and no
    /// Main Street, which runs from edge to edge of the piece and holds every point where a street
    /// of the rest ends on it; then those of the rest, as CutInTwo gives them. The points on the
    /// edges are numbered by the edges of the piece, not of mRest. PieceStreets::mGreenAxis indexes
    /// mStreets, and PieceStreets::mBlocksM are those of the rest.
    PieceStreets mStreets = {};
};

/// The edge along which the park lies, of all edges of `pieces`: the longest edge towards an
/// older District that is longer than kParkEdgeM, or without one, the longest such on the outer
/// edge. Of two that are as long, the one in the piece that comes first, then the edge that comes
/// first. An edge counts only if the land of the piece beyond the park, `parkWidthM` wide, and its
/// street, kParkStreetM wide, measured at right angles to the edge from the land of its street, or
/// from the edge itself where no street runs, has at least kLeastBlockSquareM and is at least
/// kLeastBlockDepthM deep across the edge. None when no edge counts. Preconditions: each piece as
/// for PieceSketch, with a side for each edge, and `parkWidthM` above 0.
[[nodiscard]] std::optional<ParkSide> ParkSideOf(std::span<const DistrictPiece> pieces,
                                                 double parkWidthM);

/// The park of `pieces` along the edge that ParkSideOf picks, with the streets of its piece, or
/// none when it picks none; then the pieces are filled without a park. Measured at right angles to
/// that edge from the land of its street, or from the edge itself where no street runs, the park
/// takes the first `parkWidthM` metres of the land of the piece, the street along the park the
/// next kParkStreetM, and the rest lies beyond. The park ends at the land of the streets on the
/// other edges and of the street along it, as a Layout has them: the street of an edge next to an
/// edge without a street turns at the corner and runs out of the piece, as a new street does
/// (PieceSketch::AddStreet), and the older streets arrive at their points. The street along the
/// park doesn't end on an older street near where it ends, which would turn it off its line. The
/// older streets that end in the park's part of the piece, or on the land of the street along it,
/// end there and don't go on. CutInTwo fills the rest with `values` and the key of the piece, its
/// long side along the edge, and the green axis as its first cut when the land of the rest is
/// larger than kGreenAxisSquareM; the axis then ends on the street along the park. Preconditions:
/// as for ParkSideOf, and `values` as for CutInTwo.
[[nodiscard]] std::optional<Park> ParkAndAxis(std::span<const DistrictPiece> pieces,
                                              double parkWidthM, const CutValues& values);

} // namespace CityGrammar::Detail
