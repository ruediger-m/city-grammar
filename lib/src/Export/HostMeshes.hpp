#pragma once

#include "Basics/WordHash.hpp"
#include "Facades/Facade.hpp"

#include <CityGrammar/Buildings.hpp>
#include <CityGrammar/Mesh.hpp>

#include <array>
#include <cstdint>
#include <span>
#include <vector>

// What the meshes that a host gets share, the Parts of buildings of MakeBuildings and the Parts of
// the ground of MakeGround: their colours, and the hash that tells whether they changed.

namespace CityGrammar::Detail {

/// Every colour of the library, in the order of Colours(), as BuildingsOfSettlement::mColours and
/// GroundOfSettlement::mColours name them.
[[nodiscard]] std::vector<MeshColour> MeshColours();

/// The runs of colour `parts` of a FacadeMesh, for a host, in their order.
[[nodiscard]] std::vector<ColourTriangles> ColourRunsOf(std::span<const FacadePart> parts);

/// Mixes every byte of a mesh into `hash`: its points, its triangles and its runs of colour, each
/// list after its length, so that no two meshes that differ give the same words.
void AddMesh(WordHash& hash, std::span<const MeshPoint> points,
             std::span<const std::array<std::uint32_t, 3>> triangles,
             std::span<const ColourTriangles> colours) noexcept;

} // namespace CityGrammar::Detail
