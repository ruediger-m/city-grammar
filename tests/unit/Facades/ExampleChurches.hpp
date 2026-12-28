#pragma once

#include "Facades/Church.hpp"
#include "Geometry/Grid.hpp"
#include "Rules/BuildingLook.hpp"
#include "Rules/Colours.hpp"
#include "Rules/RuleFile.hpp"

#include <array>
#include <cmath>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

// The churches of the tests, made of the outlines that the comment of Placement/Placement.hpp
// describes, along the east or turned, and the town hall that gets a turret.
namespace ExampleChurches {

using CityGrammar::Detail::BuildingLook;
using CityGrammar::Detail::Church;
using CityGrammar::Detail::GridPoint;
using CityGrammar::Detail::MetresToGu;
using CityGrammar::Detail::Ring;
using CityGrammar::Detail::TowerTop;

/// The four tops, in the order of TowerTop.
inline constexpr std::array<TowerTop, 4> kTops = {TowerTop::SaddleRoof, TowerTop::Pyramid,
                                                  TowerTop::Onion, TowerTop::Spire};

inline std::string NameOf(TowerTop top) {
    return std::string(CityGrammar::Detail::TowerTopNames()[static_cast<std::size_t>(top)]);
}

inline std::size_t Colour(std::string_view name) {
    return CityGrammar::Detail::FindColour(name).value_or(0);
}

/// The colours of the test churches: no two the same, so each part can be told by its colour.
inline BuildingLook Look() {
    BuildingLook look;
    look.mWallColour = Colour("cream");
    look.mGroundFloorColour = Colour("cream");
    look.mRoofColour = Colour("red");
    look.mUpperRoofColour = Colour("copper");
    look.mFrameColour = Colour("white_frame");
    return look;
}

/// Where a church lies: its middle on the grid, in grid units, and the turn of its long axis from
/// the east, as a cosine and a sine.
struct Placing {
    GridPoint mMiddle = {};
    double mCosine = 1.0;
    double mSine = 0.0;
    /// The zero point, relative to the middle, in grid units.
    GridPoint mZeroFromMiddle = {};
};

/// Turned by 45 degrees, counter-clockwise.
inline Placing Turned45() {
    const double half = std::sqrt(0.5);
    return {.mMiddle = {}, .mCosine = half, .mSine = half, .mZeroFromMiddle = {}};
}

/// Far from the Settlement's origin, and 1,500 m east and 1,200 m south of its zero point.
inline Placing FarFromZero() {
    return {
        .mMiddle = {.mEast = std::int64_t{900'000} * 1024, .mNorth = std::int64_t{-700'000} * 1024},
        .mCosine = 1.0,
        .mSine = 0.0,
        .mZeroFromMiddle = {.mEast = std::int64_t{-1500} * 1024,
                            .mNorth = std::int64_t{1200} * 1024}};
}

/// The grid point at `alongM` along the church and `leftM` to its left of its middle.
inline GridPoint At(const Placing& placing, double alongM, double leftM) {
    return {.mEast = placing.mMiddle.mEast +
                     MetresToGu((alongM * placing.mCosine) - (leftM * placing.mSine)),
            .mNorth = placing.mMiddle.mNorth +
                      MetresToGu((alongM * placing.mSine) + (leftM * placing.mCosine))};
}

/// A rectangle from `fromM` to `toM` along the church, `rightM` to `leftM` across it,
/// counter-clockwise.
inline Ring Rectangle(const Placing& placing, double fromM, double toM, double rightM,
                      double leftM) {
    return {At(placing, fromM, rightM), At(placing, toM, rightM), At(placing, toM, leftM),
            At(placing, fromM, leftM)};
}

/// The church that Placement makes of width B and length L, as its comment says, but with a tower
/// of side `towerM`: the tower from -L/2, the nave with its choir of 8 corners with w = 0.36B, and
/// from 40 m on two arms from 0.08L to 0.08L + 0.42B, from w to B/2.
inline Church PlacementChurch(double lengthM, double widthM, double towerHeightM, TowerTop top,
                              const Placing& placing = {}, double towerM = 9.6) {
    const double l = lengthM / 2.0;
    const double w = 0.36 * widthM;
    Church church;
    church.mTower = Rectangle(placing, -l, -l + towerM, -towerM / 2.0, towerM / 2.0);
    church.mNaveAndChoir = {At(placing, -l + towerM, -w),    At(placing, l - 7.0, -w),
                            At(placing, l - 7.0, -0.75 * w), At(placing, l, -0.6 * w),
                            At(placing, l, 0.6 * w),         At(placing, l - 7.0, 0.75 * w),
                            At(placing, l - 7.0, w),         At(placing, -l + towerM, w)};
    if (lengthM >= 40.0) {
        const double from = 0.08 * lengthM;
        const double to = from + (0.42 * widthM);
        church.mArms = {Rectangle(placing, from, to, -widthM / 2.0, -w),
                        Rectangle(placing, from, to, w, widthM / 2.0)};
    }
    church.mTowerHeightM = towerHeightM;
    church.mTop = top;
    church.mLook = Look();
    church.mZero = {.mEast = placing.mMiddle.mEast + placing.mZeroFromMiddle.mEast,
                    .mNorth = placing.mMiddle.mNorth + placing.mZeroFromMiddle.mNorth};
    return church;
}

/// The church of 50 x 26 m with a tower of 37 m.
inline Church LargeChurch(TowerTop top, const Placing& placing = {}) {
    return PlacementChurch(50.0, 26.0, 37.0, top, placing);
}

/// The church of 45 x 20 m with a tower of 30 m.
inline Church TownChurch(TowerTop top) {
    return PlacementChurch(45.0, 20.0, 30.0, top);
}

/// A village church of 26 x 12 m with a tower of 5.8 x 5.8 m, 14.5 m high, and no arms.
inline Church VillageChurch(TowerTop top) {
    return PlacementChurch(26.0, 12.0, 14.5, top, {}, 5.8);
}

/// The churches of the GLB file: the three above with each top.
struct Named {
    std::string mName;
    Church mChurch;
};

inline std::vector<Named> All() {
    std::vector<Named> churches;
    for (const TowerTop top : kTops) {
        churches.push_back({"50 x 26 m, tower 37 m, " + NameOf(top), LargeChurch(top)});
        churches.push_back({"45 x 20 m, tower 30 m, " + NameOf(top), TownChurch(top)});
        churches.push_back({"village, tower 14.5 m, " + NameOf(top), VillageChurch(top)});
    }
    return churches;
}

} // namespace ExampleChurches
