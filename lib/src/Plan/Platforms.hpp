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

/// The colour of a platform on an embankment, and on the ground, in the style PlanStyle::Coloured.
inline constexpr Rgb8 kPlatformOnEmbankment = HexColour(0xe9e2d2);
inline constexpr Rgb8 kPlatformOnGround = HexColour(0xefe9dc);

/// The colour of the platforms of a railway that looks as `look` says.
[[nodiscard]] constexpr Rgb8 PlatformColourOf(const LinesLook& look) noexcept {
    return look.mEmbankment ? kPlatformOnEmbankment : kPlatformOnGround;
}

/// The platforms of the station of `layout`, one on each side of the tracks, each an area of one
/// outer ring in canonical form, in the order of BooleanAreas. They follow PlatformStretch of the
/// railway's centre line and the middle of the station's place (Station::mMiddle), so they bend
/// where the line does, and lie where the platforms in 3D do (Objects/Platforms.hpp): each is that
/// stretch widened to kPlatformToM less the stretch widened to kPlatformFromM, with mitred corners
/// and flat ends. Empty without a station or a railway, and std::nullopt when Clipper2 fails, which
/// on the grid is our bug. Precondition: the railway's centre line has at least two points, none
/// twice in a row, and the platforms lie within the grid limit.
[[nodiscard]] std::optional<std::vector<Rings>> PlatformsOf(const Layout& layout) noexcept;

} // namespace CityGrammar::Detail
