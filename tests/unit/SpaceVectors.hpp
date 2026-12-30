#pragma once

#include <array>
#include <cmath>

// Points and directions in space, in metres, and the maths on them that the tests' checks of
// meshes and the tools' cameras share. Nothing here needs gtest.
namespace SpaceVectors {

/// A point or a direction in space, in metres: x to the east, y up and z to the south.
using Space = std::array<double, 3>;

/// `position` of a mesh's point as a Space.
inline Space SpaceOf(const std::array<float, 3>& position) {
    return {static_cast<double>(position[0]), static_cast<double>(position[1]),
            static_cast<double>(position[2])};
}

/// `a` minus `b`.
inline Space Minus(const Space& a, const Space& b) {
    return {a[0] - b[0], a[1] - b[1], a[2] - b[2]};
}

/// The dot product of `a` and `b`.
inline double DotOf(const Space& a, const Space& b) {
    return (a[0] * b[0]) + (a[1] * b[1]) + (a[2] * b[2]);
}

/// The cross product of `a` and `b`.
inline Space CrossOf(const Space& a, const Space& b) {
    return {(a[1] * b[2]) - (a[2] * b[1]), (a[2] * b[0]) - (a[0] * b[2]),
            (a[0] * b[1]) - (a[1] * b[0])};
}

/// The unit vector of `vector`, which isn't of length 0.
inline Space Unit(const Space& vector) {
    const double length = std::sqrt(DotOf(vector, vector));
    return {vector[0] / length, vector[1] / length, vector[2] / length};
}

} // namespace SpaceVectors
