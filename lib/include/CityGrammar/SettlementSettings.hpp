#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

// What a Settlement is made from, besides its Rule Files: its seed, whether it is a Borough, its
// Region and its Phases. A Settlement File keeps these.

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

/// The settings of one Phase.
struct PhaseSettings {
    /// The name of its Era, as its Rule File spells it, such as "Pre-industrial".
    std::string mEra = {};
    /// How many Main Buildings it asks for. Together the Phases ask for 20 to 10,000, and every
    /// Phase after the first for at least 20.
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
    /// Its Phases, oldest first.
    std::vector<PhaseSettings> mPhases = {};
};

} // namespace CityGrammar
