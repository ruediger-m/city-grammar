#pragma once

#include "Facades/Facade.hpp"
#include "Facades/FaceMesh.hpp"
#include "Geometry/Grid.hpp"

#include <span>
#include <vector>

// The two platforms of a station, one on each side of the two tracks of the railway, along its
// centre line, and the top of the embankment that widens along them. The railway of a Layout with a
// station has both (MakeLinesObjects in Objects/LinesObjects.hpp).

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

/// How wide the top of an embankment is along the platforms, in metres: 1 m more than them on each
/// side, 17.2 m, in place of kEmbankmentTopWideM.
inline constexpr double kTopAtPlatformsWideM = 2.0 * (kPlatformToM + 1.0);
/// Over how much of the railway beyond each end of the platforms the top of an embankment gets
/// narrower again, in metres, measured along its centre line.
inline constexpr double kTopNarrowsM = 10.0;

/// The stretch of the railway's centre line `centreLine` that the platforms of a station follow, on
/// the grid. It is kPlatformLongM long, and its middle lies at the point of the line nearest to
/// `nearest`, the first of equally near ones, but it reaches no further than an end of the line:
/// there it is shorter. Its ends are those of the stretch, and between them lie the points of the
/// line that are more than kShortEdgeM from both, so that the ends of the platforms stay at right
/// angles to the line. Worked out in metres from the first point of the line, with only + - * /
/// and sqrt, and rounded to the grid. Precondition: `centreLine` has at least two points, not all
/// the same.
[[nodiscard]] Path PlatformStretch(std::span<const GridPoint> centreLine, const GridPoint& nearest);

/// The land that the platforms of PlatformFaces keep to.
struct PlatformLand {
    /// Where they may lie, such as within the fields: outer rings and holes. Empty for everywhere.
    std::span<const Ring> mWithin = {};
    /// Where they don't, such as the land of streets: outer rings and holes.
    std::span<const Ring> mWithout = {};
};

/// The faces of the two platforms of a station on the railway whose centre line is `centreLine`,
/// in `concrete`, with positions in metres from `zero`: x to the east, y up and z to the south.
///
/// Each follows PlatformStretch of `centreLine` and `nearest`, reaches from kPlatformFromM to
/// kPlatformToM beside the centre line, as LineBeside gives the lines at those distances, and has
/// straight ends at right angles to it. Its top lies kPlatformHighM above `baseM`, the height it
/// stands on: 0 on the ground, or kEmbankmentHighM on an embankment. It is a sheet of strips
/// (StripBuilder), cut along the rings of `land` (CutAlong), of which only the triangles in
/// PlatformLand::mWithin and not in mWithout are kept, the one on the left of the line, as seen
/// along it, before the one on its right. Where it ends, at its ends and where it is cut, upright
/// walls close it down to `baseM`. So it is closed but at its bottom, which nothing closes.
///
/// Preconditions: `centreLine` has at least two points, not all the same, and every point beside
/// it lies within the grid limit.
[[nodiscard]] std::vector<MeshFace> PlatformFaces(std::span<const GridPoint> centreLine,
                                                  const GridPoint& nearest, double baseM,
                                                  const GridPoint& zero, const PlatformLand& land);

/// PlatformFaces of the whole platforms, with nothing left out, as one mesh (MeshOf).
[[nodiscard]] FacadeMesh MakePlatforms(std::span<const GridPoint> centreLine,
                                       const GridPoint& nearest, double baseM,
                                       const GridPoint& zero);

/// The top of an embankment: the line along its middle and its two edges, one point of each edge
/// for each point of the line.
struct EmbankmentTop {
    Path mLine = {};
    Path mLeft = {};
    Path mRight = {};
};

/// The top of the embankment of the railway whose centre line is `centreLine`.
///
/// Without `nearest`, where no station is, it is the centre line itself, with the lines
/// kEmbankmentTopWideM / 2 on its left and right as LineBeside gives them.
///
/// With the middle of the station's place as `nearest`, it is kTopAtPlatformsWideM wide along
/// PlatformStretch of `centreLine` and `nearest`, and gets narrower at an even rate over the
/// kTopNarrowsM beyond each end of it, as far as the line reaches. Its line is the centre line
/// with a point added, on the grid, where each of these four pieces begins or ends, unless a point
/// of the line lies within kShortEdgeM of it already. Each point of an edge lies between the
/// points of the lines at both widths beside that point, by the share of the widening there,
/// rounded to the grid, and is the point of one of those lines where the top is as wide as it.
///
/// Worked out in metres from the first point of the line, with only + - * / and sqrt. Precondition:
/// `centreLine` has at least two points, not all the same, and every point beside it lies within
/// the grid limit.
[[nodiscard]] EmbankmentTop EmbankmentTopOf(std::span<const GridPoint> centreLine,
                                            const GridPoint* nearest);

} // namespace CityGrammar::Detail
