#include "Facades/Bay.hpp"

#include "Basics/Assert.hpp"
#include "Facades/Facade.hpp"
#include "Facades/FacadeShapes.hpp"
#include "Rules/Colours.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <span>
#include <utility>
#include <vector>

namespace CityGrammar::Detail {

namespace {

// The sizes of the parts of a bay, in metres: how far its walls end below the top of its piece
// under a pointed roof, how far below them its foot meets, what its windows leave free beside them,
// their widest, and how far below the end of the walls they end at least.
constexpr double kWallsBelowTopM = 0.5;
constexpr double kFootBelowM = 0.4;
constexpr double kWindowFreeM = 0.12;
constexpr double kWidestWindowM = 1.7;
constexpr double kWindowBelowWallsM = 0.15;
// The strips of the level `full`: how high each is, and how far the upper and the lower one stick
// out.
constexpr double kStripHeightM = 0.15;
constexpr double kUpperStripOutM = 0.12;
constexpr double kLowerStripOutM = 0.08;

// A point or a direction seen from above, in metres in a wall's frame: along it and out.
struct AlongOutPoint {
    double mAlongM = 0.0;
    double mOutM = 0.0;
};

AlongOutPoint Minus(const AlongOutPoint& a, const AlongOutPoint& b) noexcept {
    return {.mAlongM = a.mAlongM - b.mAlongM, .mOutM = a.mOutM - b.mOutM};
}

double Dot(const AlongOutPoint& a, const AlongOutPoint& b) noexcept {
    return (a.mAlongM * b.mAlongM) + (a.mOutM * b.mOutM);
}

double Length(const AlongOutPoint& vector) noexcept {
    return std::sqrt(Dot(vector, vector));
}

WallPoint At(const AlongOutPoint& point, double upM) noexcept {
    return {.mAlongM = point.mAlongM, .mUpM = upM, .mOutM = point.mOutM};
}

// A straight line seen from above: the points whose dot product with mNormal, of unit length, is
// mOffsetM, in metres.
struct AlongOutLine {
    AlongOutPoint mNormal;
    double mOffsetM = 0.0;
};

// Where two lines that aren't parallel cross.
AlongOutPoint Crossing(const AlongOutLine& first, const AlongOutLine& second) noexcept {
    const AlongOutPoint& a = first.mNormal;
    const AlongOutPoint& b = second.mNormal;
    const double determinant = (a.mAlongM * b.mOutM) - (a.mOutM * b.mAlongM);
    CITY_GRAMMAR_ASSERT(determinant != 0.0, "the lines cross");
    return {.mAlongM = ((first.mOffsetM * b.mOutM) - (second.mOffsetM * a.mOutM)) / determinant,
            .mOutM = ((a.mAlongM * second.mOffsetM) - (b.mAlongM * first.mOffsetM)) / determinant};
}

// One of the three walls of a bay, seen from above: from its left end to its right one, as seen
// from outside.
struct BayWall {
    AlongOutPoint mStart;
    AlongOutPoint mEnd;
    // Along it, and out of the bay, both of unit length.
    AlongOutPoint mAlong;
    AlongOutPoint mOut;
    double mLengthM = 0.0;
};

BayWall WallFrom(const AlongOutPoint& start, const AlongOutPoint& end) noexcept {
    const AlongOutPoint vector = Minus(end, start);
    const double lengthM = Length(vector);
    const AlongOutPoint along{.mAlongM = vector.mAlongM / lengthM, .mOutM = vector.mOutM / lengthM};
    // Out is to the right of the way along, as the wall's own out is of its along.
    return {.mStart = start,
            .mEnd = end,
            .mAlong = along,
            .mOut = {.mAlongM = -along.mOutM, .mOutM = along.mAlongM},
            .mLengthM = lengthM};
}

WallPoint Cross(const WallPoint& a, const WallPoint& b) noexcept {
    return {.mAlongM = (a.mUpM * b.mOutM) - (a.mOutM * b.mUpM),
            .mUpM = (a.mOutM * b.mAlongM) - (a.mAlongM * b.mOutM),
            .mOutM = (a.mAlongM * b.mUpM) - (a.mUpM * b.mAlongM)};
}

WallPoint Between(const WallPoint& from, const WallPoint& to) noexcept {
    return {.mAlongM = to.mAlongM - from.mAlongM,
            .mUpM = to.mUpM - from.mUpM,
            .mOutM = to.mOutM - from.mOutM};
}

double Dot(const WallPoint& a, const WallPoint& b) noexcept {
    return (a.mAlongM * b.mAlongM) + (a.mUpM * b.mUpM) + (a.mOutM * b.mOutM);
}

// The opening of a window on one wall of a bay, in metres: along that wall from its start, and up.
struct BayWindow {
    double mLeftM = 0.0;
    double mRightM = 0.0;
    double mBottomM = 0.0;
    double mTopM = 0.0;
};

// The bay in one piece: its outline and heights, and the faces it makes.
class BayMaker {
public:
    BayMaker(const ShapeSettings& settings, BayRoof roof, std::vector<FrameFace>& faces) noexcept
        : mSettings(settings), mRoof(roof), mFaces(faces) {}

    void Make(const ShapePiece& piece, std::span<const double> upperFloorsM) {
        if (upperFloorsM.empty()) {
            return;
        }
        const double widthM = std::min(piece.mRightM - piece.mLeftM, kWidestBayM);
        if (!(kNarrowestBayM - widthM <= kLimitRoundingM)) {
            return;
        }
        const double middleM = (piece.mLeftM + piece.mRightM) / 2.0;
        const double leftM = middleM - (widthM / 2.0);
        const double rightM = middleM + (widthM / 2.0);
        mBottomM = std::max(upperFloorsM.front(), piece.mBottomM);
        const bool flat = mRoof == BayRoof::Flat;
        mTopM = flat ? piece.mTopM : piece.mTopM - kWallsBelowTopM;
        if (mTopM - mBottomM < kLeastFaceSideM) {
            return;
        }
        mCorners = {AlongOutPoint{.mAlongM = leftM, .mOutM = 0.0},
                    AlongOutPoint{.mAlongM = leftM + kBaySideInM, .mOutM = kBayDepthM},
                    AlongOutPoint{.mAlongM = rightM - kBaySideInM, .mOutM = kBayDepthM},
                    AlongOutPoint{.mAlongM = rightM, .mOutM = 0.0}};
        for (std::size_t i = 0; i < 3; ++i) {
            mWalls.at(i) = WallFrom(mCorners.at(i), mCorners.at(i + 1));
        }
        if (WindowsOf(mWalls[1], upperFloorsM).empty()) {
            return;
        }
        const bool full = mSettings.mDetail == LevelOfDetail::Full;
        const std::size_t wallColour = mSettings.mLook.mWallColour;
        const std::size_t trim = ColourIndex("light_trim");
        for (const BayWall& wall : mWalls) {
            AddFace(wallColour,
                    {At(wall.mStart, mBottomM), At(wall.mEnd, mBottomM), At(wall.mEnd, mTopM),
                     At(wall.mStart, mTopM)},
                    At(wall.mOut, 0.0));
        }
        std::array<AlongOutPoint, 4> roofFrom = mCorners;
        std::array<AlongOutPoint, 4> footFrom = mCorners;
        if (full) {
            roofFrom = Outline(kUpperStripOutM);
            footFrom = Outline(kLowerStripOutM);
            // The top of the upper strip lies under the roof, and the bottom of the lower one on
            // the foot, so neither is seen.
            AddStrip(trim, roofFrom, mTopM - kStripHeightM, mTopM, false);
            AddStrip(trim, footFrom, mBottomM, mBottomM + kStripHeightM, true);
        }
        const AlongOutPoint tip{.mAlongM = middleM, .mOutM = 0.0};
        if (flat) {
            AddFace(mSettings.mLook.mRoofColour,
                    {At(roofFrom[0], mTopM), At(roofFrom[1], mTopM), At(roofFrom[2], mTopM),
                     At(roofFrom[3], mTopM)},
                    WallPoint{.mAlongM = 0.0, .mUpM = 1.0, .mOutM = 0.0});
        } else {
            AddPointed(mSettings.mLook.mRoofColour, roofFrom, mTopM, At(tip, piece.mTopM), true);
        }
        AddPointed(trim, footFrom, mBottomM, At(tip, mBottomM - kFootBelowM), false);
        for (const BayWall& wall : mWalls) {
            for (const BayWindow& window : WindowsOf(wall, upperFloorsM)) {
                AddWindow(wall, window);
            }
        }
    }

private:
    // The windows of `wall`, one in each storey whose floor `upperFloorsM` holds and in which it
    // fits between the bottom and the top of the walls: from the left to the right and from the
    // bottom to the top, in metres along the wall from its start and up.
    [[nodiscard]] std::vector<BayWindow> WindowsOf(const BayWall& wall,
                                                   std::span<const double> upperFloorsM) const {
        std::vector<BayWindow> windows;
        const double widthM = std::min(kWidestWindowM, wall.mLengthM - (2.0 * kWindowFreeM));
        if (widthM < kLeastFaceSideM) {
            return windows;
        }
        const double heightM = mSettings.mLook.mWindowHeightM;
        for (const double floorM : upperFloorsM) {
            const double bottomM = floorM + mSettings.mLook.mWindowSillM;
            const double topM = bottomM + heightM;
            if (mBottomM - bottomM <= kLimitRoundingM &&
                topM - (mTopM - kWindowBelowWallsM) <= kLimitRoundingM) {
                windows.push_back(BayWindow{.mLeftM = (wall.mLengthM - widthM) / 2.0,
                                            .mRightM = (wall.mLengthM + widthM) / 2.0,
                                            .mBottomM = bottomM,
                                            .mTopM = topM});
            }
        }
        return windows;
    }

    // The outline of the bay grown by `byM` on its three walls, seen from above: where the grown
    // sides meet the wall, and the corners between them.
    [[nodiscard]] std::array<AlongOutPoint, 4> Outline(double byM) const noexcept {
        const AlongOutLine wallLine{.mNormal = {.mAlongM = 0.0, .mOutM = 1.0}, .mOffsetM = 0.0};
        std::array<AlongOutLine, 3> grown{};
        for (std::size_t i = 0; i < 3; ++i) {
            const BayWall& wall = mWalls.at(i);
            grown.at(i) = {.mNormal = wall.mOut, .mOffsetM = Dot(wall.mOut, wall.mStart) + byM};
        }
        return {Crossing(wallLine, grown[0]), Crossing(grown[0], grown[1]),
                Crossing(grown[1], grown[2]), Crossing(grown[2], wallLine)};
    }

    // A strip of `colour` from `bottomM` to `topM` round the three walls, out to `outline`: its
    // outer faces and its bottom, or with `withTop` its top instead.
    void AddStrip(std::size_t colour, const std::array<AlongOutPoint, 4>& outline, double bottomM,
                  double topM, bool withTop) {
        const double levelM = withTop ? topM : bottomM;
        const WallPoint level{.mAlongM = 0.0, .mUpM = withTop ? 1.0 : -1.0, .mOutM = 0.0};
        for (std::size_t i = 0; i < 3; ++i) {
            const AlongOutPoint& start = outline.at(i);
            const AlongOutPoint& end = outline.at(i + 1);
            AddFace(colour, {At(start, bottomM), At(end, bottomM), At(end, topM), At(start, topM)},
                    At(mWalls.at(i).mOut, 0.0));
            AddFace(colour,
                    {At(mCorners.at(i), levelM), At(mCorners.at(i + 1), levelM), At(end, levelM),
                     At(start, levelM)},
                    level);
        }
    }

    // Three triangles of `colour` from the edges of `outline`, at `levelM`, to `tip`, which look
    // up with `upwards` and else down.
    void AddPointed(std::size_t colour, const std::array<AlongOutPoint, 4>& outline, double levelM,
                    const WallPoint& tip, bool upwards) {
        for (std::size_t i = 0; i < 3; ++i) {
            const WallPoint start = At(outline.at(i), levelM);
            const WallPoint end = At(outline.at(i + 1), levelM);
            WallPoint normal = Cross(Between(start, end), Between(start, tip));
            const double length = std::sqrt(Dot(normal, normal));
            const double sign = (normal.mUpM > 0.0) == upwards ? 1.0 : -1.0;
            normal = {.mAlongM = sign * normal.mAlongM / length,
                      .mUpM = sign * normal.mUpM / length,
                      .mOutM = sign * normal.mOutM / length};
            AddFace(colour, {start, end, tip}, normal);
        }
    }

    // The faces of a window over `window` on `wall`, as AddWindowAt makes them on a wall of its
    // own, turned onto the bay's wall.
    void AddWindow(const BayWall& wall, const BayWindow& window) {
        std::vector<ShapeFace> made;
        AddWindowAt(window.mLeftM, window.mRightM, window.mBottomM, window.mTopM, mSettings, made);
        for (const ShapeFace& face : made) {
            CITY_GRAMMAR_ASSERT(face.mSide == FaceSide::Front, "a window only looks out");
            std::vector<WallPoint> corners;
            for (const WallPoint& corner : face.mCorners) {
                corners.push_back(
                    {.mAlongM = wall.mStart.mAlongM + (corner.mAlongM * wall.mAlong.mAlongM) +
                                (corner.mOutM * wall.mOut.mAlongM),
                     .mUpM = corner.mUpM,
                     .mOutM = wall.mStart.mOutM + (corner.mAlongM * wall.mAlong.mOutM) +
                              (corner.mOutM * wall.mOut.mOutM)});
            }
            mFaces.push_back(FrameFace{.mColour = face.mColour,
                                       .mCorners = std::move(corners),
                                       .mNormal = At(wall.mOut, 0.0)});
        }
    }

    // A face of `colour` over the convex `corners` that looks the way `normal` does, which turns
    // the corners round when they go clockwise around it.
    void AddFace(std::size_t colour, std::vector<WallPoint> corners, const WallPoint& normal) {
        const WallPoint turn =
            Cross(Between(corners[0], corners[1]), Between(corners[0], corners[2]));
        if (Dot(turn, normal) < 0.0) {
            std::ranges::reverse(corners);
        }
        mFaces.push_back(
            FrameFace{.mColour = colour, .mCorners = std::move(corners), .mNormal = normal});
    }

    const ShapeSettings& mSettings;
    BayRoof mRoof;
    std::vector<FrameFace>& mFaces;
    // From its left corner on the wall round to its right one, seen from above.
    std::array<AlongOutPoint, 4> mCorners{};
    std::array<BayWall, 3> mWalls{};
    // Where its walls begin and end, above the ground.
    double mBottomM = 0.0;
    double mTopM = 0.0;
};

} // namespace

void AddBay(const ShapePiece& piece, std::span<const double> upperFloorsM,
            const ShapeSettings& settings, BayRoof roof, std::vector<FrameFace>& faces) {
    BayMaker(settings, roof, faces).Make(piece, upperFloorsM);
}

} // namespace CityGrammar::Detail
