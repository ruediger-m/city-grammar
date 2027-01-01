#pragma once

#include "Geometry/Grid.hpp"
#include "Growth/Directions.hpp"
#include "Growth/RiverAndRailway.hpp"

#include <CityGrammar/Result.hpp>

#include <array>
#include <cstdint>
#include <optional>
#include <vector>

// Where the station stands: its place at the edge of the railway's land, on the Centre's side, its
// building, the square in front of it, and the first points of the Main Street that leads there.
// The place is sketched in metres, with directions as vectors of doubles, and rounded to the grid
// once it is chosen (ADR 0009). Whether the square and the street touch land they keep out of is
// decided exactly, on the grid, and so is where the square meets the railway's land.

namespace CityGrammar::Detail {

/// The places that are looked at lie this far apart along the edge of the railway's land, in
/// metres, up to kStationPlacesReachM on both sides of the place nearest the Centre.
inline constexpr double kStationPlacesApartM = 20.0;
inline constexpr double kStationPlacesReachM = 320.0;

/// A place less than kStationNearPassageM from the middle of a Passage of the railway counts
/// kStationNearPassageCostM further away, and by what is missing to kStationNearPassageM besides.
inline constexpr double kStationNearPassageM = 150.0;
inline constexpr double kStationNearPassageCostM = 400.0;

/// A place less than kStationNearRiverM from the river's land counts kStationNearRiverCostM
/// further away.
inline constexpr double kStationNearRiverM = 110.0;
inline constexpr double kStationNearRiverCostM = 900.0;

/// The station's building, in metres: its length along the railway, with its middle at the middle
/// of the place, and how far its back and its front lie from the edge of the railway's land, where
/// that is straight.
inline constexpr double kStationBuildingLengthM = 45.0;
inline constexpr double kStationBuildingBackM = 1.5;
inline constexpr double kStationBuildingFrontM = 15.5;

/// The size of the station's square.
enum class StationSquare : std::uint8_t {
    /// kSmallStationSquareLengthM along the railway, kSmallStationSquareDepthM away from it.
    Small,
    /// kLargeStationSquareLengthM along the railway, kLargeStationSquareDepthM away from it.
    Large,
};

/// The length of the square along the railway and its depth away from it, from the middle of the
/// place, the building included, in metres.
inline constexpr double kSmallStationSquareLengthM = 54.0;
inline constexpr double kSmallStationSquareDepthM = 52.0;
inline constexpr double kLargeStationSquareLengthM = 90.0;
inline constexpr double kLargeStationSquareDepthM = 58.0;

/// What the place of the station is worked out from, besides the river and the railway.
struct StationInput {
    std::uint64_t mSeed = 0;
    /// The Centre of the Settlement.
    GridPoint mCentre = {};
    /// The middles of the railway's Passages.
    std::vector<GridPoint> mPassages = {};
    /// The size of the square.
    StationSquare mSquare = StationSquare::Small;
    /// The width of a Main Street with its pavements, in metres, above 0.
    double mMainStreetWidthM = 0.0;
    /// Land that the square and the street have to keep out of, such as the older Districts, in
    /// canonical form.
    Rings mKeepOut = {};
};

/// A point in the frame of a station's place, in metres from its middle: along the railway and
/// away from it.
struct InFrame {
    double mAlongM = 0.0;
    double mAwayM = 0.0;
};

/// The frame of a station's place: along the railway and away from it, from its middle, in metres.
struct PlaceFrame {
    PointM mOrigin = {};
    Direction mAlong = {};
    Direction mAway = {};

    /// The point `alongM` along the railway and `awayM` away from it.
    [[nodiscard]] PointM At(double alongM, double awayM) const noexcept {
        return Moved(Moved(mOrigin, mAlong, alongM), mAway, awayM);
    }

    /// Where `point` lies in the frame.
    [[nodiscard]] InFrame Local(const PointM& point) const noexcept {
        const double eastM = point.mEastM - mOrigin.mEastM;
        const double northM = point.mNorthM - mOrigin.mNorthM;
        return {.mAlongM = (eastM * mAlong.mEast) + (northM * mAlong.mNorth),
                .mAwayM = (eastM * mAway.mEast) + (northM * mAway.mNorth)};
    }
};

/// Where the station stands.
struct StationPlace {
    /// The middle of the place, on the edge of the railway's land.
    GridPoint mMiddle = {};
    /// Along the railway, the way its centre line runs, at the middle of the place.
    Direction mAlong = {};
    /// Away from the railway, towards the Centre's side, at right angles to mAlong.
    Direction mAway = {};
    /// The square, the building included: one outer ring, in canonical form. Its back edge is the
    /// edge of the railway's land.
    Rings mSquare = {};
    /// The building's corners: 4 points, counter-clockwise, with right angles up to rounding.
    Ring mBuilding = {};
    /// The building's front, which faces away from the railway: two points of mBuilding, in its
    /// order, so the building lies on the left of the front.
    std::array<GridPoint, 2> mFront = {};
    /// The Main Street from the front on: the middle of the front of the square, half a street's
    /// width in front of it; the corner, half a street's width outside the square in both
    /// directions; and where the street meets the railway's land beside the square, half a
    /// street's width from it.
    std::array<GridPoint, 3> mStreet = {};
    /// Whether the street turns round the corner of the square in the direction of mAlong, rather
    /// than against it.
    bool mStreetTurnsAlong = false;
};

/// Where the station of `lines`' railway stands, for `input`:
/// - The places: the point of the edge of the railway's land on the Centre's side that comes
///   nearest the Centre, and on both sides of it, every kStationPlacesApartM up to
///   kStationPlacesReachM, the point of that edge nearest the one as far along the direction of
///   the edge there.
/// - The best place is the one nearest the Centre, where a place near a Passage
///   (kStationNearPassageM) or near the river's land (kStationNearRiverM) counts further away. Of
///   two as good, the one nearer to the middle of the places counts, then the one further along
///   the railway's centre line.
/// - A place doesn't count when its square or the land of the street along all three points of
///   mStreet, a Main Street of mMainStreetWidthM, would touch `mKeepOut` or the river's land, by
///   LandTouches, or when the building or the street wouldn't fit between the railway's land and
///   the front of the square. Nor does it where the railway bends away so sharply that its land
///   comes to lie half its width or more behind the middle of the place within the length of the
///   square, which LayRiverAndRailway never lets it: the square would end short of the land.
/// - The square: kSmallStationSquareLengthM or kLargeStationSquareLengthM long along the railway,
///   its middle at the middle of the place, from the railway's land to kSmallStationSquareDepthM
///   or kLargeStationSquareDepthM away from the middle of the place.
/// - The building: kStationBuildingLengthM long, from kStationBuildingBackM to
///   kStationBuildingFrontM away from the middle of the place, and further away by as much as the
///   railway's land comes nearer behind it.
/// - The street turns round the corner away from the nearest Passage, or without one, the side
///   that Hash(seed, StreamId::RiverAndRailway, LineKind::Railway, LineRoll::StationTurn) picks.
///
/// Returns std::nullopt, which is no error, when no place is left. Returns ErrorCode::OutOfRange
/// when Clipper2 fails, which on the grid is our bug. Preconditions: `lines` has a railway, as
/// LayRiverAndRailway lays it out, and input.mMainStreetWidthM > 0.
[[nodiscard]] Result<std::optional<StationPlace>> PlaceStation(const RiverAndRailway& lines,
                                                               const StationInput& input) noexcept;

} // namespace CityGrammar::Detail
