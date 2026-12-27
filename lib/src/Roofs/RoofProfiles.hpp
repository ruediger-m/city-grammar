#pragma once

#include "Roofs/StraightSkeleton.hpp"

#include <cstdint>
#include <optional>
#include <span>
#include <vector>

// The profiles of the roofs that give each edge its own: the mansard, and the roof that is steep at
// the street and nearly flat behind. Their values give the roofs of the approved pictures of the
// buildings in 3D. Heights are metres above the eaves, and slopes a rise over a run.

namespace CityGrammar::Detail {

/// Where an edge of a Footprint's outline stands, which decides its profile.
enum class EdgeSide : std::uint8_t {
    /// At the street.
    Street,
    /// A shared wall, against a neighbour: a wall all the way up.
    SharedWall,
    /// Free, but not at the street, such as at a yard.
    Other,
};

/// The mansard's face above every edge that isn't a shared wall: a slope of 2.6, which changes at
/// 2.92 m to 0.42.
inline constexpr EdgeProfile kMansardFace{.mWall = false,
                                          .mUprightM = 0.0,
                                          .mSlope = 2.6,
                                          .mChange = SlopeChange{.mHeightM = 2.92, .mSlope = 0.42}};

/// The face at the street of the roof that is steep there: a slope of 1.7, which changes at 2.9 m
/// to 0.12.
inline constexpr EdgeProfile kSteepStreetFace{.mWall = false,
                                              .mUprightM = 0.0,
                                              .mSlope = 1.7,
                                              .mChange =
                                                  SlopeChange{.mHeightM = 2.9, .mSlope = 0.12}};

/// The face of that roof above every other edge that isn't a shared wall: 0.9 m upright, then a
/// slope of 0.16.
inline constexpr EdgeProfile kSteepBackFace{
    .mWall = false, .mUprightM = 0.9, .mSlope = 0.16, .mChange = std::nullopt};

/// A wall all the way up, as a shared wall is.
inline constexpr EdgeProfile kWallFace{
    .mWall = true, .mUprightM = 0.0, .mSlope = 1.0, .mChange = std::nullopt};

/// The profiles of a mansard, one per edge of the outline, from where each edge stands.
[[nodiscard]] std::vector<EdgeProfile> MansardProfiles(std::span<const EdgeSide> sides);

/// The profiles of the roof that is steep at the street and nearly flat behind, one per edge of the
/// outline, from where each edge stands.
[[nodiscard]] std::vector<EdgeProfile> SteepToStreetProfiles(std::span<const EdgeSide> sides);

} // namespace CityGrammar::Detail
