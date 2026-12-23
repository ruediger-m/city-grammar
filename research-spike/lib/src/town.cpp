#include "spike/town.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <random>
#include <utility>

namespace spike {
namespace {

Vec3 sub(Vec3 a, Vec3 b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
Vec3 cross(Vec3 a, Vec3 b) {
    return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
}
float dot(Vec3 a, Vec3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }

void triangle(TriangleMesh& mesh, Vec3 a, Vec3 b, Vec3 c, Vec3 normal, Vec3 colour) {
    if (dot(cross(sub(b, a), sub(c, a)), normal) > 0) std::swap(b, c);
    for (Vec3 p : {a, b, c}) {
        mesh.positions.push_back(p);
        mesh.normals.push_back(normal);
        mesh.colours.push_back(colour);
    }
}

void quad(TriangleMesh& mesh, Vec3 a, Vec3 b, Vec3 c, Vec3 d, Vec3 normal, Vec3 colour) {
    triangle(mesh, a, b, c, normal, colour);
    triangle(mesh, a, c, d, normal, colour);
}

// One long side of the house: the wall, its windows and the roof slope above it.
void long_side(TriangleMesh& mesh, const House& h, float side) {
    const float hw = h.width / 2, z = h.z + side * h.depth / 2;
    const Vec3 out{0, 0, side};
    quad(mesh, {h.x - hw, 0, z}, {h.x + hw, 0, z}, {h.x + hw, h.eaves, z}, {h.x - hw, h.eaves, z}, out, h.wall);

    const Vec3 glass{0.16f, 0.20f, 0.26f};
    const int columns = static_cast<int>(h.width / 2.4f);
    const float pitch = h.width / static_cast<float>(columns), front = z + side * 0.03f;
    for (float floor = 0.9f; floor + 1.4f < h.eaves; floor += 3.0f) {
        for (int column = 0; column < columns; ++column) {
            const float x = h.x - hw + pitch * (static_cast<float>(column) + 0.5f);
            quad(mesh, {x - 0.5f, floor, front}, {x + 0.5f, floor, front}, {x + 0.5f, floor + 1.4f, front},
                 {x - 0.5f, floor + 1.4f, front}, out, glass);
        }
    }

    const float rise = h.ridge - h.eaves, run = h.depth / 2, slope = std::sqrt(rise * rise + run * run);
    quad(mesh, {h.x - hw, h.eaves, z}, {h.x + hw, h.eaves, z}, {h.x + hw, h.ridge, h.z}, {h.x - hw, h.ridge, h.z},
         {0, run / slope, side * rise / slope}, h.roof);
}

void gable_end(TriangleMesh& mesh, const House& h, float side) {
    const float x = h.x + side * h.width / 2, hd = h.depth / 2;
    const Vec3 out{side, 0, 0};
    quad(mesh, {x, 0, h.z - hd}, {x, 0, h.z + hd}, {x, h.eaves, h.z + hd}, {x, h.eaves, h.z - hd}, out, h.wall);
    triangle(mesh, {x, h.eaves, h.z - hd}, {x, h.eaves, h.z + hd}, {x, h.ridge, h.z}, out, h.wall);
}

}  // namespace

std::vector<House> make_houses(int count, std::uint32_t seed) {
    std::mt19937 engine(seed);
    // Scaled by hand: the standard distributions may differ between compilers.
    const auto random = [&](float low, float high) {
        return low + (high - low) * static_cast<float>(engine() >> 8) / 16777216.0f;
    };
    const Vec3 walls[] = {{0.93f, 0.88f, 0.76f}, {0.86f, 0.72f, 0.52f}, {0.80f, 0.84f, 0.80f}, {0.90f, 0.80f, 0.74f}};
    const Vec3 roofs[] = {{0.64f, 0.26f, 0.18f}, {0.52f, 0.22f, 0.17f}, {0.30f, 0.31f, 0.34f}};

    const int columns = std::max(1, static_cast<int>(std::ceil(std::sqrt(static_cast<float>(count)))));
    std::vector<House> houses;
    houses.reserve(static_cast<std::size_t>(std::max(0, count)));
    for (int i = 0; i < count; ++i) {
        const int column = i % columns, row = i / columns;
        House h;
        h.width = random(9, 13);
        h.depth = random(8, 11);
        h.eaves = 3.0f * std::floor(random(2, 5)) + 0.6f;
        h.ridge = h.eaves + h.depth * random(0.40f, 0.55f);
        h.x = static_cast<float>(column) * 15.0f + static_cast<float>(column / 6) * 10.0f + random(-0.5f, 0.5f);
        h.z = static_cast<float>(row) * 18.0f + static_cast<float>(row / 2) * 10.0f + random(-0.5f, 0.5f);
        h.wall = walls[engine() % 4];
        h.roof = roofs[engine() % 3];
        houses.push_back(h);
    }
    return houses;
}

TriangleMesh make_mesh(const std::vector<House>& houses) {
    TriangleMesh mesh;
    for (const House& h : houses) {
        for (float side : {-1.0f, 1.0f}) {
            long_side(mesh, h, side);
            gable_end(mesh, h, side);
        }
    }
    return mesh;
}

std::uint64_t checksum(const TriangleMesh& mesh) {
    std::uint64_t hash = 1469598103934665603ull;
    for (const Vec3& p : mesh.positions) {
        for (float value : {p.x, p.y, p.z}) {
            std::uint32_t bits;
            std::memcpy(&bits, &value, sizeof bits);
            hash = (hash ^ bits) * 1099511628211ull;
        }
    }
    return hash;
}

}  // namespace spike
