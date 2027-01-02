#include "Geometry/Bounds.hpp"

#include "Geometry/Grid.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <numeric>
#include <span>
#include <utility>
#include <vector>

namespace CityGrammar::Detail {

Bounds BoundsOf(std::span<const GridPoint> points) noexcept {
    Bounds bounds{.mWest = kGridLimitGu,
                  .mSouth = kGridLimitGu,
                  .mEast = -kGridLimitGu,
                  .mNorth = -kGridLimitGu};
    for (const GridPoint& point : points) {
        bounds.mWest = std::min(bounds.mWest, point.mEast);
        bounds.mEast = std::max(bounds.mEast, point.mEast);
        bounds.mSouth = std::min(bounds.mSouth, point.mNorth);
        bounds.mNorth = std::max(bounds.mNorth, point.mNorth);
    }
    return bounds;
}

Bounds BoundsOfRings(std::span<const Ring> rings) noexcept {
    Bounds bounds = BoundsOf({});
    for (const Ring& ring : rings) {
        const Bounds each = BoundsOf(ring);
        bounds.mWest = std::min(bounds.mWest, each.mWest);
        bounds.mEast = std::max(bounds.mEast, each.mEast);
        bounds.mSouth = std::min(bounds.mSouth, each.mSouth);
        bounds.mNorth = std::max(bounds.mNorth, each.mNorth);
    }
    return bounds;
}

Bounds Grown(const Bounds& bounds, std::int64_t byGu) noexcept {
    return Bounds{.mWest = bounds.mWest - byGu,
                  .mSouth = bounds.mSouth - byGu,
                  .mEast = bounds.mEast + byGu,
                  .mNorth = bounds.mNorth + byGu};
}

bool Touch(const Bounds& a, const Bounds& b) noexcept {
    return a.mWest <= b.mEast && b.mWest <= a.mEast && a.mSouth <= b.mNorth && b.mSouth <= a.mNorth;
}

std::vector<std::array<std::size_t, 2>> TouchingPairs(std::span<const Bounds> bounds) {
    std::vector<std::size_t> order(bounds.size());
    std::iota(order.begin(), order.end(), std::size_t{0});
    // Ties go by index, a total order (ADR 0001).
    std::ranges::sort(order, [&](std::size_t a, std::size_t b) {
        if (bounds[a].mWest != bounds[b].mWest) {
            return bounds[a].mWest < bounds[b].mWest;
        }
        return a < b;
    });
    std::vector<std::array<std::size_t, 2>> pairs;
    for (std::size_t i = 0; i < order.size(); ++i) {
        const Bounds& first = bounds[order[i]];
        for (std::size_t j = i + 1; j < order.size() && bounds[order[j]].mWest <= first.mEast;
             ++j) {
            if (Touch(first, bounds[order[j]])) {
                pairs.push_back({std::min(order[i], order[j]), std::max(order[i], order[j])});
            }
        }
    }
    std::ranges::sort(pairs);
    return pairs;
}

BoundedRings::BoundedRings(Rings rings) : mRings(std::move(rings)) {
    mBounds.reserve(mRings.size());
    for (const Ring& ring : mRings) {
        mBounds.push_back(BoundsOf(ring));
    }
}

Rings BoundedRings::Near(const Bounds& bounds) const {
    Rings near;
    for (std::size_t i = 0; i < mRings.size(); ++i) {
        if (Touch(bounds, mBounds[i])) {
            near.push_back(mRings[i]);
        }
    }
    return near;
}

} // namespace CityGrammar::Detail
