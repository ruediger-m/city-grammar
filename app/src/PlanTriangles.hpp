#pragma once

#include <CityGrammar/Colour.hpp>
#include <CityGrammar/Plan.hpp>

#include <atomic>
#include <cstdint>
#include <vector>

// A Plan as triangles, because Godot draws nothing else. It knows nothing about Godot.

namespace CityGrammar::App {

/// A corner of a triangle of a Plan.
struct PlanCorner {
    /// Metres east and north of the Settlement's origin. On a stroke, its place on the line itself.
    float mEast = 0.0F;
    float mNorth = 0.0F;
    /// From there to the edge of the stroke, in metres: as long as half the stroke's width at every
    /// corner of a stroke, and 0 on an area. Whoever draws a stroke adds it, and can keep a thin
    /// one from breaking up by making it longer.
    float mToEdgeEast = 0.0F;
    float mToEdgeNorth = 0.0F;
    /// The colour of the shape, with its opacity as alpha.
    Rgba8 mColour = {};
};

/// The triangles of a run of a Plan's shapes, in drawing order: three corners for each.
using PlanTriangles = std::vector<PlanCorner>;

/// The shapes of `plan` as triangles, in lists that are drawn one after another. A list ends with
/// the first shape that brings it to `cornersPerList`, so that a host can hand them over one by
/// one.
///
/// An area is filled as ShapeKind::Area says: a point is inside when a ray from it crosses the
/// rings an odd number of times. It is cut into trapezoids between the heights of its points, so
/// rings that cross by a rounding error do no harm. A stroke has round ends and joins, as polygons
/// that are at most 5 cm off. Its triangles lie over each other at its joins and where it crosses
/// itself. Below an opacity of 1 it is a little darker there.
///
/// When the flag `stop` is set, from any thread, it returns soon with what it has so far.
[[nodiscard]] std::vector<PlanTriangles>
TrianglesOfPlan(const Plan& plan, std::size_t cornersPerList, const std::atomic<bool>& stop);

} // namespace CityGrammar::App
