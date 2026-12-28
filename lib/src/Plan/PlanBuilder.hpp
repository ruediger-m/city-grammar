#pragma once

#include "Geometry/Grid.hpp"

#include <CityGrammar/Colour.hpp>
#include <CityGrammar/Plan.hpp>

#include <cstdint>
#include <span>

namespace CityGrammar::Detail {

/// Builds a Plan shape by shape: each shape starts with BeginShape, or is all of AddArea, and the
/// lines added after it belong to it. It keeps the runs of Plan::mShapes, Plan::mLines and
/// Plan::mPoints in step, and leaves the Plan's area and paper alone.
class PlanBuilder final {
public:
    /// A builder that adds to the end of `plan`, which must outlive it.
    explicit PlanBuilder(Plan& plan) noexcept : mPlan(plan) {}

    /// Starts a shape in `layer`, of `kind`, in `colour` and, for a stroke, `widthM` metres wide.
    void BeginShape(PlanLayer layer, ShapeKind kind, Rgb8 colour, double widthM);

    /// Adds a ring to the current shape, its first point repeated at its end for a stroke.
    /// Precondition: a shape has begun.
    void AddRing(std::span<const GridPoint> ring);

    /// Adds a line to the current shape, its first point repeated at its end when `close`.
    /// Precondition: a shape has begun.
    void AddLine(std::span<const GridPoint> line, bool close);

    /// Adds a line of points in metres to the current shape, as it is. Precondition: a shape has
    /// begun.
    void AddLine(std::span<const Point> line);

    /// Adds an area of rings as one shape in `layer`, in `colour`.
    void AddArea(PlanLayer layer, Rgb8 colour, std::span<const Ring> rings);

private:
    /// Ends the line whose points start at `firstPoint`, as a line of the current shape.
    void EndLine(std::uint32_t firstPoint);

    Plan& mPlan;
};

} // namespace CityGrammar::Detail
