#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

// What a Settlement is made from, besides its Rule Files: its seed, whether it is a Borough, its
// Region, its river and railway, and its Phases. A Settlement File keeps these.

namespace CityGrammar {

/// The part of Germany a Settlement stands in, in the order of the words of the fact `region`.
enum class Region : std::uint8_t {
    /// `north`
    North,
    /// `centre_and_south`
    CentreAndSouth,
};

/// How important a place is when a Phase ends, in the order of the words of the fact `rank`.
enum class Rank : std::uint8_t {
    /// `village`
    Village,
    /// `small_town`
    SmallTown,
    /// `middle_sized_town`
    MiddleSizedTown,
    /// `big_city`
    BigCity,
};

/// A side of the Centre, in the order of the words `north`, `east`, `south` and `west`.
enum class CompassSide : std::uint8_t {
    /// `north`
    North,
    /// `east`
    East,
    /// `south`
    South,
    /// `west`
    West,
};

/// The least and the most distance from the Centre to the middle of a river or a railway, in
/// metres.
inline constexpr double kLeastLineDistanceM = 150.0;
inline constexpr double kMostLineDistanceM = 1500.0;

/// The least and the most width of a river's water, in metres.
inline constexpr double kLeastWaterWidthM = 8.0;
inline constexpr double kMostWaterWidthM = 100.0;

/// The settings of a river: each value, or none to let the program choose. Make a Settlement
/// refuses a value outside its limits.
struct RiverSettings {
    /// The side of the Centre where its middle lies.
    std::optional<CompassSide> mSide = std::nullopt;
    /// From the Centre to its middle, in metres: from kLeastLineDistanceM to kMostLineDistanceM.
    std::optional<double> mDistanceM = std::nullopt;
    /// The width of the water, in metres: from kLeastWaterWidthM to kMostWaterWidthM.
    std::optional<double> mWidthM = std::nullopt;

    /// Whether both give the same values.
    [[nodiscard]] bool operator==(const RiverSettings&) const = default;
};

/// The settings of a railway: each value, or none to let the program choose. Make a Settlement
/// refuses a value outside its limits.
struct RailwaySettings {
    /// The side of the Centre where its middle lies.
    std::optional<CompassSide> mSide = std::nullopt;
    /// From the Centre to its middle, in metres: from kLeastLineDistanceM to kMostLineDistanceM.
    std::optional<double> mDistanceM = std::nullopt;

    /// Whether both give the same values.
    [[nodiscard]] bool operator==(const RailwaySettings&) const = default;
};

/// The settings of one Phase.
struct PhaseSettings {
    /// The name of its Era, as its Rule File spells it, such as "Pre-industrial".
    std::string mEra = {};
    /// How many Main Buildings it asks for: at least 20, and together the Phases ask for at most
    /// 10,000.
    std::int64_t mMainBuildings = 0;
    /// The District Kind it builds, as its Era's Rule File names it, or none to pick one by the
    /// shares of `belongs`.
    std::optional<std::string> mDistrictKind = std::nullopt;
    /// The Rank it ends with, or none for the one that follows from the Main Buildings.
    std::optional<Rank> mRank = std::nullopt;
};

/// The settings of a Settlement.
struct SettlementSettings {
    /// The seed that every random value comes from.
    std::uint64_t mSeed = 0;
    /// Whether it is a Borough, a piece of a larger city.
    bool mBorough = false;
    /// The Region it stands in.
    Region mRegion = Region::CentreAndSouth;
    /// Its river, or none for a Settlement without one.
    std::optional<RiverSettings> mRiver = std::nullopt;
    /// Its railway, or none for a Settlement without one.
    std::optional<RailwaySettings> mRailway = std::nullopt;
    /// Its Phases, oldest first.
    std::vector<PhaseSettings> mPhases = {};
};

} // namespace CityGrammar
