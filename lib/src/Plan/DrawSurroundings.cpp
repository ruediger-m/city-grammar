#include "Plan/DrawSurroundings.hpp"

#include "Basics/Stop.hpp"
#include "Geometry/Grid.hpp"
#include "Layout/Layout.hpp"
#include "Layout/Surroundings.hpp"
#include "Objects/GroundObjects.hpp"
#include "Plan/PlanBuilder.hpp"

#include <CityGrammar/Colour.hpp>
#include <CityGrammar/Plan.hpp>

#include <atomic>
#include <cmath>
#include <cstddef>
#include <optional>
#include <span>
#include <utility>
#include <vector>

namespace CityGrammar::Detail {

namespace {

// The fields in 3D reach as far as the Plan's area does.
static_assert(kFieldsBeyondSurroundingsM == kLayoutMarginM);

// The distances at which the land of the streets is cut, every kStreetBandM, up to the first cut
// whose piece has the strength 0 in its middle.
std::vector<double> StreetCutsM() {
    std::vector<double> cutsM;
    for (int band = 1; StrengthAt((band - 0.5) * kStreetBandM) > 0.0; ++band) {
        cutsM.push_back(band * kStreetBandM);
    }
    return cutsM;
}

// Adds `area` as one shape in the layer of the Surroundings, in `colour` with `opacity`.
void AddPale(PlanBuilder& builder, Plan& plan, Rgb8 colour, const Rings& area, double opacity) {
    if (area.empty()) {
        return;
    }
    builder.AddArea(PlanLayer::Surroundings, colour, area);
    plan.mShapes.back().mOpacity = opacity;
}

} // namespace

std::optional<SurroundingsOnPlan> SurroundingsOnPlanOf(const Layout& layout,
                                                       const Surroundings& surroundings,
                                                       const std::atomic<bool>* stop) {
    SurroundingsOnPlan shown{.mLand = surroundings.mLand};
    const std::vector<double> blockStrengths = StrengthsOfBlocks(layout, surroundings);
    const std::vector<double> buildingStrengths = StrengthsOfBuildings(layout, surroundings);
    shown.mDrawn = DrawnBoundsOf(surroundings, blockStrengths, buildingStrengths);
    if (IsStopped(stop)) {
        return shown;
    }

    const std::optional<Rings> streetLand = SurroundingsStreetLand(layout, surroundings);
    if (!streetLand.has_value()) {
        return std::nullopt;
    }
    const std::vector<double> cutsM = StreetCutsM();
    const std::optional<std::vector<DistancePiece>> pieces =
        CutByDistance(layout, *streetLand, cutsM, stop);
    if (!pieces.has_value()) {
        return std::nullopt;
    }
    for (const DistancePiece& piece : *pieces) {
        shown.mStreetLand.push_back(
            {.mArea = piece.mLand, .mOpacity = StrengthAt((piece.mFromM + piece.mToM) / 2.0)});
    }

    for (std::size_t i = 0; i < surroundings.mBlocks.size(); ++i) {
        if (blockStrengths[i] > 0.0) {
            shown.mBlocks.push_back(
                {.mArea = surroundings.mBlocks[i].mArea, .mOpacity = blockStrengths[i]});
            shown.mOpenLand.push_back(surroundings.mBlocks[i].mOpenLand);
        }
    }
    for (std::size_t i = 0; i < surroundings.mBuildings.size(); ++i) {
        if (buildingStrengths[i] > 0.0) {
            shown.mBuildings.push_back(
                {.mArea = {surroundings.mBuildings[i].mOutline}, .mOpacity = buildingStrengths[i]});
        }
    }
    return shown;
}

void AddSurroundings(PlanBuilder& builder, Plan& plan, const SurroundingsOnPlan& shown) {
    const SurroundingsColours& colours = kSurroundingsColours;
    AddPale(builder, plan, colours.mLand, shown.mLand, kSurroundingsLandOpacity);
    for (const PaleArea& piece : shown.mStreetLand) {
        AddPale(builder, plan, colours.mStreetLand, piece.mArea, piece.mOpacity);
    }
    for (std::size_t i = 0; i < shown.mBlocks.size(); ++i) {
        AddPale(builder, plan, shown.mOpenLand[i] ? colours.mOpenLand : colours.mBlock,
                shown.mBlocks[i].mArea, shown.mBlocks[i].mOpacity);
    }
    for (const PaleArea& building : shown.mBuildings) {
        AddPale(builder, plan, colours.mBuilding, building.mArea, building.mOpacity);
    }
}

} // namespace CityGrammar::Detail
