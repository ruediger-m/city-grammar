#include "Geometry/Predicates.hpp"

#include "Basics/Assert.hpp"
#include "Geometry/Int128.hpp"

#include <algorithm>
#include <cstdint>

namespace CityGrammar::Detail {

namespace {

constexpr int SignOf(std::int64_t value) noexcept {
    return (value > 0 ? 1 : 0) - (value < 0 ? 1 : 0);
}

} // namespace

std::int64_t TwiceSignedArea(const GridPoint& a, const GridPoint& b, const GridPoint& c) noexcept {
    CITY_GRAMMAR_ASSERT(IsWithinGridLimit(a) && IsWithinGridLimit(b) && IsWithinGridLimit(c),
                        "TwiceSignedArea takes points within the grid limit");
    // Each product is at most 2^62 and their true difference too, so neither overflows.
    return (b.mEast - a.mEast) * (c.mNorth - a.mNorth) -
           (b.mNorth - a.mNorth) * (c.mEast - a.mEast);
}

int Orientation(const GridPoint& a, const GridPoint& b, const GridPoint& c) noexcept {
    return SignOf(TwiceSignedArea(a, b, c));
}

int InCircle(const GridPoint& a, const GridPoint& b, const GridPoint& c,
             const GridPoint& d) noexcept {
    const GridPoint ad{.mEast = a.mEast - d.mEast, .mNorth = a.mNorth - d.mNorth};
    const GridPoint bd{.mEast = b.mEast - d.mEast, .mNorth = b.mNorth - d.mNorth};
    const GridPoint cd{.mEast = c.mEast - d.mEast, .mNorth = c.mNorth - d.mNorth};
    // Twice the signed areas of the triangles d, b, c and d, c, a and d, a, b, from the points
    // themselves, so TwiceSignedArea's bound and precondition check hold.
    const std::int64_t areaBc = TwiceSignedArea(d, b, c);
    const std::int64_t areaCa = TwiceSignedArea(d, c, a);
    const std::int64_t areaAb = TwiceSignedArea(d, a, b);
    // |ad|^2 * areaBc + |bd|^2 * areaCa + |cd|^2 * areaAb, with each squared length split into
    // its two squares, so every factor fits in 64 bits.
    const Int128 determinant =
        Multiply(ad.mEast * ad.mEast, areaBc) + Multiply(ad.mNorth * ad.mNorth, areaBc) +
        Multiply(bd.mEast * bd.mEast, areaCa) + Multiply(bd.mNorth * bd.mNorth, areaCa) +
        Multiply(cd.mEast * cd.mEast, areaAb) + Multiply(cd.mNorth * cd.mNorth, areaAb);
    return determinant.Sign();
}

SharpTurn TurnsSharply(const GridPoint& from, const GridPoint& to) noexcept {
    constexpr std::int64_t kLimitGu = 2 * kGridLimitGu;
    const auto within = [](std::int64_t gu) {
        return gu >= -kLimitGu && gu <= kLimitGu;
    };
    const auto isDirection = [&within](const GridPoint& direction) {
        return direction != GridPoint{} && within(direction.mEast) && within(direction.mNorth);
    };
    CITY_GRAMMAR_ASSERT(isDirection(from) && isDirection(to),
                        "TurnsSharply takes directions of two points within the grid limit");
    const Int128 cross = Multiply(from.mEast, to.mNorth) - Multiply(from.mNorth, to.mEast);
    const Int128 dot = Multiply(from.mEast, to.mEast) + Multiply(from.mNorth, to.mNorth);
    if (cross.Sign() > 0) {
        return cross > dot ? SharpTurn::Left : SharpTurn::None;
    }
    if (cross.Sign() < 0) {
        return -cross > dot ? SharpTurn::Right : SharpTurn::None;
    }
    // Parallel: straight on, or straight back.
    return dot.Sign() < 0 ? SharpTurn::Back : SharpTurn::None;
}

SegmentIntersection IntersectSegments(const GridPoint& p, const GridPoint& q, const GridPoint& r,
                                      const GridPoint& s) noexcept {
    CITY_GRAMMAR_ASSERT(p != q && r != s, "IntersectSegments takes segments of positive length");
    const std::int64_t d1 = TwiceSignedArea(r, s, p);
    const std::int64_t d2 = TwiceSignedArea(r, s, q);
    const std::int64_t d3 = TwiceSignedArea(p, q, r);
    const std::int64_t d4 = TwiceSignedArea(p, q, s);

    if (d1 == 0 && d2 == 0) {
        // All four collinear. Grid order runs one way along any line, so the overlap is the
        // larger lower end to the smaller upper end.
        const GridPoint lower = std::max(std::min(p, q), std::min(r, s));
        const GridPoint upper = std::min(std::max(p, q), std::max(r, s));
        if (upper < lower) {
            return {};
        }
        if (upper == lower) {
            return {.mContact = SegmentContact::Touching, .mPoint = lower, .mOverlapEnd = {}};
        }
        return {.mContact = SegmentContact::Overlapping, .mPoint = lower, .mOverlapEnd = upper};
    }
    if (SignOf(d1) * SignOf(d2) > 0 || SignOf(d3) * SignOf(d4) > 0) {
        return {};
    }
    // The lines meet at one point. An end on the other line is that point.
    if (d1 == 0) {
        return {.mContact = SegmentContact::Touching, .mPoint = p, .mOverlapEnd = {}};
    }
    if (d2 == 0) {
        return {.mContact = SegmentContact::Touching, .mPoint = q, .mOverlapEnd = {}};
    }
    if (d3 == 0) {
        return {.mContact = SegmentContact::Touching, .mPoint = r, .mOverlapEnd = {}};
    }
    if (d4 == 0) {
        return {.mContact = SegmentContact::Touching, .mPoint = s, .mOverlapEnd = {}};
    }

    // A proper crossing at p + (q - p) * t, t = d1 / (d1 - d2), with d1 and d2 of opposite signs.
    // The denominator is |d1| + |d2|, which can reach 2^63, so it is an Int128.
    const std::int64_t along = d1 > 0 ? d1 : -d1;
    const Int128 denominator = Int128(along) + Int128(d2 > 0 ? d2 : -d2);
    const GridPoint crossing{
        .mEast = p.mEast + RoundedQuotient(Multiply(q.mEast - p.mEast, along), denominator),
        .mNorth = p.mNorth + RoundedQuotient(Multiply(q.mNorth - p.mNorth, along), denominator),
    };
    return {.mContact = SegmentContact::Crossing, .mPoint = crossing, .mOverlapEnd = {}};
}

} // namespace CityGrammar::Detail
