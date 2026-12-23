#pragma once

#include <cstdint>
#include <vector>

// Placeholder houses, enough to give the renderer something to draw.
// This library knows nothing about Godot.
namespace spike {

struct Vec3 {
    float x = 0, y = 0, z = 0;
};

struct House {
    float x = 0, z = 0;           // centre of the footprint
    float width = 0, depth = 0;   // metres
    float eaves = 0, ridge = 0;   // heights in metres
    Vec3 wall, roof;              // colours, 0 to 1
};

// Triangles in Godot's winding: clockwise when seen from the front.
struct TriangleMesh {
    std::vector<Vec3> positions, normals, colours;
};

std::vector<House> make_houses(int count, std::uint32_t seed);
TriangleMesh make_mesh(const std::vector<House>& houses);
std::uint64_t checksum(const TriangleMesh& mesh);

}  // namespace spike
