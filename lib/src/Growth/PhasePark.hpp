#pragma once

#include "Geometry/Grid.hpp"
#include "Growth/CutInTwo.hpp"
#include "Growth/FillLand.hpp"
#include "Growth/ParkAndAxis.hpp"
#include "Growth/StreetsValues.hpp"
#include "Layout/Layout.hpp"
#include "Rules/RuleFile.hpp"

#include <cstddef>
#include <optional>
#include <span>
#include <utility>
#include <vector>

// The park of a Contemporary Phase (#369): a strip `width` metres wide along one edge of its land,
// with a street beside it and, on a large piece, the green axis leading to it
// (Growth/ParkAndAxis.hpp). GrowLaterPhase shares out the land of all its sides first
// (SharedLand), chooses the park among all their pieces here, then fills them, and writes the park
// as a Block of its District. Nothing here rolls anything: the streets of the park's piece take
// their random values from the piece, as every piece does (ADR 0001).

namespace CityGrammar::Detail {

/// The width of the park of District Kind `kind`, in metres, read with `reader`: of its first line
/// of `amenities` of the Amenity park with `where = "outer_edge"` and a `width`, when its `when`
/// holds or it has none, the first case of `width` that applies, when that is a number above 0
/// that fits the grid. None without such a line, when its `when` doesn't hold, or when its width
/// is no such number.
[[nodiscard]] std::optional<double> ParkWidthOf(const DistrictKind& kind, ValueReader& reader);

/// One side of the land of a Phase, shared out (SharedLand), for ChoosePark.
struct ParkSideLand {
    /// Its pieces. It has to outlive the call.
    const SharedLand* mLand = nullptr;
    /// For each District Kind of the side, as SharedLand numbers them, the index of the District
    /// Kind of the Phase.
    std::vector<std::size_t> mKindOf = {};
};

/// What a District Kind of a Phase brings to its park.
struct ParkKind {
    /// The width of its park (ParkWidthOf); none when its land can't have the park.
    std::optional<double> mWidthM = std::nullopt;
    /// The values of its `cut_in_two`, which fill the rest of the park's piece.
    CutValues mValues = {};
};

/// The park that ChoosePark lays out.
struct PhasePark {
    /// The index of the side, in the order given to ChoosePark.
    std::size_t mSide = 0;
    /// The streets of its piece, for SharedLand::Fill of that side. PieceStreets::mGreenAxis, if
    /// set, is the green axis.
    PieceFill mFill = {};
    /// The edge of that piece that it lies along, numbered as for
    /// StreetPiece::mHalfWidthGuOfEachEdge.
    std::size_t mEdge = 0;
    /// The park's area as ParkAndAxis gives it, from the streets of its piece alone.
    Rings mArea = {};
};

/// The park of a Phase of the sides `sides`, or none. A Phase gets one park when at least one of
/// its District Kinds `kinds` has a width, the width of the first of them, whichever kinds share
/// its land. Only the pieces of a kind with a width can have it. Of those, ParkAndAxis picks the
/// edge and lays out the park, with the CutValues of the kind of the piece it picks; beyond an edge
/// on the border to the older District lies an older District, but in a first Phase
/// (`firstPhase`), where it is the square at the Centre, nothing that counts. None when no kind has
/// a width, or no edge counts. Preconditions: each side's land outlives the call, and its
/// SharedLand::Fill wasn't called; each index of ParkSideLand::mKindOf indexes `kinds`.
[[nodiscard]] std::optional<PhasePark> ChoosePark(std::span<const ParkSideLand> sides,
                                                  std::span<const ParkKind> kinds, bool firstPhase);

/// The Block of the park whose area ParkAndAxis gave as `area`, once the streets of the Phase are
/// final: of the Districts `districts` of the Phase, the one that shares most land with it, and of
/// the land of that District without the land of all streets `streets` and without the Blocks of
/// the green `green` (each with the index of its District among `districts`), the connected piece
/// that shares most land with `area`, the first of those as large. Its District and its area, or
/// none when no such piece shares land with it. std::nullopt as the outer value when Clipper2
/// failed, which on the grid is our bug. Preconditions: the streets meet the preconditions of
/// StreetLand.
[[nodiscard]] std::optional<std::optional<std::pair<std::size_t, Rings>>>
ParkBlockOf(const Rings& area, std::span<const Street> streets, std::span<const District> districts,
            std::span<const std::pair<std::size_t, Rings>> green);

} // namespace CityGrammar::Detail
