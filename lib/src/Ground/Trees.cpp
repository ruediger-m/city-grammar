#include "Ground/Trees.hpp"

#include <array>
#include <cmath>
#include <cstddef>
#include <span>

namespace CityGrammar::Detail {

namespace {

// One step of a turned line: the distance from the middle to a corner, and the height, in metres.
struct Step {
    double mRadiusM = 0.0;
    double mUpM = 0.0;
};

// A direction on the ground, of unit length.
struct Direction {
    double mEast = 0.0;
    double mNorth = 0.0;
};

// The corners of the polygons, counter-clockwise from the east as seen from above, from a fixed
// table: no sine or cosine, whose results differ between systems (ADR 0001).
constexpr double kHalfRootTwo = 0.70710678118654752440;
constexpr double kHalfRootThree = 0.86602540378443864676;
constexpr std::array<Direction, 8> kEightCorners{{{1.0, 0.0},
                                                  {kHalfRootTwo, kHalfRootTwo},
                                                  {0.0, 1.0},
                                                  {-kHalfRootTwo, kHalfRootTwo},
                                                  {-1.0, 0.0},
                                                  {-kHalfRootTwo, -kHalfRootTwo},
                                                  {0.0, -1.0},
                                                  {kHalfRootTwo, -kHalfRootTwo}}};
constexpr std::array<Direction, 6> kSixCorners{{{1.0, 0.0},
                                                {0.5, kHalfRootThree},
                                                {-0.5, kHalfRootThree},
                                                {-1.0, 0.0},
                                                {-0.5, -kHalfRootThree},
                                                {0.5, -kHalfRootThree}}};

constexpr std::array<Step, 6> kLightCrown{
    {{0.0, 0.62}, {0.6, 0.8}, {0.98, 1.35}, {0.9, 2.0}, {0.5, 2.5}, {0.0, 2.72}}};
constexpr std::array<Step, 5> kDarkCrown{
    {{0.0, 0.55}, {0.7, 0.75}, {1.0, 1.2}, {0.75, 1.75}, {0.0, 2.15}}};
constexpr std::array<Step, 2> kTrunk{{{0.13, -0.5}, {0.09, 0.9}}};

using Vector = std::array<double, 3>;

// A corner of a polygon as a position: x to the east, y up, z to the south.
Vector CornerAt(const Step& step, const Direction& direction) {
    return {step.mRadiusM * direction.mEast, step.mUpM, -step.mRadiusM * direction.mNorth};
}

Vector Minus(const Vector& a, const Vector& b) {
    return {a[0] - b[0], a[1] - b[1], a[2] - b[2]};
}

Vector CrossOf(const Vector& a, const Vector& b) {
    return {(a[1] * b[2]) - (a[2] * b[1]), (a[2] * b[0]) - (a[0] * b[2]),
            (a[0] * b[1]) - (a[1] * b[0])};
}

// Adds one flat face, its corners counter-clockwise as seen from outside, as a fan of triangles
// with its own points and one normal.
void AddFace(GroundMesh& mesh, std::span<const Vector> corners) {
    // The cross product of the diagonals of a face with four corners, or of two sides of a
    // triangle, points out of it, whatever its size.
    const Vector normal =
        corners.size() == 4 ? CrossOf(Minus(corners[2], corners[0]), Minus(corners[3], corners[1]))
                            : CrossOf(Minus(corners[1], corners[0]), Minus(corners[2], corners[0]));
    const double length =
        std::sqrt((normal[0] * normal[0]) + (normal[1] * normal[1]) + (normal[2] * normal[2]));
    const std::array<float, 3> unit{static_cast<float>(normal[0] / length),
                                    static_cast<float>(normal[1] / length),
                                    static_cast<float>(normal[2] / length)};
    const auto first = static_cast<std::uint32_t>(mesh.mPoints.size());
    for (const Vector& corner : corners) {
        mesh.mPoints.push_back(
            {.mPosition = {static_cast<float>(corner[0]), static_cast<float>(corner[1]),
                           static_cast<float>(corner[2])},
             .mNormal = unit});
    }
    for (std::uint32_t k = 2; k < corners.size(); ++k) {
        mesh.mTriangles.push_back({first, first + k - 1, first + k});
    }
}

// The mesh of a line turned round the middle, with a polygon of `corners` at each step. A step
// with no radius is a tip, where the faces end in a point.
template <std::size_t CornerCount>
GroundMesh Turn(std::span<const Step> steps, const std::array<Direction, CornerCount>& corners) {
    GroundMesh mesh;
    for (std::size_t j = 0; j + 1 < steps.size(); ++j) {
        const Step& low = steps[j];
        const Step& high = steps[j + 1];
        for (std::size_t i = 0; i < CornerCount; ++i) {
            // Seen from outside, the next corner, counter-clockwise from above, lies to the right.
            const Direction& here = corners[i];
            const Direction& next = corners[(i + 1) % CornerCount];
            if (low.mRadiusM == 0.0) {
                const std::array<Vector, 3> face{CornerAt(low, here), CornerAt(high, next),
                                                 CornerAt(high, here)};
                AddFace(mesh, face);
            } else if (high.mRadiusM == 0.0) {
                const std::array<Vector, 3> face{CornerAt(low, here), CornerAt(low, next),
                                                 CornerAt(high, here)};
                AddFace(mesh, face);
            } else {
                const std::array<Vector, 4> face{CornerAt(low, here), CornerAt(low, next),
                                                 CornerAt(high, next), CornerAt(high, here)};
                AddFace(mesh, face);
            }
        }
    }
    return mesh;
}

} // namespace

TreeMesh MakeTreeMesh(TreeModel model) {
    TreeMesh tree;
    tree.mCrown = model == TreeModel::Light
                      ? Turn(std::span<const Step>(kLightCrown), kEightCorners)
                      : Turn(std::span<const Step>(kDarkCrown), kEightCorners);
    tree.mTrunk = Turn(std::span<const Step>(kTrunk), kSixCorners);
    return tree;
}

} // namespace CityGrammar::Detail
