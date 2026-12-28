#include "Facades/RoofSide.hpp"

#include "Facades/FacadeShapes.hpp"
#include "Facades/SurfaceRules.hpp"
#include "Geometry/Grid.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <optional>
#include <span>
#include <utility>
#include <vector>

namespace CityGrammar::Detail {

namespace {

// Twice the area of the triangle `o`, `a`, `b`: above 0 when it turns counter-clockwise.
double Cross(const FlatPoint& o, const FlatPoint& a, const FlatPoint& b) noexcept {
    return ((a.mX - o.mX) * (b.mY - o.mY)) - ((a.mY - o.mY) * (b.mX - o.mX));
}

// How far a point may lie outside a region and still count as in it, in metres.
double RoundingM() noexcept {
    return GuToMetres(kFacadeRoundingGu);
}

bool Equal(const FlatPoint& a, const FlatPoint& b) noexcept {
    return a.mX == b.mX && a.mY == b.mY;
}

// Whether `point` lies in `ring` or on its edge.
bool InRing(std::span<const FlatPoint> ring, const FlatPoint& point) noexcept {
    bool inside = false;
    for (std::size_t i = 0; i < ring.size(); ++i) {
        const FlatPoint& a = ring[i];
        const FlatPoint& b = ring[(i + 1) % ring.size()];
        if (Cross(a, b, point) == 0.0 && point.mX >= std::min(a.mX, b.mX) &&
            point.mX <= std::max(a.mX, b.mX) && point.mY >= std::min(a.mY, b.mY) &&
            point.mY <= std::max(a.mY, b.mY)) {
            return true;
        }
        if ((a.mY > point.mY) != (b.mY > point.mY)) {
            const double x = a.mX + ((point.mY - a.mY) * (b.mX - a.mX) / (b.mY - a.mY));
            if (point.mX < x) {
                inside = !inside;
            }
        }
    }
    return inside;
}

bool StrictlyInside(const FlatRect& rect, const FlatPoint& point) noexcept {
    return point.mX > rect.mMinX && point.mX < rect.mMaxX && point.mY > rect.mMinY &&
           point.mY < rect.mMaxY;
}

// Whether the segments from `p` to `q` and from `r` to `s` cross at a point inside both.
bool CrossStrictly(const FlatPoint& p, const FlatPoint& q, const FlatPoint& r,
                   const FlatPoint& s) noexcept {
    const double pqr = Cross(p, q, r);
    const double pqs = Cross(p, q, s);
    const double rsp = Cross(r, s, p);
    const double rsq = Cross(r, s, q);
    return ((pqr > 0.0 && pqs < 0.0) || (pqr < 0.0 && pqs > 0.0)) &&
           ((rsp > 0.0 && rsq < 0.0) || (rsp < 0.0 && rsq > 0.0));
}

double DistanceToSegment(const FlatPoint& point, const FlatPoint& a, const FlatPoint& b) noexcept {
    const double dx = b.mX - a.mX;
    const double dy = b.mY - a.mY;
    const double lengthSquared = (dx * dx) + (dy * dy);
    double t = 0.0;
    if (lengthSquared > 0.0) {
        t = std::clamp((((point.mX - a.mX) * dx) + ((point.mY - a.mY) * dy)) / lengthSquared, 0.0,
                       1.0);
    }
    const double x = a.mX + (t * dx) - point.mX;
    const double y = a.mY + (t * dy) - point.mY;
    return std::sqrt((x * x) + (y * y));
}

double DistanceToRect(const FlatPoint& point, const FlatRect& rect) noexcept {
    const double x = std::max({rect.mMinX - point.mX, 0.0, point.mX - rect.mMaxX});
    const double y = std::max({rect.mMinY - point.mY, 0.0, point.mY - rect.mMaxY});
    return std::sqrt((x * x) + (y * y));
}

// Whether the segment from `a` to `b` enters the inside of `rect`.
bool Enters(const FlatPoint& a, const FlatPoint& b, const FlatRect& rect) noexcept {
    if (StrictlyInside(rect, a) || StrictlyInside(rect, b) ||
        StrictlyInside(rect, {.mX = (a.mX + b.mX) / 2.0, .mY = (a.mY + b.mY) / 2.0})) {
        return true;
    }
    const std::array<FlatPoint, 4> corners = rect.Corners();
    for (std::size_t i = 0; i < 4; ++i) {
        if (CrossStrictly(a, b, corners[i], corners[(i + 1) % 4])) {
            return true;
        }
    }
    return false;
}

// The distance between the segment from `a` to `b` and `rect`: 0 when it enters it.
double DistanceToRect(const FlatPoint& a, const FlatPoint& b, const FlatRect& rect) noexcept {
    if (Enters(a, b, rect)) {
        return 0.0;
    }
    double distance = std::min(DistanceToRect(a, rect), DistanceToRect(b, rect));
    for (const FlatPoint& corner : rect.Corners()) {
        distance = std::min(distance, DistanceToSegment(corner, a, b));
    }
    return distance;
}

// Whether `point` lies at most RoundingM away from an edge of `ring`.
bool IsBeside(std::span<const FlatPoint> ring, const FlatPoint& point) noexcept {
    for (std::size_t i = 0; i < ring.size(); ++i) {
        if (DistanceToSegment(point, ring[i], ring[(i + 1) % ring.size()]) <= RoundingM()) {
            return true;
        }
    }
    return false;
}

// Newell's normal of the ring `points`, across, in and up, with the plane through their middle.
std::optional<Plane> PlaneOf(std::span<const SidePoint> points) noexcept {
    double x = 0.0;
    double y = 0.0;
    double z = 0.0;
    SidePoint middle;
    for (std::size_t i = 0; i < points.size(); ++i) {
        const SidePoint& a = points[i];
        const SidePoint& b = points[(i + 1) % points.size()];
        x += (a.mInM - b.mInM) * (a.mUpM + b.mUpM);
        y += (a.mUpM - b.mUpM) * (a.mAcrossM + b.mAcrossM);
        z += (a.mAcrossM - b.mAcrossM) * (a.mInM + b.mInM);
        middle.mAcrossM += a.mAcrossM;
        middle.mInM += a.mInM;
        middle.mUpM += a.mUpM;
    }
    if (!(z > 0.0)) {
        return std::nullopt;
    }
    const auto count = static_cast<double>(points.size());
    return Plane{.mAt = {.mX = middle.mAcrossM / count, .mY = middle.mInM / count},
                 .mUpM = middle.mUpM / count,
                 .mRiseAcross = -x / z,
                 .mRiseIn = -y / z};
}

} // namespace

FlatRect FlatRect::With(const FlatPoint& point) const noexcept {
    return {.mMinX = std::min(mMinX, point.mX),
            .mMaxX = std::max(mMaxX, point.mX),
            .mMinY = std::min(mMinY, point.mY),
            .mMaxY = std::max(mMaxY, point.mY)};
}

std::array<FlatPoint, 4> FlatRect::Corners() const noexcept {
    return {FlatPoint{.mX = mMinX, .mY = mMinY}, FlatPoint{.mX = mMaxX, .mY = mMinY},
            FlatPoint{.mX = mMaxX, .mY = mMaxY}, FlatPoint{.mX = mMinX, .mY = mMaxY}};
}

bool FlatRect::Holds(const FlatRect& inner) const noexcept {
    return inner.mMinX >= mMinX - kLimitRoundingM && inner.mMaxX <= mMaxX + kLimitRoundingM &&
           inner.mMinY >= mMinY - kLimitRoundingM && inner.mMaxY <= mMaxY + kLimitRoundingM;
}

void FlatRings::Add(std::vector<FlatPoint> ring) {
    mRings.push_back(std::move(ring));
}

void FlatRings::Finish() {
    mEdges.clear();
    for (std::size_t r = 0; r < mRings.size(); ++r) {
        const std::vector<FlatPoint>& ring = mRings[r];
        for (std::size_t i = 0; i < ring.size(); ++i) {
            const FlatPoint& a = ring[i];
            const FlatPoint& b = ring[(i + 1) % ring.size()];
            bool shared = false;
            for (std::size_t o = 0; o < mRings.size() && !shared; ++o) {
                const std::vector<FlatPoint>& other = mRings[o];
                for (std::size_t j = 0; j < other.size() && o != r; ++j) {
                    if (Equal(other[j], b) && Equal(other[(j + 1) % other.size()], a)) {
                        shared = true;
                        break;
                    }
                }
            }
            if (!shared) {
                mEdges.push_back({a, b});
            }
        }
    }
}

bool FlatRings::Covers(const FlatPoint& point) const {
    return std::ranges::any_of(
        mRings, [&](const std::vector<FlatPoint>& ring) { return InRing(ring, point); });
}

bool FlatRings::Holds(const FlatRect& rect, double roomM) const {
    const FlatRect inner = rect.Grown(-RoundingM());
    for (const FlatPoint& corner : inner.Corners()) {
        if (!Covers(corner)) {
            return false;
        }
    }
    for (const auto& [a, b] : mEdges) {
        if (roomM > 0.0 ? DistanceToRect(a, b, rect) < roomM - RoundingM() : Enters(a, b, inner)) {
            return false;
        }
    }
    return true;
}

FlatRings FlatRings::Scaled(double scale) const {
    FlatRings scaled = *this;
    for (std::vector<FlatPoint>& ring : scaled.mRings) {
        for (FlatPoint& point : ring) {
            point.mY *= scale;
        }
    }
    for (auto& edge : scaled.mEdges) {
        for (FlatPoint& point : edge) {
            point.mY *= scale;
        }
    }
    return scaled;
}

std::vector<FlatPoint> CutToTriangle(std::span<const FlatPoint> ring,
                                     const std::array<FlatPoint, 3>& triangle) {
    std::array<FlatPoint, 3> turned = triangle;
    if (Cross(turned[0], turned[1], turned[2]) < 0.0) {
        std::swap(turned[1], turned[2]);
    }
    std::vector<FlatPoint> inside(ring.begin(), ring.end());
    for (std::size_t i = 0; i < 3 && !inside.empty(); ++i) {
        const FlatPoint& a = turned[i];
        const FlatPoint& b = turned[(i + 1) % 3];
        std::vector<FlatPoint> kept;
        for (std::size_t k = 0; k < inside.size(); ++k) {
            const FlatPoint& p = inside[k];
            const FlatPoint& q = inside[(k + 1) % inside.size()];
            const double pSide = Cross(a, b, p);
            const double qSide = Cross(a, b, q);
            if (pSide >= 0.0) {
                kept.push_back(p);
            }
            if ((pSide > 0.0 && qSide < 0.0) || (pSide < 0.0 && qSide > 0.0)) {
                const double t = pSide / (pSide - qSide);
                kept.push_back(
                    {.mX = p.mX + (t * (q.mX - p.mX)), .mY = p.mY + (t * (q.mY - p.mY))});
            }
        }
        inside = std::move(kept);
    }
    return inside;
}

void RoofSide::Add(std::span<const SidePoint> points, bool lower) {
    const std::optional<Plane> plane = PlaneOf(points);
    if (!plane.has_value()) {
        return;
    }
    Slope slope{.mRing = {}, .mPlane = *plane};
    for (const SidePoint& point : points) {
        slope.mRing.push_back({.mX = point.mAcrossM, .mY = point.mInM});
        mDepthM = std::max(mDepthM, point.mInM);
    }
    mAll.Add(slope.mRing);
    SlopeBand& band = lower ? mLower : mUpper;
    band.mRings.Add(slope.mRing);
    const auto [low, high] = std::ranges::minmax(points, {}, &SidePoint::mInM);
    const bool first = !band.mPlane.has_value();
    band.mFromM = first ? low.mInM : std::min(band.mFromM, low.mInM);
    band.mToM = first ? high.mInM : std::max(band.mToM, high.mInM);
    if (first) {
        band.mPlane = plane;
    }
    mSlopes.push_back(std::move(slope));
}

void RoofSide::Finish() {
    mAll.Finish();
    mLower.mRings.Finish();
    mUpper.mRings.Finish();
}

std::optional<double> RoofSide::UpAt(const FlatPoint& point) const {
    for (const Slope& slope : mSlopes) {
        if (InRing(slope.mRing, point)) {
            return slope.mPlane.UpAt(point);
        }
    }
    for (const Slope& slope : mSlopes) {
        if (IsBeside(slope.mRing, point)) {
            return slope.mPlane.UpAt(point);
        }
    }
    return std::nullopt;
}

std::optional<double> RoofSide::MeetAt(double acrossM, double fromInM, double upM) const {
    std::optional<double> nearest;
    for (const Slope& slope : mSlopes) {
        const Plane& plane = slope.mPlane;
        if (!(plane.mRiseIn > 0.0)) {
            continue;
        }
        const double atStart = plane.UpAt({.mX = acrossM, .mY = plane.mAt.mY});
        const double inM = plane.mAt.mY + ((upM - atStart) / plane.mRiseIn);
        if (inM >= fromInM && InRing(slope.mRing, {.mX = acrossM, .mY = inM})) {
            nearest = std::min(nearest.value_or(inM), inM);
        }
    }
    return nearest;
}

std::optional<SidePoint> RoofSide::FurthestAt(double acrossM) const {
    std::optional<SidePoint> furthest;
    const auto take = [&](const Plane& plane, double inM) {
        const SidePoint point{
            .mAcrossM = acrossM, .mInM = inM, .mUpM = plane.UpAt({.mX = acrossM, .mY = inM})};
        if (!furthest.has_value() || point.mInM > furthest->mInM ||
            (point.mInM == furthest->mInM && point.mUpM > furthest->mUpM)) {
            furthest = point;
        }
    };
    for (const Slope& slope : mSlopes) {
        const std::vector<FlatPoint>& ring = slope.mRing;
        for (std::size_t i = 0; i < ring.size(); ++i) {
            const FlatPoint& a = ring[i];
            const FlatPoint& b = ring[(i + 1) % ring.size()];
            if (a.mX == acrossM && b.mX == acrossM) {
                take(slope.mPlane, a.mY);
                take(slope.mPlane, b.mY);
            } else if ((a.mX - acrossM) * (b.mX - acrossM) <= 0.0) {
                take(slope.mPlane, a.mY + ((acrossM - a.mX) * (b.mY - a.mY) / (b.mX - a.mX)));
            }
        }
    }
    return furthest;
}

} // namespace CityGrammar::Detail
