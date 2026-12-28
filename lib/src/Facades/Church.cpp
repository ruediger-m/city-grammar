#include "Facades/Church.hpp"

#include "Basics/Assert.hpp"
#include "Buildings/BuildingMesh.hpp"
#include "Facades/Facade.hpp"
#include "Facades/FacadeShapes.hpp"
#include "Facades/Solids.hpp"
#include "Facades/SurfaceRules.hpp"
#include "Geometry/Grid.hpp"
#include "Geometry/Int128.hpp"
#include "Geometry/Predicates.hpp"
#include "Roofs/RoofProfiles.hpp"
#include "Rules/RuleFile.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <span>
#include <tuple>
#include <utility>
#include <vector>

namespace CityGrammar::Detail {

namespace {

// The sizes of a church, in metres, or as shares, as the ticket's tables give them.

// The towers whose nave has walls of a height of its own, and those heights.
constexpr std::array<std::array<double, 2>, 3> kNaveWallsOfTower = {
    {{14.5, 6.0}, {30.0, 11.5}, {37.0, 14.0}}};
// The nave's walls of any other tower, as a share of its height.
constexpr double kNaveWallsShare = 0.4;
// The slopes of the nave's roof, those of the choir and the arms as parts of it, and the choir's
// walls as a share of the nave's.
constexpr double kVillageNaveSlope = 1.15;
constexpr double kNaveSlope = 1.3;
constexpr double kArmsSlopeShare = 1.15;
constexpr double kChoirWallsShare = 0.8;

// The tops of the tower, as parts of a, half its side: the slopes and the tips.
constexpr double kSaddleRoofSlope = 1.6;
constexpr double kVillagePyramid = 3.0;
constexpr double kPyramid = 3.4;
constexpr double kOnionHipSlope = 0.5;
constexpr double kOnionTip = 4.3;
constexpr double kSpireHipSlope = 0.9;
constexpr double kSpireTip = 4.4;
constexpr double kGruenderzeitSpireTip = 5.2;
// The radius of the round forms is a part of this, times a.
constexpr double kLatheRadius = 1.08;
// The onion's rings, the radius and the height as parts, and the spire's below its tip.
constexpr std::array<LatheRing, 10> kOnionRings = {{{0.72, 0.0},
                                                    {0.72, 0.25},
                                                    {0.74, 0.75},
                                                    {0.98, 1.15},
                                                    {0.92, 1.55},
                                                    {0.5, 2.0},
                                                    {0.3, 2.3},
                                                    {0.3, 2.75},
                                                    {0.4, 2.95},
                                                    {0.3, 3.2}}};
constexpr std::array<LatheRing, 2> kSpireRings = {{{0.98, 0.0}, {0.8, 0.8}}};
// The four gables: how far from the corners, and their height and that of their roof in the middle
// as shares of the side.
constexpr double kGableCornerM = 0.3;
constexpr double kGableShare = 0.75;
constexpr double kGableRoofShare = 0.8;
// The corner towers: their half side, how far their middle lies from the corner to the middle of
// the tower, where they begin as a share of the tower's height, how far above its walls they go,
// and the slope of their pyramid.
constexpr double kCornerTowerHalfM = 0.55;
constexpr double kCornerTowerInShare = 0.12;
constexpr double kCornerTowerFromShare = 0.9;
constexpr double kCornerTowerAboveM = 2.2;
constexpr double kCornerTowerSlope = 5.0;
// The cross: half its thickness, where it begins below the tip and ends above it, half its arm,
// and where the arm begins above the tip.
constexpr double kCrossHalfM = 0.05;
constexpr double kCrossBelowM = 0.3;
constexpr double kCrossAboveM = 1.6;
constexpr double kCrossArmHalfM = 0.5;
constexpr double kCrossArmM = 0.9;
// The bands round the tower: where, as shares of its height, how high and how far out.
constexpr std::array<double, 3> kBandShares = {0.36, 0.7, 0.985};
constexpr double kBandM = 0.3;
constexpr double kBandOutM = 0.15;

// Windows: their arches, how far a border reaches and how far each lies in front of the wall.
constexpr double kRoundArchShare = 0.5;
constexpr double kPointedArchShare = 0.85;
constexpr double kBorderM = 0.18;
constexpr double kBorderOutM = 0.03;
constexpr double kWindowPaneOutM = 0.05;
constexpr double kSimplerPaneOutM = 0.03;
// The least a window leaves to the corner of its wall.
constexpr double kCornerGapM = 0.2;
// The nave's windows: the shortest piece, where they begin and how high they are as shares of the
// walls, and their width.
constexpr double kVillageNavePieceM = 4.2;
constexpr double kNavePieceM = 5.2;
constexpr double kNaveWindowFromShare = 0.28;
constexpr double kVillageNaveWindowShare = 0.43;
constexpr double kNaveWindowShare = 0.57;
constexpr double kVillageNaveWindowM = 1.1;
constexpr double kNaveWindowM = 1.9;
// The arms' windows.
constexpr double kArmsWindowM = 3.4;
constexpr double kArmsWindowWallShare = 1.0 / 3.0;
constexpr double kArmsWindowFromShare = 0.28;
constexpr double kArmsWindowShare = 0.68;
// The choir's windows, with heights as shares of the nave's walls.
constexpr double kChoirPieceM = 2.4;
constexpr double kVillageChoirWindowM = 1.1;
constexpr double kChoirWindowM = 1.3;
constexpr double kChoirWindowFromShare = 0.25;
constexpr double kChoirWindowShare = 0.42;
// The tower's windows, with heights as shares of its own: at the bells and below them.
constexpr double kTwoWindowsSideM = 7.0;
constexpr double kBellsFromShare = 0.76;
constexpr double kBellsShare = 0.16;
constexpr double kBellsWindowM = 1.1;
constexpr double kBellsTwoWindowsM = 1.4;
constexpr std::array<double, 2> kTwoWindowsAt = {0.3, 0.7};
constexpr double kBelowBellsFromShare = 0.48;
constexpr double kBelowBellsShare = 0.1;
constexpr double kBelowBellsWindowM = 0.9;
constexpr double kBelowBellsWideWindowM = 1.3;
// The door: its width, its height as a part of that, its border and how far each lies out.
constexpr double kVillageDoorM = 1.7;
constexpr double kDoorM = 2.8;
constexpr double kDoorHeightShare = 1.7;
constexpr double kDoorBorderM = 0.3;
constexpr double kDoorOutM = 0.08;
constexpr double kDoorBorderOutM = 0.04;
// Buttresses: half their width, how far out, and how high as a share of the windows.
constexpr double kButtressHalfM = 0.4;
constexpr double kButtressOutM = 0.9;
constexpr double kButtressShare = 0.8;

// How far a point may lie off the line between its neighbours, in grid units, and still lie on it:
// a ring turned on the grid is rounded by up to half a unit at each point.
constexpr std::int64_t kOnLineGu = 2;
// How much the sides of a square tower may differ in length, in grid units: each of its corners
// may be rounded by half a unit either way.
constexpr std::int64_t kSquareGu = 2;
// How much of a unit vector a direction must share with another to run along it.
constexpr double kAlongShare = 0.5;

double Dot(const GroundPoint& a, const GroundPoint& b) noexcept {
    return (a.mEast * b.mEast) + (a.mNorth * b.mNorth);
}

GroundPoint Minus(const GroundPoint& a, const GroundPoint& b) noexcept {
    return {.mEast = a.mEast - b.mEast, .mNorth = a.mNorth - b.mNorth};
}

GroundPoint Unit(const GroundPoint& v) noexcept {
    const double length = std::sqrt(Dot(v, v));
    CITY_GRAMMAR_ASSERT(length > 0.0, "a direction has a length");
    return {.mEast = v.mEast / length, .mNorth = v.mNorth / length};
}

// The direction turned left by a right angle.
GroundPoint Left(const GroundPoint& v) noexcept {
    return {.mEast = -v.mNorth, .mNorth = v.mEast};
}

// The point `alongM` along `u` and `leftM` along `n` from `origin`.
GroundPoint Offset(const GroundPoint& origin, const GroundPoint& u, double alongM,
                   const GroundPoint& n, double leftM) noexcept {
    return {.mEast = origin.mEast + (alongM * u.mEast) + (leftM * n.mEast),
            .mNorth = origin.mNorth + (alongM * u.mNorth) + (leftM * n.mNorth)};
}

// The ring without the points that lie on the line between their neighbours, up to kOnLineGu,
// decided exactly in whole numbers, as the coding conventions ask of grid points: the distance is
// |twice the area| / |chord|, compared as squares. Twice the area is at most 2^62 and the chord's
// squared length at most 2^63, so both sides stay below 2^127.
Ring WithoutPointsOnLines(Ring ring) {
    bool removed = true;
    while (removed && ring.size() > 3) {
        removed = false;
        for (std::size_t i = 0; i < ring.size(); ++i) {
            const GridPoint& before = ring[(i + ring.size() - 1) % ring.size()];
            const GridPoint& after = ring[(i + 1) % ring.size()];
            const std::int64_t east = after.mEast - before.mEast;
            const std::int64_t north = after.mNorth - before.mNorth;
            const std::int64_t twiceArea = TwiceSignedArea(before, ring[i], after);
            const Int128 squaredChord = Multiply(east, east) + Multiply(north, north);
            if (Multiply(twiceArea, twiceArea) <= Int128{kOnLineGu * kOnLineGu} * squaredChord) {
                ring.erase(ring.begin() + static_cast<std::ptrdiff_t>(i));
                removed = true;
                break;
            }
        }
    }
    return ring;
}

// How many pieces of at least `pieceM` a wall of `lengthM` has room for. One that is too short by
// up to kFacadeRoundingGu still fits, as for the rules of facades: the wall's ends are rounded to
// the grid, so a wall of whole pieces would otherwise lose one at some angles.
std::size_t PieceCountOf(double lengthM, double pieceM) noexcept {
    return static_cast<std::size_t>(std::floor((lengthM + GuToMetres(kFacadeRoundingGu)) / pieceM));
}

// What the size of a church makes different.
enum class ChurchSize : std::uint8_t { Village, OldTown, Gruenderzeit };

ChurchSize SizeOf(double towerHeightM) noexcept {
    if (towerHeightM < kTownChurchM) {
        return ChurchSize::Village;
    }
    return towerHeightM < kGruenderzeitChurchM ? ChurchSize::OldTown : ChurchSize::Gruenderzeit;
}

// The colours that a church has of its own.
struct ChurchColours {
    std::size_t mGlass = ColourIndex("glass");
    std::size_t mLightTrim = ColourIndex("light_trim");
    std::size_t mDoor = ColourIndex("door");
    std::size_t mGold = ColourIndex("gold");
};

const ChurchColours& ChurchColoursOf() noexcept {
    static const ChurchColours sColours;
    return sColours;
}

// Builds the bodies of one church.
class ChurchMaker {
public:
    ChurchMaker(const Church& church, LevelOfDetail detail)
        : mChurch(church), mDetail(detail), mSize(SizeOf(church.mTowerHeightM)),
          mNaveWallsM(NaveWallsM(church.mTowerHeightM)),
          mNaveSlope(mSize == ChurchSize::Village ? kVillageNaveSlope : kNaveSlope) {
        FindTowerFrame();
    }

    std::vector<ChurchBody> Make() {
        MakeNaveAndChoir();
        MakeArms();
        MakeTower();
        if (mDetail != LevelOfDetail::WallsAndRoofs) {
            AddNaveWindows();
            AddArmsWindows();
            AddChoirWindows();
            AddTowerWindowsAndDoor();
        }
        std::ranges::stable_sort(mBodies, {}, &ChurchBody::mPart);
        return std::move(mBodies);
    }

private:
    [[nodiscard]] bool Full() const noexcept { return mDetail == LevelOfDetail::Full; }
    [[nodiscard]] bool Village() const noexcept { return mSize == ChurchSize::Village; }

    [[nodiscard]] GroundPoint FlatOf(const GridPoint& point) const noexcept {
        return {.mEast = GuToMetres(point.mEast - mChurch.mZero.mEast),
                .mNorth = GuToMetres(point.mNorth - mChurch.mZero.mNorth)};
    }

    // Where along the church a point lies, in metres from the middle of the tower.
    [[nodiscard]] double AlongChurch(const GroundPoint& point) const noexcept {
        return Dot(Minus(point, mTowerMiddle), mAlong);
    }

    // The middle of the tower, the direction along the church and half the tower's side, from the
    // averages of its opposite sides, so that the rounding of its corners mostly cancels.
    void FindTowerFrame() {
        const Ring& tower = mChurch.mTower;
        CITY_GRAMMAR_ASSERT(tower.size() == 4, "the tower has 4 corners");
        std::array<GroundPoint, 4> corners{};
        for (std::size_t i = 0; i < 4; ++i) {
            corners.at(i) = FlatOf(tower.at(i));
            mTowerMiddle.mEast += corners.at(i).mEast / 4.0;
            mTowerMiddle.mNorth += corners.at(i).mNorth / 4.0;
        }
        // The first and third sides run opposite ways, as do the second and fourth.
        const GroundPoint first =
            Minus(Minus(corners[1], corners[0]), Minus(corners[3], corners[2]));
        const GroundPoint second =
            Minus(Minus(corners[2], corners[1]), Minus(corners[0], corners[3]));
        // Sides that differ by the rounding of their corners only are as long, and their average
        // is nearest to the length before the rounding.
        const double firstM = std::sqrt(Dot(first, first)) / 2.0;
        const double secondM = std::sqrt(Dot(second, second)) / 2.0;
        mHalfSideM = std::abs(firstM - secondM) <= GuToMetres(kSquareGu)
                         ? (firstM + secondM) / 4.0
                         : std::min(firstM, secondM) / 2.0;
        // The second side runs to the left of the first.
        const GroundPoint firstUnit = Unit(first);
        const GroundPoint secondUnit = Unit(second);
        const GroundPoint axis = Unit({.mEast = firstUnit.mEast + secondUnit.mNorth,
                                       .mNorth = firstUnit.mNorth - secondUnit.mEast});
        // Along the church is the way along a side that points most to the nave.
        GroundPoint nave{};
        const Ring& outline = mChurch.mNaveAndChoir;
        for (const GridPoint& point : outline) {
            nave.mEast += FlatOf(point).mEast / static_cast<double>(outline.size());
            nave.mNorth += FlatOf(point).mNorth / static_cast<double>(outline.size());
        }
        const GroundPoint toNave = Minus(nave, mTowerMiddle);
        mAlong = axis;
        for (const GroundPoint& candidate :
             {Left(axis), Left(Left(axis)), Left(Left(Left(axis)))}) {
            if (Dot(candidate, toNave) > Dot(mAlong, toNave)) {
                mAlong = candidate;
            }
        }
        mAcross = Left(mAlong);
        mTowerSquare = {Offset(mTowerMiddle, mAlong, -mHalfSideM, mAcross, -mHalfSideM),
                        Offset(mTowerMiddle, mAlong, mHalfSideM, mAcross, -mHalfSideM),
                        Offset(mTowerMiddle, mAlong, mHalfSideM, mAcross, mHalfSideM),
                        Offset(mTowerMiddle, mAlong, -mHalfSideM, mAcross, mHalfSideM)};
    }

    // The building's mesh as a body.
    void AddBuilding(ChurchPart part, const Ring& outline, std::vector<EdgeSide> sides,
                     double eavesM, RoofKind roof, double slope) {
        const Building building{.mOutline = outline,
                                .mSides = std::move(sides),
                                .mWallBottomM = 0.0,
                                .mEavesM = eavesM,
                                .mRoof = roof,
                                .mSlope = slope,
                                .mParapetM = 0.0,
                                .mZero = mChurch.mZero};
        const BuildingMesh mesh = MakeBuildingMesh(building);
        mBodies.push_back(
            {.mPart = part,
             .mOn = part,
             .mClosed = true,
             .mFaces = FacesOf(mesh, mChurch.mLook.mWallColour, mChurch.mLook.mRoofColour)});
        for (std::size_t i = 0; i < outline.size(); ++i) {
            mWalls.push_back({.mPart = part,
                              .mWall = WallBetween(FlatOf(outline[i]),
                                                   FlatOf(outline[(i + 1) % outline.size()])),
                              .mShared = building.mSides[i] == EdgeSide::SharedWall});
        }
    }

    // Whether an edge of a ring runs along the church.
    [[nodiscard]] bool RunsAlong(const Ring& ring, std::size_t edge) const noexcept {
        const GroundPoint start = FlatOf(ring[edge]);
        const GroundPoint end = FlatOf(ring[(edge + 1) % ring.size()]);
        return std::abs(Dot(Unit(Minus(end, start)), mAlong)) >= kAlongShare;
    }

    void MakeNaveAndChoir() {
        const Ring& outline = mChurch.mNaveAndChoir;
        std::vector<std::size_t> inward;
        for (std::size_t i = 0; i < outline.size(); ++i) {
            if (Orientation(outline[(i + outline.size() - 1) % outline.size()], outline[i],
                            outline[(i + 1) % outline.size()]) < 0) {
                inward.push_back(i);
            }
        }
        Ring nave = outline;
        if (inward.size() == 2) {
            // The two ways round from one inward corner to the other, each closed by the line
            // between them.
            Ring first;
            Ring second;
            for (std::size_t i = inward[0]; i != inward[1]; i = (i + 1) % outline.size()) {
                first.push_back(outline[i]);
            }
            first.push_back(outline[inward[1]]);
            for (std::size_t i = inward[1]; i != inward[0]; i = (i + 1) % outline.size()) {
                second.push_back(outline[i]);
            }
            second.push_back(outline[inward[0]]);
            const auto nearness = [this](const Ring& ring) {
                double sum = 0.0;
                for (const GridPoint& point : ring) {
                    sum += AlongChurch(FlatOf(point));
                }
                return sum / static_cast<double>(ring.size());
            };
            const double firstM = nearness(first);
            const double secondM = nearness(second);
            const bool firstIsNave = firstM < secondM;
            nave = WithoutPointsOnLines(firstIsNave ? first : second);
            const Ring choir = WithoutPointsOnLines(firstIsNave ? second : first);
            // The choir's last edge closes it along the nave.
            std::vector<EdgeSide> sides(choir.size(), EdgeSide::Other);
            sides.back() = EdgeSide::SharedWall;
            AddBuilding(ChurchPart::Choir, choir, std::move(sides), kChoirWallsShare * mNaveWallsM,
                        RoofKind::Hipped, mNaveSlope);
        } else {
            nave = WithoutPointsOnLines(nave);
        }
        std::vector<EdgeSide> sides;
        for (std::size_t i = 0; i < nave.size(); ++i) {
            sides.push_back(RunsAlong(nave, i) ? EdgeSide::Other : EdgeSide::SharedWall);
        }
        AddBuilding(ChurchPart::Nave, nave, std::move(sides), mNaveWallsM, RoofKind::Gabled,
                    mNaveSlope);
    }

    void MakeArms() {
        if (mChurch.mArms.size() != 2) {
            return;
        }
        // The two corners of each arm furthest from the middle of the church, from the right arm
        // to the left one, counter-clockwise.
        std::vector<std::pair<double, GridPoint>> right;
        std::vector<std::pair<double, GridPoint>> left;
        for (const Ring& arm : mChurch.mArms) {
            std::vector<std::pair<double, GridPoint>> corners;
            for (const GridPoint& point : arm) {
                const GroundPoint at = Minus(FlatOf(point), mTowerMiddle);
                corners.emplace_back(Dot(at, mAcross), point);
            }
            // Ties, as between the two far corners of an arm along the grid, are broken by the
            // grid point, so that the order is total (ADR 0001).
            std::ranges::sort(corners, [](const auto& a, const auto& b) {
                return std::tuple(-std::abs(a.first), a.second.mEast, a.second.mNorth) <
                       std::tuple(-std::abs(b.first), b.second.mEast, b.second.mNorth);
            });
            corners.resize(2);
            (corners[0].first < 0.0 ? right : left) = corners;
        }
        Ring outline;
        const auto byAlong = [this](const auto& a, const auto& b) {
            return std::tuple(AlongChurch(FlatOf(a.second)), a.second.mEast, a.second.mNorth) <
                   std::tuple(AlongChurch(FlatOf(b.second)), b.second.mEast, b.second.mNorth);
        };
        std::ranges::sort(right, byAlong);
        std::ranges::sort(left, byAlong);
        CITY_GRAMMAR_ASSERT(right.size() == 2 && left.size() == 2,
                            "the arms lie on both sides of the nave");
        if (right.size() != 2 || left.size() != 2) {
            return;
        }
        outline = {right[0].second, right[1].second, left[1].second, left[0].second};
        std::vector<EdgeSide> sides;
        for (std::size_t i = 0; i < outline.size(); ++i) {
            sides.push_back(RunsAlong(outline, i) ? EdgeSide::SharedWall : EdgeSide::Other);
            mArmsFromM = std::min(mArmsFromM, AlongChurch(FlatOf(outline[i])));
            mArmsToM = std::max(mArmsToM, AlongChurch(FlatOf(outline[i])));
        }
        AddBuilding(ChurchPart::Arms, outline, std::move(sides), mNaveWallsM, RoofKind::Gabled,
                    kArmsSlopeShare * mNaveSlope);
    }

    [[nodiscard]] double TipAboveM() const noexcept {
        switch (mChurch.mTop) {
        case TowerTop::SaddleRoof:
            return kSaddleRoofSlope * mHalfSideM;
        case TowerTop::Pyramid:
            return (Village() ? kVillagePyramid : kPyramid) * mHalfSideM;
        case TowerTop::Onion:
            return kOnionTip * mHalfSideM;
        case TowerTop::Spire:
            return (mSize == ChurchSize::Gruenderzeit ? kGruenderzeitSpireTip : kSpireTip) *
                   mHalfSideM;
        }
        return 0.0;
    }

    [[nodiscard]] SpacePoint AboveMiddle(double upM) const noexcept {
        return {.mEast = mTowerMiddle.mEast, .mNorth = mTowerMiddle.mNorth, .mUp = upM};
    }

    void MakeTower() {
        const double topM = mChurch.mTowerHeightM;
        const double a = mHalfSideM;
        const std::size_t wall = mChurch.mLook.mWallColour;
        const std::size_t top = mChurch.mLook.mUpperRoofColour;
        ChurchBody tower{.mPart = ChurchPart::Tower, .mOn = ChurchPart::Tower};
        AddWalls(wall, mTowerSquare, 0.0, topM, tower.mFaces);
        const bool gables = mChurch.mTop == TowerTop::Spire && mSize == ChurchSize::Gruenderzeit;
        switch (mChurch.mTop) {
        case TowerTop::SaddleRoof: {
            const std::size_t roof = mChurch.mLook.mRoofColour;
            const auto at = [&](std::size_t i) {
                const GroundPoint& corner = mTowerSquare.at(i);
                return SpacePoint{corner.mEast, corner.mNorth, topM};
            };
            const double ridgeM = topM + (kSaddleRoofSlope * a);
            const GroundPoint backEnd = Offset(mTowerMiddle, mAlong, -a, mAcross, 0.0);
            const GroundPoint frontEnd = Offset(mTowerMiddle, mAlong, a, mAcross, 0.0);
            const SpacePoint back{backEnd.mEast, backEnd.mNorth, ridgeM};
            const SpacePoint front{frontEnd.mEast, frontEnd.mNorth, ridgeM};
            tower.mFaces.push_back(ConvexFace(roof, {at(0), at(1), front, back}));
            tower.mFaces.push_back(ConvexFace(roof, {at(2), at(3), back, front}));
            tower.mFaces.push_back(ConvexFace(wall, {at(1), at(2), front}));
            tower.mFaces.push_back(ConvexFace(wall, {at(3), at(0), back}));
            break;
        }
        case TowerTop::Pyramid:
            AddPyramid(top, mTowerSquare, topM, AboveMiddle(topM + TipAboveM()), tower.mFaces);
            break;
        case TowerTop::Onion:
            AddPyramid(top, mTowerSquare, topM, AboveMiddle(topM + (kOnionHipSlope * a)),
                       tower.mFaces);
            break;
        case TowerTop::Spire:
            if (gables) {
                std::vector<SpacePoint> flat;
                for (const GroundPoint& corner : mTowerSquare) {
                    flat.push_back({corner.mEast, corner.mNorth, topM});
                }
                tower.mFaces.push_back(ConvexFace(top, std::move(flat)));
            } else {
                AddPyramid(top, mTowerSquare, topM, AboveMiddle(topM + (kSpireHipSlope * a)),
                           tower.mFaces);
            }
            break;
        }
        mBodies.push_back(std::move(tower));
        if (mChurch.mTop == TowerTop::Onion || mChurch.mTop == TowerTop::Spire) {
            std::vector<LatheRing> rings;
            const auto ringsOf = [&](std::span<const LatheRing> parts) {
                for (const LatheRing& ring : parts) {
                    rings.push_back({.mRadiusM = ring.mRadiusM * kLatheRadius * a,
                                     .mUpM = topM + (ring.mUpM * a)});
                }
            };
            if (mChurch.mTop == TowerTop::Onion) {
                ringsOf(kOnionRings);
            } else {
                ringsOf(kSpireRings);
            }
            rings.push_back({.mRadiusM = 0.0, .mUpM = topM + TipAboveM()});
            ChurchBody round{.mPart = ChurchPart::TowerTop, .mOn = ChurchPart::TowerTop};
            AddLathe(top, mTowerMiddle, mAlong, rings, round.mFaces);
            mBodies.push_back(std::move(round));
        }
        if (gables) {
            MakeGables();
            if (Full()) {
                MakeCornerTowers();
            }
        }
        if (Full()) {
            MakeBands();
            if (mChurch.mTop != TowerTop::SaddleRoof) {
                MakeCross();
            }
        }
    }

    [[nodiscard]] std::array<BodyWall, 4> TowerWalls() const noexcept {
        std::array<BodyWall, 4> walls{};
        for (std::size_t i = 0; i < 4; ++i) {
            walls.at(i) = WallBetween(mTowerSquare.at(i), mTowerSquare.at((i + 1) % 4));
        }
        return walls;
    }

    void MakeGables() {
        const double topM = mChurch.mTowerHeightM;
        const double sideM = 2.0 * mHalfSideM;
        const SpacePoint middle = AboveMiddle(topM + (kGableRoofShare * sideM));
        const std::size_t wall = mChurch.mLook.mWallColour;
        const std::size_t roof = mChurch.mLook.mUpperRoofColour;
        const std::array<BodyWall, 4> walls = TowerWalls();
        ChurchBody gables{.mPart = ChurchPart::Gables, .mOn = ChurchPart::Gables};
        for (std::size_t i = 0; i < walls.size(); ++i) {
            const BodyWall& side = walls.at(i);
            const SpacePoint left = side.At(kGableCornerM, topM, 0.0);
            const SpacePoint right = side.At(sideM - kGableCornerM, topM, 0.0);
            const SpacePoint peak = side.At(sideM / 2.0, topM + (kGableShare * sideM), 0.0);
            const SpacePoint nextLeft =
                walls.at((i + 1) % walls.size()).At(kGableCornerM, topM, 0.0);
            gables.mFaces.push_back(ConvexFace(wall, {left, right, peak}));
            gables.mFaces.push_back(ConvexFace(roof, {left, peak, middle}));
            gables.mFaces.push_back(ConvexFace(roof, {peak, right, middle}));
            // Between two gables, over the corner.
            gables.mFaces.push_back(ConvexFace(roof, {right, nextLeft, middle}));
        }
        mBodies.push_back(std::move(gables));
    }

    void MakeCornerTowers() {
        const double topM = mChurch.mTowerHeightM;
        for (const GroundPoint& corner : mTowerSquare) {
            const GroundPoint middle{
                .mEast = corner.mEast + (kCornerTowerInShare * (mTowerMiddle.mEast - corner.mEast)),
                .mNorth =
                    corner.mNorth + (kCornerTowerInShare * (mTowerMiddle.mNorth - corner.mNorth))};
            const double h = kCornerTowerHalfM;
            const std::array<GroundPoint, 4> square = {
                Offset(middle, mAlong, -h, mAcross, -h), Offset(middle, mAlong, h, mAcross, -h),
                Offset(middle, mAlong, h, mAcross, h), Offset(middle, mAlong, -h, mAcross, h)};
            const double wallsTopM = topM + kCornerTowerAboveM;
            ChurchBody tower{.mPart = ChurchPart::CornerTower, .mOn = ChurchPart::CornerTower};
            AddWalls(mChurch.mLook.mWallColour, square, kCornerTowerFromShare * topM, wallsTopM,
                     tower.mFaces);
            AddPyramid(mChurch.mLook.mUpperRoofColour, square, wallsTopM,
                       {middle.mEast, middle.mNorth, wallsTopM + (kCornerTowerSlope * h)},
                       tower.mFaces);
            mBodies.push_back(std::move(tower));
        }
    }

    void MakeBands() {
        const double topM = mChurch.mTowerHeightM;
        const double sideM = 2.0 * mHalfSideM;
        for (const double share : kBandShares) {
            ChurchBody band{.mPart = ChurchPart::Band, .mOn = ChurchPart::Tower};
            for (const BodyWall& wall : TowerWalls()) {
                AddBox(ChurchColoursOf().mLightTrim, wall, {-kBandOutM, sideM + kBandOutM},
                       {share * topM, (share * topM) + kBandM}, {0.0, kBandOutM}, true,
                       band.mFaces);
            }
            mBodies.push_back(std::move(band));
        }
    }

    void MakeCross() {
        const double tipM = mChurch.mTowerHeightM + TipAboveM();
        const std::size_t gold = ChurchColoursOf().mGold;
        // A wall across the church through the middle of the tower.
        const BodyWall across{.mStart = mTowerMiddle, .mAlong = mAcross, .mLengthM = 0.0};
        ChurchBody cross{.mPart = ChurchPart::Cross, .mOn = ChurchPart::Cross};
        AddBox(gold, across, {-kCrossHalfM, kCrossHalfM},
               {tipM - kCrossBelowM, tipM + kCrossAboveM}, {-kCrossHalfM, kCrossHalfM}, true,
               cross.mFaces);
        AddBox(gold, across, {-kCrossArmHalfM, kCrossArmHalfM},
               {tipM + kCrossArmM, tipM + kCrossArmM + (2.0 * kCrossHalfM)},
               {-kCrossHalfM, kCrossHalfM}, true, cross.mFaces);
        mBodies.push_back(std::move(cross));
    }

    // The arched window on `wall` of `on`, its middle `middleM` along it, from `bottomM` up,
    // `widthM` wide and `heightM` high, with its border in LevelOfDetail::Full. Nothing when it
    // comes nearer than kCornerGapM to a corner of the wall, or when it is so low for its width
    // that its arch wouldn't begin above its bottom, as on a low tower.
    void AddWindow(ChurchPart on, const BodyWall& wall, double middleM, double bottomM,
                   double widthM, double heightM) {
        if (middleM - (widthM / 2.0) < kCornerGapM ||
            middleM + (widthM / 2.0) > wall.mLengthM - kCornerGapM) {
            return;
        }
        const bool pointed = !Village();
        const double archM =
            bottomM + heightM - (widthM * (pointed ? kPointedArchShare : kRoundArchShare));
        if (archM - bottomM < kLeastFaceSideM) {
            return;
        }
        const auto arch = [&](double growM, double outM) {
            const double half = (widthM / 2.0) + growM;
            const double lowM = bottomM - growM;
            // The seven corners of the prototype.
            std::vector<std::array<double, 2>> corners = {
                {middleM - half, lowM}, {middleM + half, lowM}, {middleM + half, archM}};
            if (pointed) {
                const double riseM = (widthM * kPointedArchShare) + growM;
                corners.push_back({middleM + (0.72 * half), archM + (0.55 * riseM)});
                corners.push_back({middleM, archM + (widthM * kPointedArchShare) + (1.4 * growM)});
                corners.push_back({middleM - (0.72 * half), archM + (0.55 * riseM)});
            } else {
                corners.push_back({middleM + (0.7 * half), archM + (0.7 * half)});
                corners.push_back({middleM, archM + half});
                corners.push_back({middleM - (0.7 * half), archM + (0.7 * half)});
            }
            corners.push_back({middleM - half, archM});
            std::vector<SpacePoint> points;
            for (const auto& [alongM, upM] : corners) {
                points.push_back(wall.At(alongM, upM, outM));
            }
            return points;
        };
        if (Full()) {
            mBodies.push_back({.mPart = ChurchPart::WindowBorder,
                               .mOn = on,
                               .mClosed = false,
                               .mFaces = {ConvexFace(ChurchColoursOf().mLightTrim,
                                                     arch(kBorderM, kBorderOutM))}});
        }
        mBodies.push_back(
            {.mPart = ChurchPart::Window,
             .mOn = on,
             .mClosed = false,
             .mFaces = {ConvexFace(ChurchColoursOf().mGlass,
                                   arch(0.0, Full() ? kWindowPaneOutM : kSimplerPaneOutM))}});
    }

    // The walls of `part` that windows stand on: of the nave those along the church, of the arms
    // their ends, and of the choir all but the one at the nave.
    [[nodiscard]] std::vector<BodyWall> WindowWallsOf(ChurchPart part) const {
        std::vector<BodyWall> walls;
        for (const PartWall& wall : mWalls) {
            const bool along = std::abs(Dot(wall.mWall.mAlong, mAlong)) >= kAlongShare;
            const bool wanted = part == ChurchPart::Choir ? !wall.mShared : along;
            if (wall.mPart == part && wanted) {
                walls.push_back(wall.mWall);
            }
        }
        return walls;
    }

    [[nodiscard]] bool ArmsCover(double fromM, double toM) const noexcept {
        return fromM < mArmsToM && toM > mArmsFromM;
    }

    void AddNaveWindows() {
        const double pieceM = Village() ? kVillageNavePieceM : kNavePieceM;
        const double bottomM = kNaveWindowFromShare * mNaveWallsM;
        const double heightM =
            (Village() ? kVillageNaveWindowShare : kNaveWindowShare) * mNaveWallsM;
        const double widthM = Village() ? kVillageNaveWindowM : kNaveWindowM;
        for (const BodyWall& wall : WindowWallsOf(ChurchPart::Nave)) {
            const std::size_t count = PieceCountOf(wall.mLengthM, pieceM);
            const double lengthM = wall.mLengthM / static_cast<double>(count);
            const auto alongChurch = [&](double atM) {
                return AlongChurch(FlatOf(wall, atM));
            };
            for (std::size_t piece = 0; piece < count; ++piece) {
                const auto i = static_cast<double>(piece);
                const double middleM = (i + 0.5) * lengthM;
                const double a = alongChurch(middleM - (widthM / 2.0));
                const double b = alongChurch(middleM + (widthM / 2.0));
                if (!ArmsCover(std::min(a, b), std::max(a, b))) {
                    AddWindow(ChurchPart::Nave, wall, middleM, bottomM, widthM, heightM);
                }
                if (piece == 0 || !Full() || Village()) {
                    continue;
                }
                // A buttress between this piece and the one before.
                const double atM = i * lengthM;
                const double c = alongChurch(atM - kButtressHalfM);
                const double d = alongChurch(atM + kButtressHalfM);
                if (ArmsCover(std::min(c, d), std::max(c, d))) {
                    continue;
                }
                ChurchBody buttress{.mPart = ChurchPart::Buttress, .mOn = ChurchPart::Nave};
                AddBox(mChurch.mLook.mWallColour, wall,
                       {atM - kButtressHalfM, atM + kButtressHalfM},
                       {0.0, bottomM + (kButtressShare * heightM)}, {0.0, kButtressOutM}, false,
                       buttress.mFaces);
                mBodies.push_back(std::move(buttress));
            }
        }
    }

    [[nodiscard]] static GroundPoint FlatOf(const BodyWall& wall, double alongM) noexcept {
        const SpacePoint at = wall.At(alongM, 0.0, 0.0);
        return {.mEast = at.mEast, .mNorth = at.mNorth};
    }

    void AddArmsWindows() {
        for (const BodyWall& wall : WindowWallsOf(ChurchPart::Arms)) {
            AddWindow(ChurchPart::Arms, wall, wall.mLengthM / 2.0,
                      kArmsWindowFromShare * mNaveWallsM,
                      std::min(kArmsWindowM, kArmsWindowWallShare * wall.mLengthM),
                      kArmsWindowShare * mNaveWallsM);
        }
    }

    void AddChoirWindows() {
        const double widthM = Village() ? kVillageChoirWindowM : kChoirWindowM;
        for (const BodyWall& wall : WindowWallsOf(ChurchPart::Choir)) {
            const std::size_t count = PieceCountOf(wall.mLengthM, kChoirPieceM);
            for (std::size_t piece = 0; piece < count; ++piece) {
                AddWindow(
                    ChurchPart::Choir, wall,
                    (static_cast<double>(piece) + 0.5) * wall.mLengthM / static_cast<double>(count),
                    kChoirWindowFromShare * mNaveWallsM, widthM, kChoirWindowShare * mNaveWallsM);
            }
        }
    }

    void AddTowerWindowsAndDoor() {
        const double topM = mChurch.mTowerHeightM;
        const double sideM = 2.0 * mHalfSideM;
        const bool two = sideM > kTwoWindowsSideM;
        for (const BodyWall& wall : TowerWalls()) {
            if (two) {
                for (const double at : kTwoWindowsAt) {
                    AddWindow(ChurchPart::Tower, wall, at * sideM, kBellsFromShare * topM,
                              kBellsTwoWindowsM, kBellsShare * topM);
                }
            } else {
                AddWindow(ChurchPart::Tower, wall, sideM / 2.0, kBellsFromShare * topM,
                          kBellsWindowM, kBellsShare * topM);
            }
            AddWindow(ChurchPart::Tower, wall, sideM / 2.0, kBelowBellsFromShare * topM,
                      two ? kBelowBellsWideWindowM : kBelowBellsWindowM, kBelowBellsShare * topM);
            // Out is the right of along: the front faces away from the nave.
            const GroundPoint out{.mEast = wall.mAlong.mNorth, .mNorth = -wall.mAlong.mEast};
            if (Dot(out, mAlong) > -kAlongShare) {
                continue;
            }
            const double widthM = Village() ? kVillageDoorM : kDoorM;
            const double heightM = kDoorHeightShare * widthM;
            const double leftM = (sideM - widthM) / 2.0;
            const double rightM = leftM + widthM;
            if (Full()) {
                const double l = leftM - kDoorBorderM;
                const double r = rightM + kDoorBorderM;
                const double t = heightM + kDoorBorderM;
                mBodies.push_back(
                    {.mPart = ChurchPart::DoorBorder,
                     .mOn = ChurchPart::Tower,
                     .mClosed = false,
                     .mFaces = {ConvexFace(
                         ChurchColoursOf().mLightTrim,
                         {wall.At(l, 0.0, kDoorBorderOutM), wall.At(r, 0.0, kDoorBorderOutM),
                          wall.At(r, t, kDoorBorderOutM), wall.At(l, t, kDoorBorderOutM)})}});
            }
            mBodies.push_back(
                {.mPart = ChurchPart::Door,
                 .mOn = ChurchPart::Tower,
                 .mClosed = false,
                 .mFaces = {ConvexFace(
                     ChurchColoursOf().mDoor,
                     {wall.At(leftM, 0.0, kDoorOutM), wall.At(rightM, 0.0, kDoorOutM),
                      wall.At(rightM, heightM, kDoorOutM), wall.At(leftM, heightM, kDoorOutM)})}});
        }
    }

    const Church& mChurch;
    LevelOfDetail mDetail;
    ChurchSize mSize;
    double mNaveWallsM;
    double mNaveSlope;
    // The tower: its middle, half its side, its square counter-clockwise, and the directions along
    // and across the church, the latter to the left.
    GroundPoint mTowerMiddle{};
    double mHalfSideM = 0.0;
    std::array<GroundPoint, 4> mTowerSquare{};
    GroundPoint mAlong{};
    GroundPoint mAcross{};
    // Where the arms lie along the church, from the middle of the tower; none without arms.
    double mArmsFromM = 1e300;
    double mArmsToM = -1e300;
    // The walls of the nave, the choir and the arms.
    struct PartWall {
        ChurchPart mPart = ChurchPart::Nave;
        BodyWall mWall;
        bool mShared = false;
    };
    std::vector<PartWall> mWalls;
    std::vector<ChurchBody> mBodies;
};

} // namespace

double NaveWallsM(double towerHeightM) noexcept {
    for (const auto& [towerM, naveM] : kNaveWallsOfTower) {
        if (towerHeightM == towerM) {
            return naveM;
        }
    }
    return kNaveWallsShare * towerHeightM;
}

std::vector<ChurchBody> MakeChurchBodies(const Church& church, LevelOfDetail detail) {
    return ChurchMaker(church, detail).Make();
}

FacadeMesh MakeChurch(const Church& church, LevelOfDetail detail) {
    const std::vector<ChurchBody> bodies = MakeChurchBodies(church, detail);
    std::vector<const SolidFace*> faces;
    for (const ChurchBody& body : bodies) {
        for (const SolidFace& face : body.mFaces) {
            faces.push_back(&face);
        }
    }
    return MeshOfFaces(faces);
}

} // namespace CityGrammar::Detail
