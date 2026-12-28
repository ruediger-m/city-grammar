#pragma once

#include <array>
#include <optional>
#include <span>
#include <vector>

// The flat geometry that the Shapes of gables and roofs are fitted with: a gable seen from the
// front, and a side of a roof seen from above, each as a region of flat pieces. Its points are in
// metres and not on the grid, so the sign of a `double` decides, as for the mesh of a building.

namespace CityGrammar::Detail {

/// A point of a flat region, in metres: along and up on a gable, across and in on a side of a roof.
struct FlatPoint {
    double mX = 0.0;
    double mY = 0.0;
};

/// A rectangle along the axes of a flat region, in metres, with mMinX <= mMaxX and mMinY <= mMaxY.
struct FlatRect {
    double mMinX = 0.0;
    double mMaxX = 0.0;
    double mMinY = 0.0;
    double mMaxY = 0.0;

    /// The rectangle of the one point `point`.
    [[nodiscard]] static FlatRect Of(const FlatPoint& point) noexcept {
        return {.mMinX = point.mX, .mMaxX = point.mX, .mMinY = point.mY, .mMaxY = point.mY};
    }

    /// This rectangle, grown to hold `point`.
    [[nodiscard]] FlatRect With(const FlatPoint& point) const noexcept;

    /// This rectangle, grown by `byM` on every side.
    [[nodiscard]] FlatRect Grown(double byM) const noexcept {
        return {
            .mMinX = mMinX - byM, .mMaxX = mMaxX + byM, .mMinY = mMinY - byM, .mMaxY = mMaxY + byM};
    }

    /// Its corners, counter-clockwise from the one at the smallest x and y.
    [[nodiscard]] std::array<FlatPoint, 4> Corners() const noexcept;

    /// Whether `inner` lies inside it. Up to kLimitRoundingM beyond it doesn't count, so that a
    /// Shape that only just fits its piece isn't lost by rounding.
    [[nodiscard]] bool Holds(const FlatRect& inner) const noexcept;
};

/// A flat region: the union of rings, each counter-clockwise and convex or not, which may share
/// whole edges, as the pieces of a roof's side or a gable do.
class FlatRings {
public:
    /// Adds the ring `ring`, of 3 or more points.
    void Add(std::vector<FlatPoint> ring);

    /// Finds the edges of the region: the edges of its rings that aren't an edge of another ring
    /// the other way round. Call it after the last Add.
    void Finish();

    /// Whether `point` lies in one of its rings, or on its edge.
    [[nodiscard]] bool Covers(const FlatPoint& point) const;

    /// Whether `rect` lies in the region: whether its corners do, and with `roomM` above 0, every
    /// edge of the region is at least `roomM` away from it, or with `roomM` 0, no edge of the
    /// region enters it.
    [[nodiscard]] bool Holds(const FlatRect& rect, double roomM) const;

    /// The region with every y multiplied by `scale`, above 0.
    [[nodiscard]] FlatRings Scaled(double scale) const;

private:
    std::vector<std::vector<FlatPoint>> mRings;
    std::vector<std::array<FlatPoint, 2>> mEdges;
};

/// What of the convex ring `ring` lies inside `triangle`, a ring itself, or fewer than three
/// points when nothing does.
[[nodiscard]] std::vector<FlatPoint> CutToTriangle(std::span<const FlatPoint> ring,
                                                   const std::array<FlatPoint, 3>& triangle);

/// A point of a side of a roof, in metres: across along the eaves from the edge's start, in from
/// the wall, and up from the ground.
struct SidePoint {
    double mAcrossM = 0.0;
    double mInM = 0.0;
    double mUpM = 0.0;
};

/// The plane of a slope of a roof: its height over the point mAt, and how much it rises for each
/// metre across and in, seen from above.
struct Plane {
    FlatPoint mAt;
    double mUpM = 0.0;
    double mRiseAcross = 0.0;
    double mRiseIn = 0.0;

    /// Its height over `point`, across and in, in metres.
    [[nodiscard]] double UpAt(const FlatPoint& point) const noexcept {
        return mUpM + (mRiseAcross * (point.mX - mAt.mX)) + (mRiseIn * (point.mY - mAt.mY));
    }
};

/// The side of a roof above one edge, seen from above with x across and y in: its slopes, each a
/// flat ring with its plane.
class RoofSide {
public:
    /// Adds a slope whose corners, counter-clockwise as seen from above, are `points`. `lower`
    /// says whether it is the first slope above the edge, and not a second one. A slope without an
    /// area seen from above is left out.
    void Add(std::span<const SidePoint> points, bool lower);

    /// Call it after the last Add.
    void Finish();

    /// How far its furthest point lies from the wall, in metres, or 0 when it has no slope.
    [[nodiscard]] double DepthM() const noexcept { return mDepthM; }

    /// Its slopes, and the first ones only.
    [[nodiscard]] const FlatRings& All() const noexcept { return mAll; }
    [[nodiscard]] const FlatRings& Lower() const noexcept { return mLower; }

    /// How far in the first slopes begin and end, in metres.
    [[nodiscard]] double LowerFromM() const noexcept { return mLowerFromM; }
    [[nodiscard]] double LowerToM() const noexcept { return mLowerToM; }

    /// The plane of its first slope, or none when it has none.
    [[nodiscard]] std::optional<Plane> LowerPlane() const;

    /// Its height over `point`, or none when the point isn't on this side.
    [[nodiscard]] std::optional<double> UpAt(const FlatPoint& point) const;

    /// The smallest `in` from `fromInM` on at which the side is `upM` high, `acrossM` across, or
    /// none when it isn't on this side.
    [[nodiscard]] std::optional<double> MeetAt(double acrossM, double fromInM, double upM) const;

    /// The point of the side `acrossM` across that lies furthest in, the highest of several, or
    /// none when the side isn't there.
    [[nodiscard]] std::optional<SidePoint> FurthestAt(double acrossM) const;

private:
    struct Slope {
        std::vector<FlatPoint> mRing;
        Plane mPlane;
        bool mLower = false;
    };

    std::vector<Slope> mSlopes;
    FlatRings mAll;
    FlatRings mLower;
    double mDepthM = 0.0;
    double mLowerFromM = 0.0;
    double mLowerToM = 0.0;
};

} // namespace CityGrammar::Detail
