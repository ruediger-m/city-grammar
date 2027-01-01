#pragma once

#include "Geometry/Grid.hpp"
#include "Layout/Layout.hpp"
#include "Layout/Passages.hpp"
#include "Plan/DrawLayout.hpp"

#include <CityGrammar/Colour.hpp>

#include <optional>
#include <vector>

// The two platforms of the station, as a Plan shows them beside the tracks. The Layout doesn't keep
// them: they follow from its railway and the middle of the station's place.

namespace CityGrammar::Detail {

/// Each platform is kPlatformLengthM long along the railway, with its middle at the station, and
/// kPlatformWidthM wide, with its middle kPlatformFromCentreM from the railway's centre line, in
/// metres.
inline constexpr double kPlatformLengthM = 140.0;
inline constexpr double kPlatformWidthM = 3.5;
inline constexpr double kPlatformFromCentreM = 5.8;

/// The colour of a platform on an embankment, and on the ground, in the style PlanStyle::Coloured.
inline constexpr Rgb8 kPlatformOnEmbankment = HexColour(0xe9e2d2);
inline constexpr Rgb8 kPlatformOnGround = HexColour(0xefe9dc);

/// The colour of the platforms of a railway that looks as `look` says.
[[nodiscard]] constexpr Rgb8 PlatformColourOf(const LinesLook& look) noexcept {
    return look.mEmbankment ? kPlatformOnEmbankment : kPlatformOnGround;
}

/// The platforms of the station of `layout`, one on each side of the tracks, each an area of one
/// outer ring in canonical form, in the order of BooleanAreas. The stretch of the railway's centre
/// line that they follow has its middle at the point of the centre line nearest the middle of the
/// station's place (Station::mMiddle), the first of them when two are as near, and reaches
/// kPlatformLengthM / 2 along the line on both sides, or to its end; so they bend where the line
/// does. It is worked out in metres, with only + - * / and sqrt, and rounded to the grid; the
/// platforms are the stretch widened to kPlatformFromCentreM + kPlatformWidthM / 2 less the stretch
/// widened to kPlatformFromCentreM - kPlatformWidthM / 2, with mitred corners and flat ends. Empty
/// without a station or a railway, and std::nullopt when Clipper2 fails, which on the grid is our
/// bug. Precondition: the railway's centre line has at least two points, none twice in a row, and
/// the platforms lie within the grid limit.
[[nodiscard]] std::optional<std::vector<Rings>> PlatformsOf(const Layout& layout) noexcept;

} // namespace CityGrammar::Detail
