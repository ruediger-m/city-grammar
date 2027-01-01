#pragma once

#include "Facades/Facade.hpp"
#include "Geometry/Grid.hpp"

#include <span>

// The two platforms of a station as a mesh, one on each side of the two tracks of the railway,
// along its centre line. Nothing calls this yet: the 3D buildings will, for the station of a
// Settlement.

namespace CityGrammar::Detail {

/// How long each platform is, measured along the centre line of the railway, in metres.
inline constexpr double kPlatformLongM = 140.0;
/// How far from the centre line of the railway a platform begins and ends, in metres: its edge
/// stays 1.08 m beside the outer rail of a track, which ends kTracksApartM / 2 + kRailsApartM / 2
/// + kRailWideM / 2 = 3.02 m from it, and it is 3.5 m wide.
inline constexpr double kPlatformFromM = 4.1;
inline constexpr double kPlatformToM = 7.6;
/// How high a platform's top lies above what it stands on, in metres.
inline constexpr double kPlatformHighM = 0.8;

/// The stretch of the railway's centre line `centreLine` that the platforms of a station follow, on
/// the grid. It is kPlatformLongM long, and its middle lies at the point of the line nearest to
/// `nearest`, the first of equally near ones, but it reaches no further than an end of the line:
/// there it is shorter. Its ends are those of the stretch, and between them lie the points of the
/// line that are more than kShortEdgeM from both, so that the ends of the platforms stay at right
/// angles to the line. Worked out in metres from the first point of the line, with only + - * /
/// and sqrt, and rounded to the grid. Precondition: `centreLine` has at least two points, not all
/// the same.
[[nodiscard]] Path PlatformStretch(std::span<const GridPoint> centreLine, const GridPoint& nearest);

/// The two platforms of a station on the railway whose centre line is `centreLine`, in `concrete`,
/// as one mesh with positions in metres from `zero`, the platform on the left of the line, as seen
/// along it, before the one on its right.
///
/// Each reaches from kPlatformFromM to kPlatformToM beside the centre line, as LineBeside gives
/// the lines at those distances, and has straight ends at right angles to it. Its top lies
/// kPlatformHighM above `baseM`, the height it stands on: 0 on the ground, or kEmbankmentHighM on
/// an embankment. It is closed but at its bottom, at `baseM`, which nothing closes.
///
/// Each follows PlatformStretch of `centreLine` and `nearest`.
///
/// Preconditions: `centreLine` has at least two points, not all the same, and every point of it
/// and of the platforms lies within kBuildingReachGu of `zero`, east and north.
[[nodiscard]] FacadeMesh MakePlatforms(std::span<const GridPoint> centreLine,
                                       const GridPoint& nearest, double baseM,
                                       const GridPoint& zero);

} // namespace CityGrammar::Detail
