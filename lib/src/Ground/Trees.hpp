#pragma once

#include "Ground/GroundMesh.hpp"

#include <cstdint>

// The two tree models: each a crown and a trunk, made by turning a line round the middle.

namespace CityGrammar::Detail {

/// The models a tree can have.
enum class TreeModel : std::uint8_t {
    /// A tall crown of 8 sides, widest at 1.35 m, with its tip at 2.72 m.
    Light,
    /// A rounder crown of 8 sides, widest at 1.2 m, with its tip at 2.15 m.
    Dark,
};

/// One tree model in two pieces, so that each can have its own colour.
struct TreeMesh {
    /// Closed: every side of a triangle is the side of exactly one other triangle, the other way
    /// round.
    GroundMesh mCrown;
    /// Open at both ends: one is in the ground and the other in the crown.
    GroundMesh mTrunk;
};

/// The mesh of a tree model for a crown radius of about 1 m, standing on the ground at its zero
/// point. Whoever places a tree scales it by its crown radius.
///
/// Each piece turns a line round the middle: at each step a regular polygon, its first corner to
/// the east, joined to the next step's. Every flat face has its own points and one normal, which
/// points outwards, so the tree looks cut, not round. A face with four corners is two triangles.
/// The trunk of both models has 6 sides, 0.13 m from the middle to a corner at 0.5 m below the
/// ground and 0.09 m at 0.9 m above it.
[[nodiscard]] TreeMesh MakeTreeMesh(TreeModel model);

} // namespace CityGrammar::Detail
