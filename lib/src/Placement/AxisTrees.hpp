#pragma once

#include "Geometry/Grid.hpp"
#include "Layout/Layout.hpp"

#include <CityGrammar/Log.hpp>

#include <array>
#include <cstdint>
#include <vector>

// The trees of the green axis of a Contemporary District (#369): four rows along it, as the
// prototype plants them. Every random value comes from
// Hash(seed, StreamId::Trees, TreeSite::GreenAxis, street, tree, TreeRoll) (ADR 0001).

namespace CityGrammar::Detail {

/// How far the rows of trees of a green axis stand from its centre line, in metres, to its left
/// (above 0) and its right (below 0), in the order in which each place of a row is numbered.
inline constexpr std::array<double, 4> kAxisTreeRowsM = {-15.0, -7.0, 7.0, 15.0};

/// How far along the centre line of a green axis its first trees stand, and how far apart the
/// trees of a row are, in metres.
inline constexpr double kAxisTreeFirstM = 8.0;
inline constexpr double kAxisTreeStepM = 10.0;

/// How far a tree of a green axis keeps from every Footprint, in metres.
inline constexpr double kAxisTreeFromBuildingM = 1.0;

/// The places where the trees of a green axis with the centre line `centreLine` are tried: at
/// kAxisTreeFirstM along it, and every kAxisTreeStepM on, measured along the centre line, for each
/// of kAxisTreeRowsM to the side of the segment that holds that distance, the points of a segment
/// before those of the next. For the distance k along it and the row r, the place has the number
/// 4 k + r, which keys its draws. A line shorter than kAxisTreeFirstM has none. Precondition: the
/// line has at least two points, none twice in a row.
[[nodiscard]] std::vector<GridPoint> AxisTreePlaces(const Path& centreLine);

/// Plants the trees of each green axis of `layout` (Street::mIsGreenAxis) that stand in District
/// `district`, with every random value from `seed`, and adds them at the end of Layout::mTrees
/// (ADR 0005), street by street, in the order of AxisTreePlaces. A tree stands at a place of
/// AxisTreePlaces only where it lies inside the District, on none of its edges, and not on the land
/// of any other street or on the Corner land, nor on their edges, nor within
/// kAxisTreeFromBuildingM of a Footprint, nor near the water (TreeObstacles), all decided exactly.
/// Its crown radius and its model are drawn as for every tree (TreePlanter::Plant). When Clipper2
/// fails to work out the land of the other streets, which on the grid is our bug, the axis gets no
/// tree, and `logSink` gets an error. Precondition: `district` indexes a District of `layout`.
void PlantAxisTrees(Layout& layout, std::uint32_t district, std::uint64_t seed, LogSink* logSink);

} // namespace CityGrammar::Detail
