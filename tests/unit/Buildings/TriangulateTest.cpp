#include "Buildings/Triangulate.hpp"

#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <cstddef>
#include <optional>
#include <vector>

using CityGrammar::Detail::PlanePoint;
using CityGrammar::Detail::Triangulate;

// Tests of the triangulation of a piece: every corner kept, every triangle counter-clockwise with
// an area, the whole area covered, and no triangle thinner than it must be.

namespace {

using Triangles = std::vector<std::array<std::size_t, 3>>;

double TwiceArea(const PlanePoint& a, const PlanePoint& b, const PlanePoint& c) {
    return ((b.mX - a.mX) * (c.mY - a.mY)) - ((b.mY - a.mY) * (c.mX - a.mX));
}

double TwiceAreaOf(const std::vector<PlanePoint>& polygon) {
    double twice = 0.0;
    for (std::size_t i = 0; i < polygon.size(); ++i) {
        const PlanePoint& a = polygon[i];
        const PlanePoint& b = polygon[(i + 1) % polygon.size()];
        twice += (a.mX * b.mY) - (b.mX * a.mY);
    }
    return twice;
}

// The triangles of a polygon, checked: n - 2 of them, each turning counter-clockwise with an area
// above zero, every corner used, and their areas adding up to the polygon's.
Triangles SoundTriangles(const std::vector<PlanePoint>& polygon) {
    const std::optional<Triangles> triangles = Triangulate(polygon);
    EXPECT_TRUE(triangles.has_value());
    if (!triangles) {
        return {};
    }
    EXPECT_EQ(triangles->size(), polygon.size() - 2);
    std::vector<bool> used(polygon.size(), false);
    double twice = 0.0;
    for (const std::array<std::size_t, 3>& triangle : *triangles) {
        const double area =
            TwiceArea(polygon[triangle[0]], polygon[triangle[1]], polygon[triangle[2]]);
        EXPECT_GT(area, 0.0);
        twice += area;
        for (const std::size_t corner : triangle) {
            used[corner] = true;
        }
    }
    EXPECT_TRUE(std::all_of(used.begin(), used.end(), [](bool u) { return u; }));
    EXPECT_NEAR(twice, TwiceAreaOf(polygon), 1e-9);
    return *triangles;
}

} // namespace

TEST(Triangulate, KeepsCornersOnStraightLines) {
    // A square with a corner in the middle of each side, as where a ridge ends at a gable.
    SoundTriangles({{.mX = 0, .mY = 0},
                    {.mX = 1, .mY = 0},
                    {.mX = 2, .mY = 0},
                    {.mX = 2, .mY = 1},
                    {.mX = 2, .mY = 2},
                    {.mX = 1, .mY = 2},
                    {.mX = 0, .mY = 2},
                    {.mX = 0, .mY = 1}});
    // Three corners on one side of a triangle.
    SoundTriangles({{.mX = 0, .mY = 0},
                    {.mX = 1, .mY = 0},
                    {.mX = 2, .mY = 0},
                    {.mX = 3, .mY = 0},
                    {.mX = 0, .mY = 3}});
}

TEST(Triangulate, CutsConcavePieces) {
    // An L, a U and a comb.
    SoundTriangles({{.mX = 0, .mY = 0},
                    {.mX = 3, .mY = 0},
                    {.mX = 3, .mY = 1},
                    {.mX = 1, .mY = 1},
                    {.mX = 1, .mY = 3},
                    {.mX = 0, .mY = 3}});
    SoundTriangles({{.mX = 0, .mY = 0},
                    {.mX = 3, .mY = 0},
                    {.mX = 3, .mY = 3},
                    {.mX = 2, .mY = 3},
                    {.mX = 2, .mY = 1},
                    {.mX = 1, .mY = 1},
                    {.mX = 1, .mY = 3},
                    {.mX = 0, .mY = 3}});
    SoundTriangles({{.mX = 0, .mY = 0},
                    {.mX = 5, .mY = 0},
                    {.mX = 5, .mY = 2},
                    {.mX = 4, .mY = 1},
                    {.mX = 3, .mY = 2},
                    {.mX = 2, .mY = 1},
                    {.mX = 1, .mY = 2},
                    {.mX = 0, .mY = 1}});
}

TEST(Triangulate, AvoidsAThinTriangleWhereAFatterOneWillDo) {
    // A corner on the diagonal from the first corner to the fourth: cutting along that diagonal
    // would leave a triangle without area, so the piece is cut from the corner instead.
    const std::vector<PlanePoint> polygon{{.mX = 0, .mY = 0}, {.mX = 4, .mY = 0},
                                          {.mX = 4, .mY = 4}, {.mX = 3, .mY = 3},
                                          {.mX = 2, .mY = 2}, {.mX = 0, .mY = 2}};
    for (const std::array<std::size_t, 3>& triangle : SoundTriangles(polygon)) {
        const PlanePoint& a = polygon[triangle[0]];
        const PlanePoint& b = polygon[triangle[1]];
        const PlanePoint& c = polygon[triangle[2]];
        EXPECT_GE(TwiceArea(a, b, c), 1.0);
    }
}

TEST(Triangulate, RefusesWhatIsntASimplePolygonWithAnArea) {
    EXPECT_FALSE(Triangulate(std::vector<PlanePoint>{}).has_value());
    EXPECT_FALSE(
        Triangulate(std::vector<PlanePoint>{{.mX = 0, .mY = 0}, {.mX = 1, .mY = 0}}).has_value());
    // Three corners on one line.
    EXPECT_FALSE(Triangulate(std::vector<PlanePoint>{
                                 {.mX = 0, .mY = 0}, {.mX = 1, .mY = 0}, {.mX = 2, .mY = 0}})
                     .has_value());
    // Clockwise.
    EXPECT_FALSE(Triangulate(std::vector<PlanePoint>{
                                 {.mX = 0, .mY = 0}, {.mX = 0, .mY = 1}, {.mX = 1, .mY = 0}})
                     .has_value());
    // A bow tie, whose sides cross.
    EXPECT_FALSE(Triangulate(std::vector<PlanePoint>{{.mX = 0, .mY = 0},
                                                     {.mX = 2, .mY = 2},
                                                     {.mX = 2, .mY = 0},
                                                     {.mX = 0, .mY = 2}})
                     .has_value());
    // Two squares that share a corner, which it passes twice.
    EXPECT_FALSE(Triangulate(std::vector<PlanePoint>{{.mX = 0, .mY = 0},
                                                     {.mX = 1, .mY = 0},
                                                     {.mX = 1, .mY = 1},
                                                     {.mX = 2, .mY = 1},
                                                     {.mX = 2, .mY = 2},
                                                     {.mX = 1, .mY = 2},
                                                     {.mX = 1, .mY = 1},
                                                     {.mX = 0, .mY = 1}})
                     .has_value());
    // A side that folds back along its neighbour.
    EXPECT_FALSE(Triangulate(std::vector<PlanePoint>{{.mX = 0, .mY = 0},
                                                     {.mX = 2, .mY = 0},
                                                     {.mX = 2, .mY = 2},
                                                     {.mX = 2, .mY = -1}})
                     .has_value());
}
