#include "Facades/Church.hpp"

#include "Buildings/BuildingMesh.hpp"
#include "Facades/Facade.hpp"
#include "Facades/Solids.hpp"
#include "Facades/Turret.hpp"
#include "Geometry/Grid.hpp"
#include "Roofs/RoofProfiles.hpp"
#include "Rules/RuleFile.hpp"
#include "unit/Facades/ChurchChecks.hpp"
#include "unit/Facades/ExampleChurches.hpp"
#include "unit/Facades/FacadeChecks.hpp"

#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace {

using ChurchChecks::BodiesOf;
using ChurchChecks::Bounds;
using ChurchChecks::BoundsOf;
using ChurchChecks::ColoursOf;
using CityGrammar::Detail::Building;
using CityGrammar::Detail::BuildingMesh;
using CityGrammar::Detail::Church;
using CityGrammar::Detail::ChurchBody;
using CityGrammar::Detail::ChurchPart;
using CityGrammar::Detail::EdgeSide;
using CityGrammar::Detail::FacadeMesh;
using CityGrammar::Detail::LevelOfDetail;
using CityGrammar::Detail::MakeBuildingMesh;
using CityGrammar::Detail::MakeChurch;
using CityGrammar::Detail::MakeChurchBodies;
using CityGrammar::Detail::MakeTownHallTurret;
using CityGrammar::Detail::MetresToGu;
using CityGrammar::Detail::NaveWallsM;
using CityGrammar::Detail::RoofKind;
using CityGrammar::Detail::SolidFace;
using CityGrammar::Detail::SpacePoint;
using CityGrammar::Detail::TowerTop;
using ExampleChurches::Colour;
using ExampleChurches::kTops;
using ExampleChurches::LargeChurch;
using ExampleChurches::PlacementChurch;
using ExampleChurches::TownChurch;
using ExampleChurches::VillageChurch;

constexpr std::array<LevelOfDetail, 3> kLevels = {LevelOfDetail::Full, LevelOfDetail::Simpler,
                                                  LevelOfDetail::WallsAndRoofs};

// How near a size must be to the one the ticket gives, in metres: the outlines are rounded to the
// grid, whose units are 1/1024 m.
constexpr double kNearM = 0.001;

// The bodies of `church`, each closed body checked, and its mesh checked.
std::vector<ChurchBody> Checked(const Church& church, LevelOfDetail detail) {
    std::vector<ChurchBody> bodies = MakeChurchBodies(church, detail);
    for (const ChurchBody& body : bodies) {
        if (body.mClosed) {
            EXPECT_EQ(ChurchChecks::ClosedFaultOf(body), "")
                << "body of part " << static_cast<int>(body.mPart);
        }
    }
    EXPECT_EQ(FacadeChecks::FaultOf(MakeChurch(church, detail)), "");
    return bodies;
}

ChurchBody Only(const std::vector<ChurchBody>& bodies, ChurchPart part) {
    const std::vector<ChurchBody> found = BodiesOf(bodies, part);
    EXPECT_EQ(found.size(), 1U);
    return found.empty() ? ChurchBody{} : found.front();
}

double Rounded(double metres) {
    return std::round(metres * 10.0) / 10.0;
}

// --- The checks of the tests themselves.

TEST(ChurchChecks, RejectABodyWithAHoleAboveItsBottom) {
    ChurchBody body;
    const std::array<CityGrammar::Detail::GroundPoint, 4> square = {
        {{0.0, 0.0}, {1.0, 0.0}, {1.0, 1.0}, {0.0, 1.0}}};
    CityGrammar::Detail::AddWalls(0, square, 0.0, 1.0, body.mFaces);
    CityGrammar::Detail::AddPyramid(0, square, 1.0, {0.5, 0.5, 2.0}, body.mFaces);
    EXPECT_EQ(ChurchChecks::ClosedFaultOf(body), "");
    body.mFaces.pop_back();
    EXPECT_NE(ChurchChecks::ClosedFaultOf(body), "");
}

TEST(ChurchChecks, RejectABodyThatLooksInwards) {
    ChurchBody body;
    const std::array<CityGrammar::Detail::GroundPoint, 4> clockwise = {
        {{0.0, 0.0}, {0.0, 1.0}, {1.0, 1.0}, {1.0, 0.0}}};
    CityGrammar::Detail::AddWalls(0, clockwise, 0.0, 1.0, body.mFaces);
    CityGrammar::Detail::AddPyramid(0, clockwise, 1.0, {0.5, 0.5, 0.5}, body.mFaces);
    EXPECT_EQ(ChurchChecks::ClosedFaultOf(body), "the body looks inwards");
}

// --- The heights and counts of the ticket.

TEST(Church, GivesTheLargeChurchItsHeightsAndWindows) {
    const std::vector<ChurchBody> bodies =
        Checked(LargeChurch(TowerTop::Spire), LevelOfDetail::Full);
    const ChurchBody nave = Only(bodies, ChurchPart::Nave);
    EXPECT_NEAR(BoundsOf(nave, Colour("red")).mBottom, 14.0, kNearM);
    EXPECT_EQ(Rounded(BoundsOf(nave).mTop), 26.2);
    EXPECT_EQ(Rounded(BoundsOf(Only(bodies, ChurchPart::TowerTop)).mTop), 62.0);
    EXPECT_EQ(BodiesOf(bodies, ChurchPart::Window, ChurchPart::Nave).size(), 6U);
    EXPECT_EQ(BodiesOf(bodies, ChurchPart::Window, ChurchPart::Arms).size(), 2U);
    EXPECT_EQ(BodiesOf(bodies, ChurchPart::Window, ChurchPart::Choir).size(), 8U);
}

TEST(Church, GivesTheTownChurchWithAPyramidItsTip) {
    const std::vector<ChurchBody> bodies =
        Checked(TownChurch(TowerTop::Pyramid), LevelOfDetail::Full);
    EXPECT_EQ(Rounded(BoundsOf(Only(bodies, ChurchPart::Tower)).mTop), 46.3);
}

TEST(Church, GivesTheVillageChurchItsNaveAndTheTipOfEachTop) {
    const std::vector<ChurchBody> saddle =
        Checked(VillageChurch(TowerTop::SaddleRoof), LevelOfDetail::Full);
    EXPECT_NEAR(BoundsOf(Only(saddle, ChurchPart::Nave), Colour("red")).mBottom, 6.0, kNearM);
    EXPECT_EQ(Rounded(BoundsOf(Only(saddle, ChurchPart::Tower)).mTop), 19.1);
    const std::vector<ChurchBody> pyramid =
        Checked(VillageChurch(TowerTop::Pyramid), LevelOfDetail::Full);
    EXPECT_EQ(Rounded(BoundsOf(Only(pyramid, ChurchPart::Tower)).mTop), 23.2);
    const std::vector<ChurchBody> onion =
        Checked(VillageChurch(TowerTop::Onion), LevelOfDetail::Full);
    EXPECT_EQ(Rounded(BoundsOf(Only(onion, ChurchPart::TowerTop)).mTop), 27.0);
}

TEST(Church, GivesANaveTwoFifthsOfAnyOtherTower) {
    EXPECT_EQ(NaveWallsM(14.5), 6.0);
    EXPECT_EQ(NaveWallsM(30.0), 11.5);
    EXPECT_EQ(NaveWallsM(37.0), 14.0);
    EXPECT_EQ(NaveWallsM(50.0), 20.0);
    const std::vector<ChurchBody> bodies =
        Checked(PlacementChurch(50.0, 26.0, 50.0, TowerTop::Spire), LevelOfDetail::Full);
    EXPECT_NEAR(BoundsOf(Only(bodies, ChurchPart::Nave), Colour("red")).mBottom, 20.0, kNearM);
}

// --- The tops in each level, with their colours.

TEST(Church, GivesEveryTopItsBodiesAndColoursInEachLevel) {
    const std::size_t wall = Colour("cream");
    const std::size_t roof = Colour("red");
    const std::size_t top = Colour("copper");
    std::size_t checked = 0;
    for (const bool gruenderzeit : {false, true}) {
        for (const TowerTop kind : kTops) {
            for (const LevelOfDetail detail : kLevels) {
                SCOPED_TRACE(ExampleChurches::NameOf(kind) + (gruenderzeit ? " 37 m" : " 30 m") +
                             " level " + std::to_string(static_cast<int>(detail)));
                const Church church = gruenderzeit ? LargeChurch(kind) : TownChurch(kind);
                const std::vector<ChurchBody> bodies = Checked(church, detail);
                const ChurchBody tower = Only(bodies, ChurchPart::Tower);
                const bool gables = gruenderzeit && kind == TowerTop::Spire;
                const bool round = kind == TowerTop::Onion || kind == TowerTop::Spire;
                if (kind == TowerTop::SaddleRoof) {
                    EXPECT_EQ(ColoursOf(tower), (std::vector<std::size_t>{wall, roof}));
                } else {
                    EXPECT_EQ(ColoursOf(tower), (std::vector<std::size_t>{wall, top}));
                }
                EXPECT_EQ(BodiesOf(bodies, ChurchPart::TowerTop).size(), round ? 1U : 0U);
                for (const ChurchBody& body : BodiesOf(bodies, ChurchPart::TowerTop)) {
                    EXPECT_EQ(ColoursOf(body), std::vector<std::size_t>{top});
                }
                EXPECT_EQ(BodiesOf(bodies, ChurchPart::Gables).size(), gables ? 1U : 0U);
                for (const ChurchBody& body : BodiesOf(bodies, ChurchPart::Gables)) {
                    EXPECT_EQ(ColoursOf(body), (std::vector<std::size_t>{wall, top}));
                }
                const bool full = detail == LevelOfDetail::Full;
                EXPECT_EQ(BodiesOf(bodies, ChurchPart::CornerTower).size(),
                          gables && full ? 4U : 0U);
                EXPECT_EQ(BodiesOf(bodies, ChurchPart::Cross).size(),
                          full && kind != TowerTop::SaddleRoof ? 1U : 0U);
                for (const ChurchBody& body : BodiesOf(bodies, ChurchPart::Cross)) {
                    EXPECT_EQ(ColoursOf(body), std::vector<std::size_t>{Colour("gold")});
                }
                EXPECT_EQ(BodiesOf(bodies, ChurchPart::Band).size(), full ? 3U : 0U);
                EXPECT_EQ(BodiesOf(bodies, ChurchPart::Buttress).empty(), !full);
                EXPECT_EQ(BodiesOf(bodies, ChurchPart::WindowBorder).empty(), !full);
                EXPECT_EQ(BodiesOf(bodies, ChurchPart::DoorBorder).size(), full ? 1U : 0U);
                const bool walls = detail == LevelOfDetail::WallsAndRoofs;
                EXPECT_EQ(BodiesOf(bodies, ChurchPart::Window).empty(), walls);
                EXPECT_EQ(BodiesOf(bodies, ChurchPart::Door).size(), walls ? 0U : 1U);
                for (const ChurchBody& body : BodiesOf(bodies, ChurchPart::Window)) {
                    EXPECT_EQ(ColoursOf(body), std::vector<std::size_t>{Colour("glass")});
                }
                ++checked;
            }
        }
    }
    EXPECT_EQ(checked, 24U);
}

TEST(Church, PutsTheSaddleRoofsRidgeAlongTheChurch) {
    const std::vector<ChurchBody> bodies =
        Checked(LargeChurch(TowerTop::SaddleRoof), LevelOfDetail::Full);
    const Bounds roof = BoundsOf(Only(bodies, ChurchPart::Tower), Colour("red"));
    // The tower is 9.6 m square, from 25 m west of the middle; its ridge 1.6 a above its walls.
    EXPECT_NEAR(roof.mTop, 37.0 + (1.6 * 4.8), kNearM);
    EXPECT_NEAR(roof.mWest, -25.0, kNearM);
    EXPECT_NEAR(roof.mEast, -15.4, kNearM);
    // Its gables are in the colour of the walls, at the front and the back.
    const Bounds gables = BoundsOf(Only(bodies, ChurchPart::Tower), Colour("cream"));
    EXPECT_NEAR(gables.mTop, 37.0 + (1.6 * 4.8), kNearM);
}

TEST(Church, GivesAVillagePyramidThreeAAndOthersThreePointFourA) {
    const auto tip = [](const Church& church) {
        return BoundsOf(Only(Checked(church, LevelOfDetail::Full), ChurchPart::Tower)).mTop;
    };
    EXPECT_NEAR(tip(VillageChurch(TowerTop::Pyramid)), 14.5 + (3.0 * 2.9), kNearM);
    EXPECT_NEAR(tip(TownChurch(TowerTop::Pyramid)), 30.0 + (3.4 * 4.8), kNearM);
}

TEST(Church, GivesTheOnionItsHippedRoofAndRings) {
    const std::vector<ChurchBody> bodies =
        Checked(VillageChurch(TowerTop::Onion), LevelOfDetail::Full);
    const double a = 2.9;
    EXPECT_NEAR(BoundsOf(Only(bodies, ChurchPart::Tower)).mTop, 14.5 + (0.5 * a), kNearM);
    const Bounds onion = BoundsOf(Only(bodies, ChurchPart::TowerTop));
    EXPECT_NEAR(onion.mBottom, 14.5, kNearM);
    EXPECT_NEAR(onion.mTop, 14.5 + (4.3 * a), kNearM);
    // The widest ring, 0.98 of 1.08 a, seen across the sides parallel to the walls.
    const double cosine = std::sqrt(2.0 + std::sqrt(2.0)) / 2.0;
    EXPECT_NEAR(onion.mNorth - onion.mSouth, 2.0 * 0.98 * 1.08 * a * cosine, kNearM);
    // The tower stands from 13 m west of the middle, with its middle 2.9 m on.
    EXPECT_NEAR((onion.mWest + onion.mEast) / 2.0, -13.0 + a, kNearM);
}

TEST(Church, GivesTheSpireItsHippedRoofBelowThirtyFiveMetres) {
    const std::vector<ChurchBody> bodies =
        Checked(TownChurch(TowerTop::Spire), LevelOfDetail::Full);
    const double a = 4.8;
    EXPECT_NEAR(BoundsOf(Only(bodies, ChurchPart::Tower)).mTop, 30.0 + (0.9 * a), kNearM);
    const Bounds spire = BoundsOf(Only(bodies, ChurchPart::TowerTop));
    EXPECT_NEAR(spire.mTop, 30.0 + (4.4 * a), kNearM);
    const double cosine = std::sqrt(2.0 + std::sqrt(2.0)) / 2.0;
    EXPECT_NEAR(spire.mNorth - spire.mSouth, 2.0 * 0.98 * 1.08 * a * cosine, kNearM);
}

TEST(Church, PutsTheSpireOfALargeChurchBetweenFourGables) {
    const std::vector<ChurchBody> bodies =
        Checked(LargeChurch(TowerTop::Spire), LevelOfDetail::Full);
    const double side = 9.6;
    // The tower has a flat roof under the gables.
    EXPECT_NEAR(BoundsOf(Only(bodies, ChurchPart::Tower)).mTop, 37.0, kNearM);
    const ChurchBody gables = Only(bodies, ChurchPart::Gables);
    const Bounds walls = BoundsOf(gables, Colour("cream"));
    EXPECT_NEAR(walls.mBottom, 37.0, kNearM);
    EXPECT_NEAR(walls.mTop, 37.0 + (0.75 * side), kNearM);
    // 0.3 m from both corners.
    EXPECT_NEAR(walls.mSouth, -4.8, kNearM);
    EXPECT_NEAR(walls.mWest, -25.0, kNearM);
    std::size_t triangles = 0;
    for (const SolidFace& face : gables.mFaces) {
        if (face.mColour == Colour("cream")) {
            ++triangles;
            ASSERT_EQ(face.mPoints.size(), 3U);
            const double lowest = std::min({face.mPoints[0].mUp, face.mPoints[1].mUp});
            EXPECT_NEAR(lowest, 37.0, kNearM);
            const double alongM = std::hypot(face.mPoints[1].mEast - face.mPoints[0].mEast,
                                             face.mPoints[1].mNorth - face.mPoints[0].mNorth);
            EXPECT_NEAR(alongM, side - 0.6, kNearM);
        }
    }
    EXPECT_EQ(triangles, 4U);
    // Their roof runs back to the middle of the tower.
    const Bounds roof = BoundsOf(gables, Colour("copper"));
    EXPECT_NEAR(roof.mTop, 37.0 + (0.8 * side), kNearM);
    // The rounding of the tower's side to the grid counts 5.2 times.
    EXPECT_NEAR(BoundsOf(Only(bodies, ChurchPart::TowerTop)).mTop, 37.0 + (5.2 * 4.8), 6 * kNearM);
}

// --- What stands on the walls, in `full`, with its place and size. The church runs from the west
// to the east, with its middle at the zero point.

TEST(Church, PutsFourCornerTowersOnTheLargeSpire) {
    const std::vector<ChurchBody> bodies =
        Checked(LargeChurch(TowerTop::Spire), LevelOfDetail::Full);
    const std::vector<ChurchBody> towers = BodiesOf(bodies, ChurchPart::CornerTower);
    ASSERT_EQ(towers.size(), 4U);
    // The south-west corner of the tower is at (-25, -4.8), its middle at (-20.2, 0).
    const Bounds first = BoundsOf(towers[0]);
    const double inM = 0.12 * 4.8;
    EXPECT_NEAR((first.mWest + first.mEast) / 2.0, -25.0 + inM, kNearM);
    EXPECT_NEAR((first.mSouth + first.mNorth) / 2.0, -4.8 + inM, kNearM);
    EXPECT_NEAR(first.mEast - first.mWest, 1.1, kNearM);
    EXPECT_NEAR(first.mNorth - first.mSouth, 1.1, kNearM);
    EXPECT_NEAR(first.mBottom, 0.9 * 37.0, kNearM);
    EXPECT_NEAR(BoundsOf(towers[0], Colour("cream")).mTop, 37.0 + 2.2, kNearM);
    EXPECT_NEAR(first.mTop, 37.0 + 2.2 + (5.0 * 0.55), kNearM);
    EXPECT_EQ(ColoursOf(towers[0]), (std::vector<std::size_t>{Colour("cream"), Colour("copper")}));
}

TEST(Church, PutsTheCrossOnTheTip) {
    const std::vector<ChurchBody> bodies =
        Checked(TownChurch(TowerTop::Pyramid), LevelOfDetail::Full);
    const double tipM = 30.0 + (3.4 * 4.8);
    const ChurchBody cross = Only(bodies, ChurchPart::Cross);
    const Bounds bounds = BoundsOf(cross);
    EXPECT_NEAR(bounds.mBottom, tipM - 0.3, kNearM);
    EXPECT_NEAR(bounds.mTop, tipM + 1.6, kNearM);
    // 0.1 thick along the church, its arm 1.0 long across it.
    EXPECT_NEAR(bounds.mEast - bounds.mWest, 0.1, kNearM);
    EXPECT_NEAR((bounds.mEast + bounds.mWest) / 2.0, -22.5 + 4.8, kNearM);
    EXPECT_NEAR(bounds.mSouth, -0.5, kNearM);
    EXPECT_NEAR(bounds.mNorth, 0.5, kNearM);
    // The arm is 0.9 above the tip.
    double armBottom = 1e300;
    for (const SolidFace& face : cross.mFaces) {
        for (const SpacePoint& point : face.mPoints) {
            if (std::abs(point.mNorth) > 0.4) {
                armBottom = std::min(armBottom, point.mUp);
            }
        }
    }
    EXPECT_NEAR(armBottom, tipM + 0.9, kNearM);
}

TEST(Church, PutsThreeBandsRoundTheTower) {
    const std::vector<ChurchBody> bodies =
        Checked(LargeChurch(TowerTop::Onion), LevelOfDetail::Full);
    const std::vector<ChurchBody> bands = BodiesOf(bodies, ChurchPart::Band);
    ASSERT_EQ(bands.size(), 3U);
    const std::array<double, 3> shares = {0.36, 0.7, 0.985};
    for (std::size_t i = 0; i < bands.size(); ++i) {
        const Bounds band = BoundsOf(bands[i]);
        EXPECT_NEAR(band.mBottom, shares.at(i) * 37.0, kNearM);
        EXPECT_NEAR(band.mTop, (shares.at(i) * 37.0) + 0.3, kNearM);
        EXPECT_NEAR(band.mWest, -25.15, kNearM);
        EXPECT_NEAR(band.mEast, -15.25, kNearM);
        EXPECT_NEAR(band.mSouth, -4.95, kNearM);
        EXPECT_NEAR(band.mNorth, 4.95, kNearM);
        EXPECT_EQ(ColoursOf(bands[i]), std::vector<std::size_t>{Colour("light_trim")});
    }
}

TEST(Church, PutsTheDoorInTheMiddleOfTheFront) {
    const std::vector<ChurchBody> town = Checked(TownChurch(TowerTop::Spire), LevelOfDetail::Full);
    const Bounds door = BoundsOf(Only(town, ChurchPart::Door));
    EXPECT_NEAR(door.mWest, -22.5 - 0.08, kNearM);
    EXPECT_NEAR(door.mSouth, -1.4, kNearM);
    EXPECT_NEAR(door.mNorth, 1.4, kNearM);
    EXPECT_NEAR(door.mBottom, 0.0, kNearM);
    EXPECT_NEAR(door.mTop, 1.7 * 2.8, kNearM);
    const ChurchBody border = Only(town, ChurchPart::DoorBorder);
    const Bounds frame = BoundsOf(border);
    EXPECT_NEAR(frame.mWest, -22.5 - 0.04, kNearM);
    EXPECT_NEAR(frame.mSouth, -1.7, kNearM);
    EXPECT_NEAR(frame.mNorth, 1.7, kNearM);
    EXPECT_NEAR(frame.mTop, (1.7 * 2.8) + 0.3, kNearM);
    EXPECT_EQ(ColoursOf(border), std::vector<std::size_t>{Colour("light_trim")});
    EXPECT_EQ(ColoursOf(Only(town, ChurchPart::Door)), std::vector<std::size_t>{Colour("door")});
    const std::vector<ChurchBody> village =
        Checked(VillageChurch(TowerTop::Spire), LevelOfDetail::Simpler);
    const Bounds small = BoundsOf(Only(village, ChurchPart::Door));
    EXPECT_NEAR(small.mNorth - small.mSouth, 1.7, kNearM);
    EXPECT_NEAR(small.mTop, 1.7 * 1.7, kNearM);
    EXPECT_NEAR(small.mWest, -13.0 - 0.08, kNearM);
}

// The windows on `on` whose middle lies on the side of the church that `side` picks, sorted from
// the west and the south.
std::vector<Bounds> WindowsOf(const std::vector<ChurchBody>& bodies, ChurchPart on,
                              ChurchPart part = ChurchPart::Window) {
    std::vector<Bounds> windows;
    for (const ChurchBody& body : BodiesOf(bodies, part, on)) {
        windows.push_back(BoundsOf(body));
    }
    std::ranges::sort(windows, [](const Bounds& a, const Bounds& b) {
        return std::pair(a.mWest + a.mEast, a.mSouth + a.mNorth) <
               std::pair(b.mWest + b.mEast, b.mSouth + b.mNorth);
    });
    return windows;
}

TEST(Church, PutsTheNavesWindowsInTheMiddleOfEqualPieces) {
    const std::vector<ChurchBody> bodies =
        Checked(LargeChurch(TowerTop::Spire), LevelOfDetail::Full);
    const std::vector<Bounds> windows = WindowsOf(bodies, ChurchPart::Nave);
    ASSERT_EQ(windows.size(), 6U);
    // The nave runs from -15.4 to 18 m, 33.4 m in 6 pieces; the arms cover the last three.
    const double pieceM = 33.4 / 6.0;
    for (std::size_t i = 0; i < windows.size(); ++i) {
        const Bounds& window = windows[i];
        const double middleM = -15.4 + ((static_cast<double>(std::size_t{i / 2}) + 0.5) * pieceM);
        EXPECT_NEAR((window.mWest + window.mEast) / 2.0, middleM, kNearM);
        EXPECT_NEAR(window.mEast - window.mWest, 1.9, kNearM);
        EXPECT_NEAR(window.mBottom, 0.28 * 14.0, kNearM);
        EXPECT_NEAR(window.mTop, (0.28 + 0.57) * 14.0, kNearM);
        // 0.05 in front of the wall, 9.36 m from the middle.
        EXPECT_NEAR(std::abs(window.mNorth), 9.36 + 0.05, kNearM);
    }
    const std::vector<Bounds> borders =
        WindowsOf(bodies, ChurchPart::Nave, ChurchPart::WindowBorder);
    ASSERT_EQ(borders.size(), 6U);
    EXPECT_NEAR(borders[0].mEast - borders[0].mWest, 1.9 + 0.36, kNearM);
    EXPECT_NEAR(borders[0].mBottom, (0.28 * 14.0) - 0.18, kNearM);
    EXPECT_NEAR(std::abs(borders[0].mNorth), 9.36 + 0.03, kNearM);
}

TEST(Church, GivesAWindowAPointedArchInATownAndARoundOneInAVillage) {
    // The lowest corner of the arch of a nave's window, above its bottom.
    const auto archOf = [](const Church& church) {
        const std::vector<ChurchBody> bodies = Checked(church, LevelOfDetail::Full);
        const std::vector<ChurchBody> windows =
            BodiesOf(bodies, ChurchPart::Window, ChurchPart::Nave);
        EXPECT_FALSE(windows.empty());
        if (windows.empty()) {
            return std::pair(0.0, std::size_t{0});
        }
        const SolidFace& pane = windows.front().mFaces.front();
        return std::pair(pane.mPoints[2].mUp, pane.mPoints.size());
    };
    const auto [pointed, pointedCorners] = archOf(LargeChurch(TowerTop::Spire));
    EXPECT_NEAR(pointed, (0.85 * 14.0) - (0.85 * 1.9), kNearM);
    EXPECT_EQ(pointedCorners, 7U);
    const auto [round, roundCorners] = archOf(VillageChurch(TowerTop::Spire));
    EXPECT_NEAR(round, ((0.28 + 0.43) * 6.0) - (0.5 * 1.1), kNearM);
    EXPECT_EQ(roundCorners, 7U);
}

TEST(Church, PutsAWindowInEachEndOfTheArms) {
    const std::vector<ChurchBody> bodies =
        Checked(LargeChurch(TowerTop::Spire), LevelOfDetail::Full);
    const std::vector<Bounds> windows = WindowsOf(bodies, ChurchPart::Arms);
    ASSERT_EQ(windows.size(), 2U);
    for (const Bounds& window : windows) {
        // The arms run from 4 to 14.92 m along the church, to 13 m from its middle.
        EXPECT_NEAR(window.mEast - window.mWest, 3.4, kNearM);
        EXPECT_NEAR((window.mWest + window.mEast) / 2.0, 4.0 + 5.46, kNearM);
        EXPECT_NEAR(window.mBottom, 0.28 * 14.0, kNearM);
        EXPECT_NEAR(window.mTop, (0.28 + 0.68) * 14.0, kNearM);
        EXPECT_NEAR(std::abs(window.mNorth + window.mSouth) / 2.0, 13.05, kNearM);
    }
}

TEST(Church, PutsTheChoirsWindowsOnEveryWallButTheOneAtTheNave) {
    const std::vector<ChurchBody> bodies =
        Checked(LargeChurch(TowerTop::Spire), LevelOfDetail::Full);
    const std::vector<Bounds> windows = WindowsOf(bodies, ChurchPart::Choir);
    ASSERT_EQ(windows.size(), 8U);
    std::size_t atEnd = 0;
    for (const Bounds& window : windows) {
        EXPECT_NEAR(window.mBottom, 0.25 * 14.0, kNearM);
        EXPECT_NEAR(window.mTop, (0.25 + 0.42) * 14.0, kNearM);
        if (window.mWest > 25.0) {
            // The end of the choir is 11.232 m long, in 4 pieces.
            ++atEnd;
            EXPECT_NEAR(window.mNorth - window.mSouth, 1.3, kNearM);
        }
    }
    EXPECT_EQ(atEnd, 4U);
}

TEST(Church, PutsTwoWindowsAtTheBellsOfAWideTowerAndOneOfANarrowOne) {
    const std::vector<ChurchBody> wide = Checked(TownChurch(TowerTop::Onion), LevelOfDetail::Full);
    std::vector<Bounds> front;
    for (const Bounds& window : WindowsOf(wide, ChurchPart::Tower)) {
        if (window.mEast < -22.5) {
            front.push_back(window);
        }
    }
    ASSERT_EQ(front.size(), 3U);
    std::ranges::sort(front, {}, &Bounds::mBottom);
    // Below the bells, one 1.3 m wide in the middle.
    EXPECT_NEAR(front[0].mBottom, 0.48 * 30.0, kNearM);
    EXPECT_NEAR(front[0].mTop, 0.58 * 30.0, kNearM);
    EXPECT_NEAR(front[0].mNorth - front[0].mSouth, 1.3, kNearM);
    EXPECT_NEAR(front[0].mNorth + front[0].mSouth, 0.0, kNearM);
    // At the bells, two 1.4 m wide at 30 and 70 % of the side.
    std::ranges::sort(front, {}, &Bounds::mSouth);
    for (std::size_t i : {0U, 2U}) {
        EXPECT_NEAR(front.at(i).mBottom, 0.76 * 30.0, kNearM);
        EXPECT_NEAR(front.at(i).mTop, 0.92 * 30.0, kNearM);
        EXPECT_NEAR(front.at(i).mNorth - front.at(i).mSouth, 1.4, kNearM);
        EXPECT_NEAR(std::abs(front.at(i).mNorth + front.at(i).mSouth) / 2.0, 0.2 * 9.6, kNearM);
    }
    EXPECT_EQ(WindowsOf(wide, ChurchPart::Tower).size(), 12U);
    const std::vector<ChurchBody> narrow =
        Checked(VillageChurch(TowerTop::Onion), LevelOfDetail::Full);
    const std::vector<Bounds> windows = WindowsOf(narrow, ChurchPart::Tower);
    ASSERT_EQ(windows.size(), 8U);
    for (const Bounds& window : windows) {
        const double widthM = std::max(window.mEast - window.mWest, window.mNorth - window.mSouth);
        if (window.mBottom > 0.6 * 14.5) {
            EXPECT_NEAR(widthM, 1.1, kNearM);
            EXPECT_NEAR(window.mTop - window.mBottom, 0.16 * 14.5, kNearM);
        } else {
            EXPECT_NEAR(widthM, 0.9, kNearM);
            EXPECT_NEAR(window.mTop - window.mBottom, 0.1 * 14.5, kNearM);
        }
    }
}

TEST(Church, LeavesOutAWindowNearerThanTwentyCentimetresToACorner) {
    // A tower of 1.4 m leaves 0.15 m beside a window of 1.1 m.
    const Church church = PlacementChurch(26.0, 12.0, 14.5, TowerTop::Pyramid, {}, 1.4);
    EXPECT_TRUE(WindowsOf(Checked(church, LevelOfDetail::Full), ChurchPart::Tower).size() == 4U);
    // A tower of 1.6 m leaves 0.25 m: both rows of windows fit.
    const Church wider = PlacementChurch(26.0, 12.0, 14.5, TowerTop::Pyramid, {}, 1.6);
    EXPECT_EQ(WindowsOf(Checked(wider, LevelOfDetail::Full), ChurchPart::Tower).size(), 8U);
}

TEST(Church, PutsButtressesBetweenTheNavesPiecesButNotInAVillage) {
    const std::vector<ChurchBody> bodies =
        Checked(LargeChurch(TowerTop::Spire), LevelOfDetail::Full);
    const std::vector<Bounds> buttresses =
        WindowsOf(bodies, ChurchPart::Nave, ChurchPart::Buttress);
    // Five between the six pieces on each side, but the two where the arms stand.
    ASSERT_EQ(buttresses.size(), 6U);
    const double pieceM = 33.4 / 6.0;
    for (std::size_t i = 0; i < buttresses.size(); ++i) {
        const Bounds& buttress = buttresses[i];
        EXPECT_NEAR((buttress.mWest + buttress.mEast) / 2.0,
                    -15.4 + (static_cast<double>(std::size_t{(i / 2) + 1}) * pieceM), kNearM);
        EXPECT_NEAR(buttress.mEast - buttress.mWest, 0.8, kNearM);
        EXPECT_NEAR(buttress.mNorth - buttress.mSouth, 0.9, kNearM);
        EXPECT_NEAR(buttress.mBottom, 0.0, kNearM);
        EXPECT_NEAR(buttress.mTop, (0.28 * 14.0) + (0.8 * 0.57 * 14.0), kNearM);
    }
    EXPECT_TRUE(
        BodiesOf(Checked(VillageChurch(TowerTop::Spire), LevelOfDetail::Full), ChurchPart::Buttress)
            .empty());
}

TEST(Church, HasAsManyWindowsAtEveryAngle) {
    // A nave of 26 m, five pieces of 5.2 m, and an end of the choir of 12 m, five of 2.4 m. The
    // arms cover two pieces of the nave, and each slanted side of the choir has two windows.
    std::size_t checked = 0;
    for (int degrees = 0; degrees < 360; degrees += 5) {
        SCOPED_TRACE(degrees);
        const double turn = static_cast<double>(degrees) * std::acos(-1.0) / 180.0;
        const ExampleChurches::Placing placing{
            .mMiddle = {}, .mCosine = std::cos(turn), .mSine = std::sin(turn)};
        const std::vector<ChurchBody> nave = MakeChurchBodies(
            PlacementChurch(42.6, 20.0, 30.0, TowerTop::Pyramid, placing), LevelOfDetail::Full);
        EXPECT_EQ(BodiesOf(nave, ChurchPart::Window, ChurchPart::Nave).size(), 6U);
        const std::vector<ChurchBody> choir =
            MakeChurchBodies(PlacementChurch(38.0, 12.0 / 0.432, 30.0, TowerTop::Pyramid, placing),
                             LevelOfDetail::Full);
        EXPECT_EQ(BodiesOf(choir, ChurchPart::Window, ChurchPart::Choir).size(), 9U);
        ++checked;
    }
    EXPECT_EQ(checked, 72U);
}

TEST(Church, FitsPiecesThatAreTwoGridUnitsTooLongButNotThree) {
    // The windows of a nave of 26 m, five pieces of 5.2 m, that is `shortGu` too short.
    const auto windowsOf = [](std::int64_t shortGu) {
        Church church = PlacementChurch(38.0, 20.0, 30.0, TowerTop::Pyramid);
        const std::int64_t west = MetresToGu(-9.4);
        const std::int64_t east = west + MetresToGu(26.0) - shortGu;
        const std::int64_t half = MetresToGu(7.2);
        church.mNaveAndChoir = {{west, -half}, {east, -half}, {east, half}, {west, half}};
        return BodiesOf(Checked(church, LevelOfDetail::Full), ChurchPart::Window, ChurchPart::Nave)
            .size();
    };
    EXPECT_EQ(windowsOf(0), 10U);
    EXPECT_EQ(windowsOf(2), 10U);
    EXPECT_EQ(windowsOf(3), 8U);
}

TEST(Church, LeavesOutWindowsTooLowForTheirArch) {
    // A church whose District Kind says nothing has a nave of one storey of 2.8 m, and a tower
    // twice as high.
    for (const double heightM : {3.0, 5.6, 6.0, 6.45, 6.5, 6.6, 8.0}) {
        for (const LevelOfDetail detail : kLevels) {
            SCOPED_TRACE(heightM);
            Checked(PlacementChurch(50.0, 26.0, heightM, TowerTop::Pyramid), detail);
            Checked(PlacementChurch(26.0, 12.0, heightM, TowerTop::Pyramid), detail);
        }
    }
    const auto towerWindows = [](double heightM) {
        return BodiesOf(Checked(PlacementChurch(26.0, 12.0, heightM, TowerTop::Pyramid),
                                LevelOfDetail::Simpler),
                        ChurchPart::Window, ChurchPart::Tower)
            .size();
    };
    // Those at the bells stay, two on each side. Those below them are a tenth of the tower high,
    // and their arch 0.65 m: it has to begin 1 mm above their bottom.
    EXPECT_EQ(towerWindows(5.6), 8U);
    EXPECT_EQ(towerWindows(6.505), 8U);
    EXPECT_EQ(towerWindows(6.515), 12U);
}

// --- Churches of other forms.

TEST(Church, MakesAChurchWithoutArms) {
    const std::vector<ChurchBody> bodies =
        Checked(PlacementChurch(38.0, 20.0, 30.0, TowerTop::Spire), LevelOfDetail::Full);
    EXPECT_TRUE(BodiesOf(bodies, ChurchPart::Arms).empty());
    // The nave, from -9.4 to 12 m, has four pieces on each side, all with windows.
    EXPECT_EQ(BodiesOf(bodies, ChurchPart::Window, ChurchPart::Nave).size(), 8U);
    EXPECT_EQ(BodiesOf(bodies, ChurchPart::Buttress).size(), 6U);
}

TEST(Church, MakesAChurchWithoutAChoir) {
    Church church = PlacementChurch(38.0, 20.0, 30.0, TowerTop::Pyramid);
    church.mNaveAndChoir = ExampleChurches::Rectangle({}, -9.4, 19.0, -7.2, 7.2);
    const std::vector<ChurchBody> bodies = Checked(church, LevelOfDetail::Full);
    EXPECT_TRUE(BodiesOf(bodies, ChurchPart::Choir).empty());
    const Bounds nave = BoundsOf(Only(bodies, ChurchPart::Nave));
    EXPECT_NEAR(nave.mEast, 19.0, kNearM);
    // A gable at both ends: the ridge reaches them.
    EXPECT_NEAR(nave.mTop, 11.5 + (1.3 * 7.2), kNearM);
    std::size_t gableCorners = 0;
    for (const SolidFace& face : Only(bodies, ChurchPart::Nave).mFaces) {
        for (const SpacePoint& point : face.mPoints) {
            if (std::abs(point.mUp - nave.mTop) < kNearM &&
                (std::abs(point.mEast - 19.0) < kNearM || std::abs(point.mEast + 9.4) < kNearM)) {
                ++gableCorners;
            }
        }
    }
    EXPECT_GT(gableCorners, 0U);
}

TEST(Church, PutsTheRidgeOfANaveWiderThanLongAlongTheChurch) {
    // B = 40 m makes w = 14.4 m, and L = 30 m a nave of 30 - 9.6 - 7 = 13.4 m.
    const Church church = PlacementChurch(30.0, 40.0, 30.0, TowerTop::Onion);
    const std::vector<ChurchBody> bodies = Checked(church, LevelOfDetail::Full);
    const ChurchBody nave = Only(bodies, ChurchPart::Nave);
    const Bounds bounds = BoundsOf(nave);
    EXPECT_NEAR(bounds.mTop, 11.5 + (1.3 * 14.4), kNearM);
    // The ridge runs from the tower to the choir, along the middle.
    double ridgeWest = 1e300;
    double ridgeEast = -1e300;
    for (const SolidFace& face : nave.mFaces) {
        for (const SpacePoint& point : face.mPoints) {
            if (std::abs(point.mUp - bounds.mTop) < kNearM) {
                EXPECT_NEAR(point.mNorth, 0.0, kNearM);
                ridgeWest = std::min(ridgeWest, point.mEast);
                ridgeEast = std::max(ridgeEast, point.mEast);
            }
        }
    }
    EXPECT_NEAR(ridgeWest, -15.0 + 9.6, kNearM);
    EXPECT_NEAR(ridgeEast, 15.0 - 7.0, kNearM);
}

// --- The same church elsewhere.

// Whether `moved` is `along` turned by (cosine, sine) about the zero point and moved by `east` and
// `north` metres, to 1 mm, point by point. The triangles are the same, but that a face of four
// corners may be cut along its other diagonal: the rounding to the grid decides which is shorter.
void ExpectSameMesh(const FacadeMesh& along, const FacadeMesh& moved, double cosine, double sine,
                    double eastM, double northM) {
    ASSERT_EQ(along.mPoints.size(), moved.mPoints.size());
    ASSERT_EQ(along.mTriangles.size(), moved.mTriangles.size());
    std::size_t otherDiagonals = 0;
    for (std::size_t t = 0; t < along.mTriangles.size(); ++t) {
        if (along.mTriangles[t] == moved.mTriangles[t]) {
            continue;
        }
        ASSERT_LT(t + 1, along.mTriangles.size());
        const auto cornersOf = [&t](const FacadeMesh& mesh) {
            std::set<std::uint32_t> corners;
            for (const std::size_t i : {t, t + 1}) {
                corners.insert(mesh.mTriangles[i].begin(), mesh.mTriangles[i].end());
            }
            return corners;
        };
        EXPECT_EQ(cornersOf(along).size(), 4U) << "triangle " << t;
        EXPECT_EQ(cornersOf(along), cornersOf(moved)) << "triangle " << t;
        ++otherDiagonals;
        ++t;
    }
    EXPECT_LE(otherDiagonals, 4U);
    double farthestM = 0.0;
    for (std::size_t p = 0; p < along.mPoints.size(); ++p) {
        const auto& a = along.mPoints[p];
        const auto& b = moved.mPoints[p];
        const double east = static_cast<double>(a.mPosition[0]);
        const double north = -static_cast<double>(a.mPosition[2]);
        const double wantEast = (east * cosine) - (north * sine) + eastM;
        const double wantNorth = (east * sine) + (north * cosine) + northM;
        farthestM = std::max({farthestM, std::abs(static_cast<double>(b.mPosition[0]) - wantEast),
                              std::abs(-static_cast<double>(b.mPosition[2]) - wantNorth),
                              std::abs(static_cast<double>(b.mPosition[1] - a.mPosition[1]))});
        const double normalEast = static_cast<double>(a.mNormal[0]);
        const double normalNorth = -static_cast<double>(a.mNormal[2]);
        EXPECT_NEAR(static_cast<double>(b.mNormal[0]), (normalEast * cosine) - (normalNorth * sine),
                    1e-3);
        EXPECT_NEAR(-static_cast<double>(b.mNormal[2]),
                    (normalEast * sine) + (normalNorth * cosine), 1e-3);
        EXPECT_NEAR(static_cast<double>(b.mNormal[1]), static_cast<double>(a.mNormal[1]), 1e-3);
    }
    EXPECT_LE(farthestM, 0.001);
}

TEST(Church, MakesAChurchAtFortyFiveDegreesAsOneAlongTheGridTurned) {
    const double half = std::sqrt(0.5);
    for (const TowerTop top : kTops) {
        for (const LevelOfDetail detail : kLevels) {
            SCOPED_TRACE(ExampleChurches::NameOf(top));
            // A tower of 10 m, which is whole grid units along the grid: the 9.6 m of Placement
            // are rounded by 0.4 units there, which the spire's 5.2 a makes 2.3 mm.
            const Church alongGrid = PlacementChurch(50.0, 26.0, 37.0, top, {}, 10.0);
            Checked(alongGrid, detail);
            const FacadeMesh along = MakeChurch(alongGrid, detail);
            const Church turned =
                PlacementChurch(50.0, 26.0, 37.0, top, ExampleChurches::Turned45(), 10.0);
            Checked(turned, detail);
            ExpectSameMesh(along, MakeChurch(turned, detail), half, half, 0.0, 0.0);
        }
    }
}

TEST(Church, MakesAChurchFarFromTheZeroPointAsOneNearItMoved) {
    for (const TowerTop top : kTops) {
        SCOPED_TRACE(ExampleChurches::NameOf(top));
        const FacadeMesh near = MakeChurch(LargeChurch(top), LevelOfDetail::Full);
        const Church far = LargeChurch(top, ExampleChurches::FarFromZero());
        Checked(far, LevelOfDetail::Full);
        ExpectSameMesh(near, MakeChurch(far, LevelOfDetail::Full), 1.0, 0.0, 1500.0, -1200.0);
    }
}

// --- The turret of the old town hall.

Building TownHall(RoofKind roof) {
    const std::int64_t halfLong = MetresToGu(10.0);
    const std::int64_t halfDeep = MetresToGu(6.0);
    return Building{.mOutline = {{-halfLong, -halfDeep},
                                 {halfLong, -halfDeep},
                                 {halfLong, halfDeep},
                                 {-halfLong, halfDeep}},
                    .mSides = {EdgeSide::Street, EdgeSide::Other, EdgeSide::Other, EdgeSide::Other},
                    .mWallBottomM = 0.0,
                    .mEavesM = 10.0,
                    .mRoof = roof,
                    .mSlope = 1.0,
                    .mParapetM = 0.0,
                    .mZero = {}};
}

// The bounds of a mesh in metres east, north and up.
Bounds BoundsOfMesh(const FacadeMesh& mesh) {
    Bounds bounds;
    for (const auto& point : mesh.mPoints) {
        bounds.Add({static_cast<double>(point.mPosition[0]),
                    -static_cast<double>(point.mPosition[2]),
                    static_cast<double>(point.mPosition[1])});
    }
    return bounds;
}

// The turret's mesh as one closed body.
ChurchBody BodyOfMesh(const FacadeMesh& mesh) {
    ChurchBody body;
    for (const auto& triangle : mesh.mTriangles) {
        SolidFace face;
        for (const std::uint32_t index : triangle) {
            const auto& position = mesh.mPoints[index].mPosition;
            face.mPoints.push_back({static_cast<double>(position[0]),
                                    -static_cast<double>(position[2]),
                                    static_cast<double>(position[1])});
        }
        face.mTriangles = {{0, 1, 2}};
        body.mFaces.push_back(std::move(face));
    }
    return body;
}

void ExpectTurretOver(RoofKind roof) {
    const Building building = TownHall(roof);
    const BuildingMesh mesh = MakeBuildingMesh(building);
    ASSERT_EQ(mesh.mRoof, roof);
    const FacadeMesh turret = MakeTownHallTurret(building, mesh);
    EXPECT_EQ(FacadeChecks::FaultOf(turret), "");
    EXPECT_EQ(ChurchChecks::ClosedFaultOf(BodyOfMesh(turret)), "");
    // The ridge lies 6 m above the eaves, along the east, over the middle.
    const Bounds bounds = BoundsOfMesh(turret);
    EXPECT_NEAR(bounds.mWest, -1.3, kNearM);
    EXPECT_NEAR(bounds.mEast, 1.3, kNearM);
    EXPECT_NEAR(bounds.mSouth, -1.3, kNearM);
    EXPECT_NEAR(bounds.mNorth, 1.3, kNearM);
    // The roof falls by 1.3 m to the turret's sides, and its walls begin 0.1 m below that.
    EXPECT_NEAR(bounds.mBottom, 16.0 - 1.3 - 0.1, kNearM);
    EXPECT_NEAR(bounds.mTop, 16.0 + 2.6 + (2.2 * 1.3), kNearM);
    ASSERT_EQ(turret.mParts.size(), 2U);
    EXPECT_EQ(turret.mParts[0].mColour, Colour("white"));
    EXPECT_EQ(turret.mParts[1].mColour, Colour("slate"));
    EXPECT_EQ(turret.mParts[0].mTriangleCount, 8U);
    EXPECT_EQ(turret.mParts[1].mTriangleCount, 4U);
}

TEST(TownHallTurret, StandsOverTheMiddleOfTheRidgeOfAGabledRoof) {
    ExpectTurretOver(RoofKind::Gabled);
}

TEST(TownHallTurret, StandsOverTheMiddleOfTheRidgeOfAHippedRoof) {
    ExpectTurretOver(RoofKind::Hipped);
}

TEST(TownHallTurret, StandsOverTheTipOfAPyramid) {
    Building building = TownHall(RoofKind::Hipped);
    const std::int64_t half = MetresToGu(5.0);
    building.mOutline = {{-half, -half}, {half, -half}, {half, half}, {-half, half}};
    const FacadeMesh turret = MakeTownHallTurret(building, MakeBuildingMesh(building));
    EXPECT_EQ(FacadeChecks::FaultOf(turret), "");
    EXPECT_EQ(ChurchChecks::ClosedFaultOf(BodyOfMesh(turret)), "");
    const Bounds bounds = BoundsOfMesh(turret);
    EXPECT_NEAR(bounds.mWest + bounds.mEast, 0.0, kNearM);
    EXPECT_NEAR(bounds.mSouth + bounds.mNorth, 0.0, kNearM);
    EXPECT_NEAR(bounds.mBottom, 15.0 - 1.3 - 0.1, kNearM);
}

// The height of the roof of `mesh` at a point of the ground, or nothing where it has none there.
std::optional<double> RoofHeightAt(const BuildingMesh& mesh, double east, double north) {
    std::optional<double> highest;
    for (const auto& triangle : mesh.mTriangles) {
        const auto& a = mesh.mPoints[triangle[0]].mPosition;
        const auto& b = mesh.mPoints[triangle[1]].mPosition;
        const auto& c = mesh.mPoints[triangle[2]].mPosition;
        const auto cross = [](double e1, double n1, double e2, double n2) {
            return (e1 * n2) - (n1 * e2);
        };
        const double bEast = static_cast<double>(b[0] - a[0]);
        const double bNorth = static_cast<double>(a[2] - b[2]);
        const double cEast = static_cast<double>(c[0] - a[0]);
        const double cNorth = static_cast<double>(a[2] - c[2]);
        const double twiceArea = cross(bEast, bNorth, cEast, cNorth);
        // Walls have no area as seen from above.
        if (std::abs(twiceArea) < 1e-3) {
            continue;
        }
        const double pEast = east - static_cast<double>(a[0]);
        const double pNorth = north + static_cast<double>(a[2]);
        const double u = cross(pEast, pNorth, cEast, cNorth) / twiceArea;
        const double v = cross(bEast, bNorth, pEast, pNorth) / twiceArea;
        if (u < -1e-4 || v < -1e-4 || u + v > 1.0001) {
            continue;
        }
        const double up = static_cast<double>(a[1]) + (u * static_cast<double>(b[1] - a[1])) +
                          (v * static_cast<double>(c[1] - a[1]));
        highest = std::max(highest.value_or(up), up);
    }
    return highest;
}

// Checks that the turret stands over a ridge at the top of the roof, and that its walls reach into
// the roof all the way round.
void ExpectTurretInTheRoof(const Building& building) {
    const BuildingMesh mesh = MakeBuildingMesh(building);
    ASSERT_EQ(mesh.mRoof, building.mRoof);
    const FacadeMesh turret = MakeTownHallTurret(building, mesh);
    ASSERT_EQ(FacadeChecks::FaultOf(turret), "");
    ASSERT_EQ(ChurchChecks::ClosedFaultOf(BodyOfMesh(turret)), "");
    const Bounds bounds = BoundsOfMesh(turret);
    double ridgeM = 0.0;
    for (const auto& point : mesh.mPoints) {
        ridgeM = std::max(ridgeM, static_cast<double>(point.mPosition[1]));
    }
    // The tip of the pyramid is over the middle.
    std::array<double, 2> middle{};
    std::vector<std::array<double, 2>> corners;
    for (const auto& point : turret.mPoints) {
        const std::array<double, 2> at = {static_cast<double>(point.mPosition[0]),
                                          -static_cast<double>(point.mPosition[2])};
        const double up = static_cast<double>(point.mPosition[1]);
        if (up > bounds.mTop - kNearM) {
            middle = at;
        } else if (up < bounds.mBottom + kNearM) {
            corners.push_back(at);
        }
    }
    EXPECT_NEAR(RoofHeightAt(mesh, middle[0], middle[1]).value_or(0.0), ridgeM, 0.02);
    // Each wall has two corners at the bottom, one after the other.
    ASSERT_EQ(corners.size(), 8U);
    for (std::size_t wall = 0; wall < corners.size(); wall += 2) {
        for (int step = 0; step <= 10; ++step) {
            const double share = static_cast<double>(step) / 10.0;
            const auto& from = corners[wall];
            const auto& to = corners[wall + 1];
            const std::optional<double> roof = RoofHeightAt(
                mesh, from[0] + (share * (to[0] - from[0])), from[1] + (share * (to[1] - from[1])));
            ASSERT_TRUE(roof.has_value());
            EXPECT_LT(bounds.mBottom, *roof - 0.09);
        }
    }
}

TEST(TownHallTurret, ReachesIntoTheRoofAtEverySlope) {
    for (const RoofKind roof : {RoofKind::Gabled, RoofKind::Hipped}) {
        for (const double slope : {0.3, 0.8, 1.2, 2.0}) {
            SCOPED_TRACE(slope);
            Building building = TownHall(roof);
            building.mSlope = slope;
            ExpectTurretInTheRoof(building);
        }
    }
    ExpectTurretInTheRoof(TownHall(RoofKind::Mansard));
    // On a flatter roof, its walls begin 1.0 m below the ridge.
    Building flatter = TownHall(RoofKind::Gabled);
    flatter.mSlope = 0.5;
    const Bounds bounds = BoundsOfMesh(MakeTownHallTurret(flatter, MakeBuildingMesh(flatter)));
    EXPECT_NEAR(bounds.mBottom, 13.0 - 1.0, kNearM);
}

TEST(TownHallTurret, StandsOverARidgeOfABuildingWithWings) {
    using Corners = std::vector<std::array<double, 2>>;
    const std::array<Corners, 5> outlines = {
        // An L with a longer and a shorter wing, one with two as long, a T, a Z and a U.
        Corners{{0, 0}, {24, 0}, {24, 20}, {14, 20}, {14, 10}, {0, 10}},
        Corners{{0, 0}, {24, 0}, {24, 24}, {14, 24}, {14, 10}, {0, 10}},
        Corners{{0, 0}, {30, 0}, {30, 10}, {20, 10}, {20, 24}, {10, 24}, {10, 10}, {0, 10}},
        Corners{{0, 0}, {20, 0}, {20, 10}, {34, 10}, {34, 20}, {10, 20}, {10, 10}, {0, 10}},
        Corners{{0, 0}, {30, 0}, {30, 24}, {20, 24}, {20, 10}, {10, 10}, {10, 24}, {0, 24}}};
    std::size_t checked = 0;
    for (std::size_t shape = 0; shape < outlines.size(); ++shape) {
        const Corners& corners = outlines.at(shape);
        for (int degrees = 0; degrees < 360; degrees += 15) {
            const double turn = static_cast<double>(degrees) * std::acos(-1.0) / 180.0;
            for (std::size_t first = 0; first < corners.size(); ++first) {
                SCOPED_TRACE("outline " + std::to_string(shape) + " at " + std::to_string(degrees) +
                             " degrees from corner " + std::to_string(first));
                Building building = TownHall(RoofKind::Hipped);
                building.mSlope = 1.2;
                building.mOutline.clear();
                for (std::size_t i = 0; i < corners.size(); ++i) {
                    const auto& [east, north] = corners[(first + i) % corners.size()];
                    building.mOutline.push_back(
                        {MetresToGu((east * std::cos(turn)) - (north * std::sin(turn))),
                         MetresToGu((east * std::sin(turn)) + (north * std::cos(turn)))});
                }
                building.mSides.assign(corners.size(), EdgeSide::Other);
                ASSERT_NO_FATAL_FAILURE(ExpectTurretInTheRoof(building));
                ++checked;
            }
        }
    }
    EXPECT_EQ(checked, 24U * (6U + 6U + 8U + 8U + 8U));
}

TEST(TownHallTurret, StandsOverTheMiddleOfARidgeThatAnotherMeets) {
    // The ridge of the T's bar runs from 5 to 25 m, and that of its stem meets it at 13 m.
    Building building = TownHall(RoofKind::Hipped);
    building.mOutline.clear();
    for (const auto& [east, north] : std::vector<std::array<double, 2>>{
             {0, 0}, {30, 0}, {30, 10}, {18, 10}, {18, 24}, {8, 24}, {8, 10}, {0, 10}}) {
        building.mOutline.push_back({MetresToGu(east), MetresToGu(north)});
    }
    building.mSides.assign(building.mOutline.size(), EdgeSide::Other);
    const Bounds bounds = BoundsOfMesh(MakeTownHallTurret(building, MakeBuildingMesh(building)));
    EXPECT_NEAR((bounds.mWest + bounds.mEast) / 2.0, 15.0, kNearM);
    EXPECT_NEAR((bounds.mSouth + bounds.mNorth) / 2.0, 5.0, kNearM);
}

TEST(TownHallTurret, IsNotOnAFlatRoof) {
    const Building building = TownHall(RoofKind::Flat);
    const FacadeMesh turret = MakeTownHallTurret(building, MakeBuildingMesh(building));
    EXPECT_TRUE(turret.mPoints.empty());
    EXPECT_TRUE(turret.mTriangles.empty());
    EXPECT_TRUE(turret.mParts.empty());
}

} // namespace
