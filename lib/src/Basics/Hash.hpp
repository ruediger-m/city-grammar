#pragma once

#include <concepts>
#include <cstdint>
#include <string_view>

namespace CityGrammar::Detail {

/// One fixed id for each generation step or rule that draws random values, so that each draws its
/// own. The list is append-only: a new step or rule adds a value at the end, and values are never
/// reused or renumbered, so a new step doesn't reshuffle the others. A value whose step is gone
/// stays in the list, marked retired. It starts at 1.
enum class StreamId : std::uint32_t {
    /// The result of a Choice, in every step. A Choice per Lot that `lots` uses is rolled before
    /// the Lot is cut, and stays the same in Placement.
    Choice = 1,
    /// Whether the `chance` of a case applies.
    Chance = 2,
    /// Shares without a name, such as those of `storeys`.
    Shares = 3,
    /// Which District Kind a Phase builds when its settings name none, by the shares of `belongs`.
    DistrictKind = 4,
    /// How much the width of a Lot varies, by `vary` of `lots`.
    LotWidth = 5,
    /// The shape of the Centre and its Main Streets in Growth, keyed by a GrowthRoll that names the
    /// question, then by the element it is asked for.
    Growth = 6,
    /// The trees of a shared courtyard of the Contemporary Era in Placement, keyed by the Block,
    /// the number of the tree, the number of its try and a SharedCourtyardRoll that names the
    /// question.
    SharedCourtyard = 7,
    /// The runs of Lots of equal width along one side of a Block, by `run` and `vary` of the
    /// technique `strips`, keyed by the Phase, the Block, the side's number, the run's number and a
    /// StripRoll that names the question.
    LotRun = 8,
    /// The streets of one convex piece of land, by `grids_between_main_streets` or `cut_in_two`,
    /// keyed by the Phase, the number of the piece and a PieceRoll that names the question, then
    /// by the street or the row.
    PieceStreets = 9,
    /// The trees of a Pre-industrial District in Placement, in orchards, churchyards and on greens,
    /// keyed by a TreeSite, the Lot or Block, the number of the tree and a TreeRoll that names the
    /// question.
    Trees = 10,
    /// How the convex pieces of one side of new land are shared out among the District Kinds of a
    /// later Phase: which way round the Centre the shares go, keyed by the Phase and the number of
    /// the side's first piece.
    LandShares = 11,
    /// The trees of a small square at the pointed corner of a Block (CutBlockCorners), keyed by
    /// the Block, the number of the tree and a CornerTreeRoll that names the question.
    BlockCorners = 12,
    /// The Amenities of a Phase after the first: the points by chance that a Block gets for an
    /// Amenity, and at which end a piece of it is cut, keyed by the Phase, the Block's number among
    /// those of the Phase, the AmenityKind, the Amenity's number among those of its kind in the
    /// Phase and an AmenityRoll that names the question.
    PhaseAmenities = 13,
    /// The Main Streets and the outline of a later Phase in Growth, keyed by the Phase and a
    /// LaterRoll that names the question, then by the element it is asked for.
    LaterPhase = 14,
    /// The course of the river and the railway in Growth, keyed by the line (a LineKind), a
    /// LineRoll that names the question, then by the point the question is asked for.
    RiverAndRailway = 15,
};

/// The odd 64-bit constant nearest 2^64 divided by the golden ratio. Adding it is SplitMix64's
/// step, and multiplying by it spreads an integer's low bits over the whole word.
inline constexpr std::uint64_t kGoldenGamma = 0x9E3779B97F4A7C15ULL;

/// SplitMix64's finaliser: a bijection on 64-bit integers in which every input bit flips about
/// half of the output bits.
[[nodiscard]] constexpr std::uint64_t MixBits(std::uint64_t value) noexcept {
    value = (value ^ (value >> 30U)) * 0xBF58476D1CE4E5B9ULL;
    value = (value ^ (value >> 27U)) * 0x94D049BB133111EBULL;
    return value ^ (value >> 31U);
}

/// `Hash` part-way through: its state after the seed, the stream and any leading coordinates.
/// Code that hashes many coordinates behind the same leading words, such as every Lot of one
/// Block, mixes those words once: `HashPrefix(seed, stream, a).Hash(b, c)` is
/// `Hash(seed, stream, a, b, c)`, bit for bit, because `Hash` is built on it.
class HashPrefix {
public:
    /// A prefix that hashes nothing, for arrays filled later. Its hashes are not `Hash` values.
    constexpr HashPrefix() noexcept = default;

    /// The state after the seed, the stream and the leading coordinates, in that order.
    template <std::integral... Coordinates>
    constexpr HashPrefix(std::uint64_t seed, StreamId stream, Coordinates... leading) noexcept
        // SplitMix64's first output for the seed, then the stream mixed in.
        : mState(MixIn(MixBits(seed + kGoldenGamma), static_cast<std::uint64_t>(stream))) {
        ((mState = MixIn(mState, static_cast<std::uint64_t>(leading))), ...);
    }

    /// The hash of the prefix's words followed by these coordinates.
    template <std::integral... Coordinates>
    [[nodiscard]] constexpr std::uint64_t Hash(Coordinates... coordinates) const noexcept {
        std::uint64_t state = mState;
        ((state = MixIn(state, static_cast<std::uint64_t>(coordinates))), ...);
        return state;
    }

private:
    // Each word mixed in turn. The multiplication is a bijection, so different words never meet
    // the state as the same value.
    [[nodiscard]] static constexpr std::uint64_t MixIn(std::uint64_t state,
                                                       std::uint64_t word) noexcept {
        return MixBits(state ^ (word * kGoldenGamma));
    }

    std::uint64_t mState = 0;
};

/// The one source of random values in generation (ADR 0001): a 64-bit hash of the seed, the stream
/// and any number of integer coordinates, such as grid points or indices. Our own code turns it
/// into a number, so it is the same with every standard library. Signed coordinates hash the same
/// at any width: `std::int32_t{-1}` and `std::int64_t{-1}` give the same value. The order of the
/// coordinates matters. Changing what this returns changes every Settlement, so the values are
/// pinned by a test.
template <std::integral... Coordinates>
[[nodiscard]] constexpr std::uint64_t Hash(std::uint64_t seed, StreamId stream,
                                           Coordinates... coordinates) noexcept {
    return HashPrefix(seed, stream).Hash(coordinates...);
}

/// Our own 64-bit FNV-1a over the bytes of `text`, UTF-8 for a name of a Rule File, so that a name
/// can be a coordinate of `Hash`. Changing what this returns changes every Settlement, so the
/// values are pinned by a test.
[[nodiscard]] constexpr std::uint64_t HashText(std::string_view text) noexcept {
    std::uint64_t hash = 0xCBF29CE484222325ULL;
    for (const char character : text) {
        hash ^= static_cast<std::uint8_t>(character);
        hash *= 0x100000001B3ULL;
    }
    return hash;
}

/// A hash's top 53 bits as a double in [0, 1), every value equally likely.
[[nodiscard]] constexpr double ToUnitDouble(std::uint64_t hash) noexcept {
    return static_cast<double>(hash >> 11U) * 0x1.0p-53;
}

} // namespace CityGrammar::Detail
