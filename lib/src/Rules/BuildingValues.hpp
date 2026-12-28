#pragma once

#include "Rules/Evaluation.hpp"
#include "Rules/Facts.hpp"
#include "Rules/RuleFile.hpp"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

// Carries out the keys of `[kind.placement]` that say how one building is built: its storeys, its
// roof and its heights. Placement asks this for each building it places.

namespace CityGrammar::Detail {

/// The height of a storey whose District Kind says none, in metres, and of the ground floor too.
inline constexpr double kDefaultStoreyHeightM = 2.8;

/// The case of a key of a District Kind that gave a value, by name rather than by file position,
/// so that a new comment in a Rule File changes nothing. The Layout keeps it as a RuleSource.
struct CaseSource {
    /// The name of the District Kind, as its Era's Rule File spells it.
    std::string mDistrictKind = {};
    /// The Section the key is in.
    Section mSection = Section::Placement;
    /// The key, such as "storeys".
    std::string mName = {};
    /// The case of the key that applied, counted from 0.
    std::uint32_t mCase = 0;

    friend bool operator==(const CaseSource&, const CaseSource&) = default;
};

/// What the keys of `[kind.placement]` give one building.
struct BuildingValues {
    /// Its storeys above the ground, 1 or more.
    std::int32_t mStoreys = 1;
    /// Its roof.
    RoofKind mRoof = RoofKind::Flat;
    /// The slope of its roof as a rise over a run: above 0, and 0 for a flat roof.
    double mRoofPitch = 0.0;
    /// How far its ground floor lies above the street, in metres, at least 0.
    double mBaseHeightM = 0.0;
    /// The height of its ground floor in metres, at least 0.
    double mGroundFloorHeightM = 0.0;
    /// The height of each storey above the ground floor in metres, at least 0.
    double mStoreyHeightM = 0.0;
    /// The height of the wall between its top storey and the eaves in metres, at least 0.
    double mAtticHeightM = 0.0;
    /// The height of its eaves above the street in metres: the base, the ground floor, the storeys
    /// above it and the attic.
    double mEavesHeightM = 0.0;
    /// The case of `storeys` that gave its storeys, also when `storeys_at_most` then lowered them.
    /// None when no case applied, and for a garage or a shed, which always have 1.
    std::optional<CaseSource> mStoreysFrom = std::nullopt;
};

/// What the keys of `[kind.placement]` of the District Kind at `districtKind` in `file`, which
/// exists, give a building that is the `part` at `place`, with `facts`, the facts of Placement
/// there. `part` is one of the words of the fact `building.part`, which this sets. `seed` is the
/// Settlement's, and rolls the chances and the shares.
///
/// Storeys: the first case of `storeys` that applies, rounded down and at least 1, then at most the
/// first case of `storeys_at_most` that applies, rounded down and at least 1. Without either, 1.
/// A garage and a shed always have 1.
/// Roof: the first case of `roof` that applies, picked before the slope, which may ask about it.
/// Without one, flat.
/// Slope: the first case of `roof_pitch` that applies and gives a number above 0. Without one, 1.
/// A flat roof has 0.
/// Heights: the first case of each that applies and gives a number of at least 0. Without one,
/// `base_height` and `attic_height` are 0, `storey_height` is 2.8 m, and `ground_floor_height` is
/// as `storey_height`.
///
/// A case whose calculation gives no value, or one that isn't finite, doesn't apply, and the next
/// one is tried.
[[nodiscard]] BuildingValues WorkOutBuildingValues(const RuleFile& file, std::size_t districtKind,
                                                   std::uint64_t seed, const FactValues& facts,
                                                   std::string_view part,
                                                   const Place& place) noexcept;

/// The same, with `evaluator`, an Evaluator for the District Kind at `districtKind` in `file` and
/// for the Settlement's seed. It keeps the results of Choices, so a Choice that was rolled before,
/// or kept with Evaluator::Keep, gives the same result here.
[[nodiscard]] BuildingValues WorkOutBuildingValues(Evaluator& evaluator, const RuleFile& file,
                                                   std::size_t districtKind,
                                                   const FactValues& facts, std::string_view part,
                                                   const Place& place) noexcept;

} // namespace CityGrammar::Detail
