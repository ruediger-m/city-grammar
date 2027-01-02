#include "PlanTriangles.hpp"

#include <CityGrammar/Colour.hpp>
#include <CityGrammar/Plan.hpp>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <numbers>
#include <span>
#include <utility>
#include <vector>

namespace CityGrammar::App {

namespace {

// How far the polygon of a round end or join may be off the circle, in metres.
constexpr double kRoundWithinM = 0.05;

// A side of a ring that isn't level, from its southern end to its northern one.
struct Side {
    Point mSouth = {};
    Point mNorth = {};

    // Metres east where the side is at `north`. At its ends it gives their own place, so that the
    // trapezoids on both sides of a point share it.
    [[nodiscard]] double EastAt(double north) const noexcept {
        if (north <= mSouth.mNorth) {
            return mSouth.mEast;
        }
        if (north >= mNorth.mNorth) {
            return mNorth.mEast;
        }
        const double share = (north - mSouth.mNorth) / (mNorth.mNorth - mSouth.mNorth);
        return mSouth.mEast + (share * (mNorth.mEast - mSouth.mEast));
    }
};

// Two sides with the area between them, from a height on.
struct Strip {
    std::size_t mWest = 0;
    std::size_t mEast = 0;
    double mFromNorth = 0.0;
};

class Cutter {
public:
    Cutter(const Plan& plan, std::size_t cornersPerList) noexcept
        : mPlan(plan), mCornersPerList(cornersPerList) {}

    void Add(const Shape& shape) {
        if (mLists.empty() || mLists.back().size() >= mCornersPerList) {
            mLists.emplace_back();
        }
        mColour = {.mRed = shape.mColour.mRed,
                   .mGreen = shape.mColour.mGreen,
                   .mBlue = shape.mColour.mBlue,
                   .mAlpha = static_cast<std::uint8_t>(std::lround(shape.mOpacity * 255.0))};
        if (shape.mKind == ShapeKind::Area) {
            AddArea(shape);
        } else if (shape.mWidthM > 0.0) {
            AddStroke(shape);
        }
    }

    [[nodiscard]] std::vector<PlanTriangles> Take() && noexcept { return std::move(mLists); }

private:
    void AddCorner(const Point& place, const Point& toEdge = {}) {
        mLists.back().push_back({.mEast = static_cast<float>(place.mEast),
                                 .mNorth = static_cast<float>(place.mNorth),
                                 .mToEdgeEast = static_cast<float>(toEdge.mEast),
                                 .mToEdgeNorth = static_cast<float>(toEdge.mNorth),
                                 .mColour = mColour});
    }

    // Goes over the area from south to north, from the height of one point to the next. In between
    // no side begins or ends, and the sides in their order from west to east have the area between
    // the first and the second, the third and the fourth, and so on. Two sides with the area
    // between them go on as one strip for as long as they stay a pair.
    void AddArea(const Shape& shape) {
        mSides.clear();
        mHeights.clear();
        for (const Range& line : Span(mPlan.mLines, shape.mLines)) {
            const std::span<const Point> ring = Span(mPlan.mPoints, line);
            for (std::size_t i = 0; i < ring.size(); ++i) {
                const Point& from = ring[i];
                const Point& to = ring[(i + 1) % ring.size()];
                mHeights.push_back(from.mNorth);
                if (from.mNorth < to.mNorth) {
                    mSides.push_back({.mSouth = from, .mNorth = to});
                } else if (from.mNorth > to.mNorth) {
                    mSides.push_back({.mSouth = to, .mNorth = from});
                }
            }
        }
        std::ranges::sort(mHeights);
        const auto [repeated, end] = std::ranges::unique(mHeights);
        mHeights.erase(repeated, end);
        std::ranges::sort(mSides, {}, [](const Side& side) { return side.mSouth.mNorth; });

        mCrossed.clear();
        mStrips.clear();
        std::size_t next = 0;
        for (std::size_t i = 0; i < mHeights.size(); ++i) {
            const double north = mHeights[i];
            std::erase_if(mCrossed, [&](const Crossed& crossed) {
                return mSides[crossed.mSide].mNorth.mNorth <= north;
            });
            for (; next < mSides.size() && mSides[next].mSouth.mNorth <= north; ++next) {
                mCrossed.push_back({.mSide = next});
            }
            if (i + 1 < mHeights.size()) {
                const double middle = north + ((mHeights[i + 1] - north) / 2.0);
                for (Crossed& crossed : mCrossed) {
                    crossed.mEast = mSides[crossed.mSide].EastAt(middle);
                }
                // Nearly in order already, so one after another is the fastest way.
                for (std::size_t c = 1; c < mCrossed.size(); ++c) {
                    for (std::size_t at = c; at > 0 && mCrossed[at].mEast < mCrossed[at - 1].mEast;
                         --at) {
                        std::swap(mCrossed[at], mCrossed[at - 1]);
                    }
                }
            }
            GoOn(north);
        }
    }

    // Ends the strips whose sides are no pair any more at the height `north`, and begins those that
    // are new. Both lists run from west to east.
    void GoOn(double north) {
        mNextStrips.clear();
        for (std::size_t i = 0; i + 1 < mCrossed.size(); i += 2) {
            mNextStrips.push_back(
                {.mWest = mCrossed[i].mSide, .mEast = mCrossed[i + 1].mSide, .mFromNorth = north});
        }
        std::size_t next = 0;
        for (const Strip& strip : mStrips) {
            // Each side is in one strip at most, and the strips seldom change places, so what was
            // passed over once isn't looked at again.
            std::size_t same = next;
            while (same < mNextStrips.size() && (mNextStrips[same].mWest != strip.mWest ||
                                                 mNextStrips[same].mEast != strip.mEast)) {
                ++same;
            }
            if (same < mNextStrips.size()) {
                mNextStrips[same].mFromNorth = strip.mFromNorth;
                next = same + 1;
            } else {
                AddTrapezoid(strip, north);
            }
        }
        std::swap(mStrips, mNextStrips);
    }

    void AddTrapezoid(const Strip& strip, double toNorth) {
        const Side& west = mSides[strip.mWest];
        const Side& east = mSides[strip.mEast];
        const Point southWest{.mEast = west.EastAt(strip.mFromNorth), .mNorth = strip.mFromNorth};
        const Point southEast{.mEast = east.EastAt(strip.mFromNorth), .mNorth = strip.mFromNorth};
        const Point northEast{.mEast = east.EastAt(toNorth), .mNorth = toNorth};
        const Point northWest{.mEast = west.EastAt(toNorth), .mNorth = toNorth};
        if (southWest != southEast) {
            AddCorner(southWest);
            AddCorner(southEast);
            AddCorner(northEast);
        }
        if (northWest != northEast) {
            AddCorner(southWest);
            AddCorner(northEast);
            AddCorner(northWest);
        }
    }

    void AddStroke(const Shape& shape) {
        const double halfM = shape.mWidthM / 2.0;
        // The widest step of a polygon that stays within kRoundWithinM of the circle.
        const double step =
            2.0 * std::acos(std::clamp(1.0 - (kRoundWithinM / halfM), 0.5, 1.0 - 1e-6));
        for (const Range& line : Span(mPlan.mLines, shape.mLines)) {
            mLine.clear();
            for (const Point& point : Span(mPlan.mPoints, line)) {
                if (mLine.empty() || mLine.back() != point) {
                    mLine.push_back(point);
                }
            }
            if (mLine.empty()) {
                continue;
            }
            if (mLine.size() == 1) {
                AddRound(mLine.front(), halfM, 0.0, 2.0 * std::numbers::pi, step);
                continue;
            }
            AddLine(halfM, step);
        }
    }

    // A stroke along mLine, which has two points or more.
    void AddLine(double halfM, double step) {
        const bool closed = mLine.size() > 2 && mLine.front() == mLine.back();
        const std::size_t segments = mLine.size() - 1;
        const auto wayOf = [&](std::size_t segment) {
            const Point& from = mLine[segment];
            const Point& to = mLine[segment + 1];
            return std::atan2(to.mNorth - from.mNorth, to.mEast - from.mEast);
        };
        for (std::size_t i = 0; i < segments; ++i) {
            const double way = wayOf(i);
            const Point left{.mEast = -std::sin(way) * halfM, .mNorth = std::cos(way) * halfM};
            const Point right{.mEast = -left.mEast, .mNorth = -left.mNorth};
            AddCorner(mLine[i], left);
            AddCorner(mLine[i], right);
            AddCorner(mLine[i + 1], right);
            AddCorner(mLine[i], left);
            AddCorner(mLine[i + 1], right);
            AddCorner(mLine[i + 1], left);
            if (i + 1 < segments) {
                AddJoin(mLine[i + 1], halfM, way, wayOf(i + 1), step);
            }
        }
        constexpr double kQuarter = std::numbers::pi / 2.0;
        if (closed) {
            AddJoin(mLine.front(), halfM, wayOf(segments - 1), wayOf(0), step);
        } else {
            AddRound(mLine.front(), halfM, wayOf(0) + kQuarter, 2.0 * kQuarter, step);
            AddRound(mLine.back(), halfM, wayOf(segments - 1) - kQuarter, 2.0 * kQuarter, step);
        }
    }

    // Fills the gap on the outer side where a stroke turns from one way to another.
    void AddJoin(const Point& place, double halfM, double from, double to, double step) {
        const double turn = std::remainder(to - from, 2.0 * std::numbers::pi);
        // A turn to the left opens the gap on the right.
        const double side = turn > 0.0 ? -std::numbers::pi / 2.0 : std::numbers::pi / 2.0;
        AddRound(place, halfM, from + side, turn, step);
    }

    // The piece of a disc from the angle `from` on, over `turn`. Every corner lies on the circle,
    // the first one opposite the piece, because every corner of a stroke says how wide it is.
    void AddRound(const Point& place, double halfM, double from, double turn, double step) {
        const auto at = [&](double angle) {
            return Point{.mEast = std::cos(angle) * halfM, .mNorth = std::sin(angle) * halfM};
        };
        const int steps = std::max(1, static_cast<int>(std::ceil(std::abs(turn) / step)));
        const Point opposite = at(from + (turn / 2.0) + std::numbers::pi);
        for (int i = 0; i < steps; ++i) {
            AddCorner(place, opposite);
            AddCorner(place, at(from + (turn * i / steps)));
            AddCorner(place, at(from + (turn * (i + 1) / steps)));
        }
    }

    // A side that the sweep crosses now, and where.
    struct Crossed {
        std::size_t mSide = 0;
        double mEast = 0.0;
    };

    const Plan& mPlan;
    std::size_t mCornersPerList;
    std::vector<PlanTriangles> mLists;
    Rgba8 mColour = {};
    // Kept from shape to shape, so that not every one of them allocates.
    std::vector<Side> mSides;
    std::vector<double> mHeights;
    std::vector<Crossed> mCrossed;
    std::vector<Strip> mStrips;
    std::vector<Strip> mNextStrips;
    std::vector<Point> mLine;
};

} // namespace

std::vector<PlanTriangles> TrianglesOfPlan(const Plan& plan, std::size_t cornersPerList,
                                           const std::atomic<bool>& stop) {
    Cutter cutter(plan, cornersPerList);
    for (const Shape& shape : plan.mShapes) {
        if (stop.load(std::memory_order_relaxed)) {
            break;
        }
        cutter.Add(shape);
    }
    return std::move(cutter).Take();
}

} // namespace CityGrammar::App
