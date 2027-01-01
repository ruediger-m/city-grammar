#pragma once

#include "Geometry/Bounds.hpp"
#include "Geometry/Grid.hpp"
#include "Layout/Layout.hpp"

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <vector>

// The Surroundings of a Borough: the pale streets, Blocks and plain buildings beyond its edge. They
// are kept beside the Layout and never in it, so no hash, no check and no count of a Layout knows
// them. This part of the spec for river, railway and Borough (#94) is pulled forward: nothing
// grows them yet, and the tests make them by hand.

namespace CityGrammar::Detail {

/// A street of the Surroundings. A street of the Borough that runs on outside it is one of these.
struct SurroundingsStreet {
    /// Its centre line.
    Path mCentreLine = {};
    /// Half its width, in grid units, above 0.
    std::int64_t mHalfWidthGu = 0;
};

/// A Block of the Surroundings.
struct SurroundingsBlock {
    /// Its area, as a Block of a Layout keeps it.
    Rings mArea = {};
    /// Whether it is open land, such as a park, rather than built on.
    bool mOpenLand = false;
};

/// A building of the Surroundings, drawn as a plain box.
struct SurroundingsBuilding {
    /// Its outline, counter-clockwise.
    Ring mOutline = {};
    /// Its storeys, 1 or more.
    std::int32_t mStoreys = 1;
};

/// The Surroundings of a Borough.
struct Surroundings {
    /// Their land: everything outside the Districts that they cover, as canonical rings.
    Rings mLand = {};
    std::vector<SurroundingsStreet> mStreets = {};
    std::vector<SurroundingsBlock> mBlocks = {};
    std::vector<SurroundingsBuilding> mBuildings = {};
};

/// The strength of a place at the distance `distanceM` from the nearest outline of a District:
/// 1.12 − distance / 218, never above 1 or below 0. What has the strength 0 is not drawn.
[[nodiscard]] double StrengthAt(double distanceM) noexcept;

/// The distance at which the strength falls to `strength`, in metres: the inverse of StrengthAt
/// for a strength from 0 to 1.
[[nodiscard]] double DistanceOfStrengthM(double strength) noexcept;

/// How far places lie from the outlines of a Layout's Districts.
class DistrictDistance final {
public:
    /// The distances to the outlines of the Districts of `layout`, which must outlive it.
    explicit DistrictDistance(const Layout& layout) noexcept : mLayout(layout) {}

    /// The distance from `point` to the nearest edge of the outline of a District, in metres,
    /// exact up to the rounding of one square root: the nearest edge is found exactly. Without
    /// Districts, a distance so large that its strength is 0.
    [[nodiscard]] double DistanceM(const GridPoint& point) const noexcept;

    /// The strength of an area, a Block's or a building's: that of its centroid, or 0 when its area
    /// is zero.
    [[nodiscard]] double StrengthOf(std::span<const Ring> area) const noexcept;

private:
    const Layout& mLayout;
};

/// The strength of each Block of `surroundings`, in their order.
[[nodiscard]] std::vector<double> StrengthsOfBlocks(const Layout& layout,
                                                    const Surroundings& surroundings);

/// The strength of each building of `surroundings`, in their order.
[[nodiscard]] std::vector<double> StrengthsOfBuildings(const Layout& layout,
                                                       const Surroundings& surroundings);

/// The rectangle round every Block and building of `surroundings` whose strength, in
/// `blockStrengths` and `buildingStrengths`, is above 0, or none when there is none. Precondition:
/// the strengths are those of StrengthsOfBlocks and StrengthsOfBuildings.
[[nodiscard]] std::optional<Bounds> DrawnBoundsOf(const Surroundings& surroundings,
                                                  std::span<const double> blockStrengths,
                                                  std::span<const double> buildingStrengths);

/// How far apart the Plan cuts the land of the streets of the Surroundings by distance, in metres.
inline constexpr double kStreetBandM = 20.0;

/// The land of the streets of the Surroundings: each street widened by its half width, with
/// mitred joins and flat ends, as the land of a Layout's streets is, joined, without the
/// Districts. Empty without streets; std::nullopt when Clipper2 fails, which is our bug.
[[nodiscard]] std::optional<Rings> SurroundingsStreetLand(const Layout& layout,
                                                          const Surroundings& surroundings);

/// The land within `distanceM` of the Districts of `layout`, the Districts included.
///
/// It grows the Districts in steps of kStreetBandM and then by the rest, each step with square
/// joins, so a corner is cut off instead of rounded: Clipper2's round join calls `sin` and `cos`
/// (ADR 0001). Each step cuts a corner of 90° about 8 % of the step too far out, so the edge lies
/// within about 1.6 m of the true distance, and at the same place in every call. Empty without
/// Districts; std::nullopt when Clipper2 fails, which is our bug. Precondition: `distanceM` is 0
/// or more.
[[nodiscard]] std::optional<Rings> WithinDistanceOfDistricts(const Layout& layout,
                                                             double distanceM);

/// One piece of `land` between two distances from the Districts.
struct DistancePiece {
    /// The land from mFromM to mToM from the Districts.
    Rings mLand = {};
    double mFromM = 0.0;
    double mToM = 0.0;
};

/// `land` cut at each distance of `cutsM`, which rise from above 0: one piece from the Districts to
/// the first cut, and one between each two cuts, as WithinDistanceOfDistricts measures them. What
/// lies beyond the last cut, and inside the Districts, is left out, and so is a piece without land.
/// std::nullopt when Clipper2 fails, which is our bug. Each piece is one call to Clipper2 or two,
/// and it looks at the flag `stop` before each: when the host sets it, it returns the pieces it
/// has so far.
[[nodiscard]] std::optional<std::vector<DistancePiece>>
CutByDistance(const Layout& layout, std::span<const Ring> land, std::span<const double> cutsM,
              const std::atomic<bool>* stop = nullptr);

} // namespace CityGrammar::Detail
