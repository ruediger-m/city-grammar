#include "Buildings/Triangulate.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <optional>
#include <span>
#include <utility>
#include <vector>

// Of all the ways to cut the polygon into triangles along its diagonals, the one whose thinnest
// triangle is fattest: a thin triangle's normal is the first that rounding turns round, so it is
// cut only where the piece leaves no other choice. A dynamic programme over the chains of the
// polygon finds it, as for the minimum weight triangulation.

namespace CityGrammar::Detail {

namespace {

// Twice the signed area of the triangle a, b, c: above zero when it turns counter-clockwise. The
// points come from `float`s, whose differences `double` holds exactly, so the sign is right for all
// but nearly straight corners.
double TwiceArea(const PlanePoint& a, const PlanePoint& b, const PlanePoint& c) noexcept {
    return ((b.mX - a.mX) * (c.mY - a.mY)) - ((b.mY - a.mY) * (c.mX - a.mX));
}

double SquaredDistance(const PlanePoint& p, const PlanePoint& q) noexcept {
    return ((q.mX - p.mX) * (q.mX - p.mX)) + ((q.mY - p.mY) * (q.mY - p.mY));
}

// How fat a triangle that turns counter-clockwise is: twice its area over the square of its
// longest side, at most sqrt(3) / 2 for one with equal sides, and zero or less for none.
double FatnessOf(const PlanePoint& a, const PlanePoint& b, const PlanePoint& c) noexcept {
    const double longest =
        std::max({SquaredDistance(a, b), SquaredDistance(b, c), SquaredDistance(c, a)});
    return TwiceArea(a, b, c) / longest;
}

// Whether the point q lies on the segment from p to r, which it is on one line with.
bool Between(const PlanePoint& p, const PlanePoint& q, const PlanePoint& r) noexcept {
    return std::min(p.mX, r.mX) <= q.mX && q.mX <= std::max(p.mX, r.mX) &&
           std::min(p.mY, r.mY) <= q.mY && q.mY <= std::max(p.mY, r.mY);
}

// Whether two segments, from a to b and from c to d, meet, touching included.
bool Meet(const PlanePoint& a, const PlanePoint& b, const PlanePoint& c,
          const PlanePoint& d) noexcept {
    const double cOfAb = TwiceArea(a, b, c);
    const double dOfAb = TwiceArea(a, b, d);
    const double aOfCd = TwiceArea(c, d, a);
    const double bOfCd = TwiceArea(c, d, b);
    if (((cOfAb > 0.0 && dOfAb < 0.0) || (cOfAb < 0.0 && dOfAb > 0.0)) &&
        ((aOfCd > 0.0 && bOfCd < 0.0) || (aOfCd < 0.0 && bOfCd > 0.0))) {
        return true;
    }
    return (cOfAb == 0.0 && Between(a, c, b)) || (dOfAb == 0.0 && Between(a, d, b)) ||
           (aOfCd == 0.0 && Between(c, a, d)) || (bOfCd == 0.0 && Between(c, b, d));
}

class Diagonals {
public:
    explicit Diagonals(std::span<const PlanePoint> polygon) : mPolygon(polygon) {}

    // Whether the segment from corner i to corner j runs inside the polygon, without touching its
    // sides but at its ends. Sides of the polygon count as diagonals too.
    [[nodiscard]] bool Inside(std::size_t i, std::size_t j) const {
        const std::size_t count = mPolygon.size();
        if ((i + 1) % count == j || (j + 1) % count == i) {
            return true;
        }
        const PlanePoint& a = mPolygon[i];
        const PlanePoint& b = mPolygon[j];
        if (a == b || !InCone(i, b) || !InCone(j, a)) {
            return false;
        }
        for (std::size_t k = 0; k < count; ++k) {
            const PlanePoint& c = mPolygon[k];
            const PlanePoint& d = mPolygon[(k + 1) % count];
            // Sides that end where the diagonal does, at a corner the polygon may pass twice.
            if (c == a || c == b || d == a || d == b) {
                continue;
            }
            if (Meet(a, b, c, d)) {
                return false;
            }
        }
        return true;
    }

private:
    // Whether the direction from corner i to the point b lies strictly within the polygon's angle
    // at i, as O'Rourke, "Computational Geometry in C", tests it.
    [[nodiscard]] bool InCone(std::size_t i, const PlanePoint& b) const {
        const std::size_t count = mPolygon.size();
        const PlanePoint& before = mPolygon[(i + count - 1) % count];
        const PlanePoint& a = mPolygon[i];
        const PlanePoint& after = mPolygon[(i + 1) % count];
        if (TwiceArea(before, a, after) > 0.0) {
            return TwiceArea(a, b, before) > 0.0 && TwiceArea(b, a, after) > 0.0;
        }
        return !(TwiceArea(a, b, after) >= 0.0 && TwiceArea(b, a, before) >= 0.0);
    }

    std::span<const PlanePoint> mPolygon;
};

} // namespace

std::optional<std::vector<std::array<std::size_t, 3>>>
Triangulate(std::span<const PlanePoint> polygon) {
    const std::size_t count = polygon.size();
    if (count < 3) {
        return std::nullopt;
    }
    const Diagonals diagonals(polygon);
    std::vector<std::vector<char>> inside(count, std::vector<char>(count, 0));
    for (std::size_t i = 0; i < count; ++i) {
        for (std::size_t j = i + 1; j < count; ++j) {
            inside[i][j] = diagonals.Inside(i, j) ? 1 : 0;
        }
    }
    // best[i][j]: the fattest thinnest triangle of the chain from corner i to corner j, closed by
    // the diagonal from j back to i, and the corner its triangle on that diagonal takes.
    constexpr double kNone = -1.0;
    constexpr double kOpen = 2.0;
    std::vector<std::vector<double>> best(count, std::vector<double>(count, kNone));
    std::vector<std::vector<std::size_t>> apex(count, std::vector<std::size_t>(count, 0));
    for (std::size_t i = 0; i + 1 < count; ++i) {
        best[i][i + 1] = kOpen;
    }
    for (std::size_t span = 2; span < count; ++span) {
        for (std::size_t i = 0; i + span < count; ++i) {
            const std::size_t j = i + span;
            if (inside[i][j] == 0) {
                continue;
            }
            for (std::size_t k = i + 1; k < j; ++k) {
                if (best[i][k] <= kNone || best[k][j] <= kNone) {
                    continue;
                }
                const double fatness = FatnessOf(polygon[i], polygon[k], polygon[j]);
                if (!(fatness > 0.0)) {
                    continue;
                }
                const double thinnest = std::min({fatness, best[i][k], best[k][j]});
                if (thinnest > best[i][j]) {
                    best[i][j] = thinnest;
                    apex[i][j] = k;
                }
            }
        }
    }
    if (best[0][count - 1] <= kNone) {
        return std::nullopt;
    }
    std::vector<std::array<std::size_t, 3>> triangles;
    triangles.reserve(count - 2);
    std::vector<std::pair<std::size_t, std::size_t>> pending{{0, count - 1}};
    while (!pending.empty()) {
        const auto [i, j] = pending.back();
        pending.pop_back();
        if (j == i + 1) {
            continue;
        }
        const std::size_t k = apex[i][j];
        triangles.push_back({i, k, j});
        pending.emplace_back(i, k);
        pending.emplace_back(k, j);
    }
    return triangles;
}

} // namespace CityGrammar::Detail
