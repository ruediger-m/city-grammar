#pragma once

#include "Geometry/Bounds.hpp"
#include "Geometry/Grid.hpp"
#include "Layout/Layout.hpp"
#include "Layout/Surroundings.hpp"
#include "Plan/DrawLayout.hpp"
#include "Plan/PlanBuilder.hpp"

#include <CityGrammar/Colour.hpp>
#include <CityGrammar/Plan.hpp>

#include <atomic>
#include <optional>
#include <vector>

// How a Plan draws the Surroundings of a Borough: pale, and paler the further they lie from its
// Districts. It is a part of section 4 of the spec for river, railway and Borough (#94), pulled
// forward.

namespace CityGrammar::Detail {

/// The colours of the Surroundings on a Plan.
struct SurroundingsColours {
    /// The paper of the style PlanStyle::Coloured with Surroundings, instead of the fields: a
    /// Borough has no fields around it.
    Rgb8 mPaper = {};
    Rgb8 mLand = {};
    Rgb8 mStreetLand = {};
    /// A Block that is built on.
    Rgb8 mBlock = {};
    /// A Block that is open land.
    Rgb8 mOpenLand = {};
    Rgb8 mBuilding = {};
};

/// The colours of the Surroundings, from the spec for river, railway and Borough.
inline constexpr SurroundingsColours kSurroundingsColours{
    .mPaper = HexColour(0xe4e2da),
    .mLand = HexColour(0xf1efe9),
    .mStreetLand = HexColour(0xffffff),
    .mBlock = HexColour(0xdcd8cf),
    .mOpenLand = HexColour(0xdfe3d2),
    .mBuilding = HexColour(0xbdb6aa),
};

/// The opacity of the land of the Surroundings.
inline constexpr double kSurroundingsLandOpacity = 0.75;

/// One area that a Plan shows of the Surroundings, with its opacity, the strength of its place.
struct PaleArea {
    Rings mArea = {};
    double mOpacity = 1.0;
};

/// What a Plan shows of the Surroundings of a Layout.
struct SurroundingsOnPlan {
    /// Their land, as they keep it.
    Rings mLand = {};
    /// The land of their streets (SurroundingsStreetLand) cut at every kStreetBandM of distance
    /// from the Districts, each piece with the strength in its middle, without those whose strength
    /// is 0.
    std::vector<PaleArea> mStreetLand = {};
    /// Their Blocks, each with its strength, without those whose strength is 0.
    std::vector<PaleArea> mBlocks = {};
    /// Whether each of mBlocks is open land.
    std::vector<bool> mOpenLand = {};
    /// Their buildings, each with its strength, without those whose strength is 0.
    std::vector<PaleArea> mBuildings = {};
    /// The rectangle round every Block and building with a strength above 0, which the Plan's area
    /// holds, or none.
    std::optional<Bounds> mDrawn = std::nullopt;
};

/// What a Plan shows of `surroundings` around `layout`. std::nullopt when Clipper2 fails, which is
/// our bug. When the host sets the flag `stop`, it returns soon with what it has, which is
/// incomplete; the caller tells that from the flag.
[[nodiscard]] std::optional<SurroundingsOnPlan>
SurroundingsOnPlanOf(const Layout& layout, const Surroundings& surroundings,
                     const std::atomic<bool>* stop = nullptr);

/// Adds the shapes of `shown` to `plan` through `builder`, in the layer `surroundings`, in this
/// order: the land in kSurroundingsColours.mLand with kSurroundingsLandOpacity, each piece of the
/// land of the streets, each Block, in mBlock or mOpenLand, and each building, each with its own
/// opacity. Precondition: `builder` adds to `plan`.
void AddSurroundings(PlanBuilder& builder, Plan& plan, const SurroundingsOnPlan& shown);

} // namespace CityGrammar::Detail
