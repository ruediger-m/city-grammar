#pragma once

#include "Geometry/Clipper.hpp"
#include "Geometry/Grid.hpp"
#include "Geometry/Polygon.hpp"
#include "Growth/RiverAndRailway.hpp"
#include "Growth/StationPlace.hpp"
#include "Layout/Layout.hpp"
#include "Placement/Station.hpp"

#include <CityGrammar/Result.hpp>

#include <cstdint>
#include <format>
#include <optional>
#include <span>
#include <string>
#include <utility>
#include <vector>

// Layouts made by hand with a station (#363), for its tests in the Layout, on the Plan and in 3D: a
// railway, one District that reaches to it, a second one beyond it, the Main Street along the front
// of the square, and PlaceStation. Nothing here needs gtest.

namespace StationLayouts {

using CityGrammar::Detail::GridPoint;
using CityGrammar::Detail::Layout;
using CityGrammar::Detail::Path;
using CityGrammar::Detail::Ring;
using CityGrammar::Detail::Rings;
using CityGrammar::Detail::StationPlace;
using CityGrammar::Detail::StationSquare;

/// The width of the Main Street along the front of the square, in metres.
inline constexpr double kStreetWidthM = 24.0;

/// The seed of the trees' draws.
inline constexpr std::uint64_t kSeed = 7;

/// The Era and District Kind of the Districts, which the shipped Rule File has.
inline constexpr const char* kEra = "Gründerzeit";
inline constexpr const char* kDistrictKind = "tenements";

/// A point `eastM` and `northM` metres from the origin, the Centre, on the grid.
inline GridPoint At(double eastM, double northM) {
    return CityGrammar::Detail::ToGrid({.mEastM = eastM, .mNorthM = northM});
}

/// The land within `halfWidthM` of `path`, with mitred corners and flat ends, or none when Clipper2
/// fails.
inline Rings Widened(const Path& path, double halfWidthM) {
    return CityGrammar::Detail::WidenPaths(
               std::span<const Path>(&path, 1), CityGrammar::Detail::MetresToGu(halfWidthM),
               CityGrammar::Detail::OffsetJoin::Mitre, CityGrammar::Detail::PathCap::Butt)
        .value_or(Rings{});
}

/// What a case is made of.
struct Case {
    StationSquare mSquare = StationSquare::Small;
    /// Whether the railway bends, round a circle of about 600 m away from the Centre, rather than
    /// running straight from east to west.
    bool mBent = false;
    /// Whether the railway runs on an embankment, in a middle-sized town, rather than on the
    /// ground, in a village.
    bool mEmbankment = false;
};

inline std::string NameOf(const Case& one) {
    return std::format("{} square, {} railway {}",
                       one.mSquare == StationSquare::Large ? "large" : "small",
                       one.mBent ? "a bent" : "a straight",
                       one.mEmbankment ? "on an embankment" : "on the ground");
}

/// The eight cases: each size of the square, beside a straight and a bent railway, on the ground
/// and on an embankment.
inline std::vector<Case> AllCases() {
    std::vector<Case> cases;
    for (const StationSquare square : {StationSquare::Small, StationSquare::Large}) {
        for (const bool bent : {false, true}) {
            for (const bool embankment : {false, true}) {
                cases.push_back({.mSquare = square, .mBent = bent, .mEmbankment = embankment});
            }
        }
    }
    return cases;
}

/// The railway, 200 m north of the Centre at the origin where it comes nearest, running west, so
/// that the Centre lies on its left. A bent one rises 1 m for every 1200 m² of the square of the
/// distance east or west, a point every 20 m.
inline CityGrammar::Detail::RiverAndRailway RailwayOf(const Case& one) {
    Path points;
    if (one.mBent) {
        for (int step = 100; step >= -100; --step) {
            const double eastM = 20.0 * step;
            points.push_back(At(eastM, 200.0 + (eastM * eastM / 1200.0)));
        }
    } else {
        points = {At(3000.0, 200.0), At(-3000.0, 200.0)};
    }
    CityGrammar::Detail::Line line{.mKind = CityGrammar::Detail::LineKind::Railway,
                                   .mCentreLine = points,
                                   .mLandLine = points,
                                   .mValues = CityGrammar::Detail::RailwayValues(false)};
    line.mWidthM = 2.0 * line.mValues.mHalfLandM;
    line.mLand = Widened(line.mLandLine, line.mValues.mHalfLandM);
    return {.mRailway = std::move(line)};
}

/// A Layout and the station that its railway gets.
struct Made {
    Layout mLayout = {};
    StationPlace mPlace = {};
};

/// The Layout of `one` without its station, and the place of the station: one Phase, the railway,
/// the District from 600 m west to 600 m east and from 300 m south up to the railway's land, a
/// second one beyond the railway up to 900 m north, and the Main Street along the front of the
/// square, as PlaceStation lays it. Nothing when a step fails: Clipper2, PlaceStation or
/// TakeOverLines, or when the land isn't two Districts.
inline std::optional<Made> WithoutStation(const Case& one) {
    using CityGrammar::Detail::BooleanOperation;
    const CityGrammar::Detail::RiverAndRailway lines = RailwayOf(one);
    Made made;
    Layout& layout = made.mLayout;
    layout.mPhases.push_back(
        {.mEra = kEra, .mRank = one.mEmbankment ? "middle_sized_town" : "village"});
    const Ring around{At(-600.0, -300.0), At(600.0, -300.0), At(600.0, 900.0), At(-600.0, 900.0)};
    const std::optional<std::vector<Rings>> pieces = CityGrammar::Detail::BooleanAreas(
        BooleanOperation::Difference, std::span<const Ring>(&around, 1), lines.mRailway->mLand);
    if (!pieces.has_value()) {
        return std::nullopt;
    }
    // The District on the Centre's side first, then the one beyond the railway, so that the Plan
    // shows the railway.
    for (const bool centresSide : {true, false}) {
        for (const Rings& piece : *pieces) {
            if ((CityGrammar::Detail::Locate(piece.front(), GridPoint{}) ==
                 CityGrammar::Detail::RingSide::Inside) == centresSide) {
                layout.mDistricts.push_back(
                    {.mOutline = piece, .mEra = kEra, .mDistrictKind = kDistrictKind});
            }
        }
    }
    if (layout.mDistricts.size() != 2) {
        return std::nullopt;
    }
    const CityGrammar::Result<std::optional<StationPlace>> place =
        CityGrammar::Detail::PlaceStation(
            lines, CityGrammar::Detail::StationInput{
                       .mSeed = kSeed, .mSquare = one.mSquare, .mMainStreetWidthM = kStreetWidthM});
    if (!place.has_value() || !place->has_value()) {
        return std::nullopt;
    }
    made.mPlace = **place;
    layout.mStreets.push_back(
        {.mCentreLine = Path(made.mPlace.mStreet.begin(), made.mPlace.mStreet.end()),
         .mHalfWidthGu = CityGrammar::Detail::MetresToGu(kStreetWidthM / 2.0),
         .mIsMainStreet = true});
    if (!CityGrammar::Detail::TakeOverLines(layout, lines)) {
        return std::nullopt;
    }
    return made;
}

/// The Layout of `one` with its station, or nothing when WithoutStation gives nothing.
inline std::optional<Made> WithStation(const Case& one) {
    std::optional<Made> made = WithoutStation(one);
    if (made.has_value()) {
        CityGrammar::Detail::TakeOverStation(made->mLayout, made->mPlace, one.mSquare, 0, kSeed);
    }
    return made;
}

/// Where the street that AddCrossingStreet adds crosses the railway, in metres east of the Centre,
/// and how wide it is: under the platforms, which reach 70 m to each side of it.
inline constexpr double kCrossingEastM = 45.0;
inline constexpr double kCrossingWideM = 12.0;

/// Adds a street kCrossingWideM wide to `layout` that crosses its railway, straight or bent, from
/// the south to the north at kCrossingEastM, from 120 m to 300 m north of the Centre, as a later
/// Phase might. It is a street, but no Passage.
inline void AddCrossingStreet(Layout& layout) {
    layout.mStreets.push_back(
        {.mCentreLine = {At(kCrossingEastM, 120.0), At(kCrossingEastM, 300.0)},
         .mHalfWidthGu = CityGrammar::Detail::MetresToGu(kCrossingWideM / 2.0)});
}

/// Where the river that AddCrossingRiver adds crosses the railway, in metres east of the Centre,
/// and how wide its water is: under the platforms, with its slopes.
inline constexpr double kRiverEastM = -45.0;
inline constexpr double kRiverWideM = 16.0;

/// Gives `layout` a river kRiverWideM wide that crosses its railway from the south to the north at
/// kRiverEastM, with the land that one of that width has outside a Borough.
inline void AddCrossingRiver(Layout& layout) {
    const double halfLandM = CityGrammar::Detail::RiverValues(false, kRiverWideM).mHalfLandM;
    Path line{At(kRiverEastM, -1000.0), At(kRiverEastM, 1000.0)};
    Rings water = Widened(line, kRiverWideM / 2.0);
    Rings land = Widened(line, halfLandM);
    layout.mRiver = {.mCentreLine = std::move(line),
                     .mWaterWidthGu = CityGrammar::Detail::MetresToGu(kRiverWideM),
                     .mWater = std::move(water),
                     .mLand = std::move(land)};
}

} // namespace StationLayouts
