#include "Facades/FacadeShapes.hpp"

#include "Facades/Facade.hpp"
#include "Rules/BuildingLook.hpp"
#include "Rules/Colours.hpp"
#include "unit/Facades/ExampleWalls.hpp"

#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <functional>
#include <string>
#include <string_view>
#include <vector>

using CityGrammar::Detail::AddShape;
using CityGrammar::Detail::BuildingLook;
using CityGrammar::Detail::Colours;
using CityGrammar::Detail::FaceSide;
using CityGrammar::Detail::kLimitRoundingM;
using CityGrammar::Detail::LevelOfDetail;
using CityGrammar::Detail::ShapeFace;
using CityGrammar::Detail::ShapePiece;
using CityGrammar::Detail::ShapeSettings;
using CityGrammar::Detail::WallPoint;
using ExampleWalls::ColourIndex;
using ExampleWalls::Look;

namespace {

constexpr double kNear = 1e-9;

// A piece of storey 2 from 4.8 m to 8.3 m, `widthM` wide.
ShapePiece Upper(double widthM = 3.0, double topM = 8.3) {
    return {.mLeftM = 0.0,
            .mRightM = widthM,
            .mBottomM = 4.8,
            .mTopM = topM,
            .mFloorM = 4.8,
            .mStorey = 2};
}

// A piece of the ground floor from the ground to `topM`, `widthM` wide, its floor 0.9 m up.
ShapePiece Ground(double widthM = 3.0, double topM = 4.8) {
    return {.mLeftM = 0.0,
            .mRightM = widthM,
            .mBottomM = 0.0,
            .mTopM = topM,
            .mFloorM = 0.9,
            .mStorey = 1};
}

ShapeSettings Settings(LevelOfDetail detail = LevelOfDetail::Full, bool atStreet = true,
                       const BuildingLook& look = Look()) {
    return {.mDetail = detail, .mAtStreet = atStreet, .mLook = look, .mGroundFloorHeightM = 3.9};
}

std::vector<ShapeFace> Faces(std::string_view shape, const ShapePiece& piece,
                             const ShapeSettings& settings = Settings()) {
    std::vector<ShapeFace> faces;
    AddShape(shape, piece, settings, faces);
    return faces;
}

// A face's box in the wall's frame.
struct Box {
    double mLeftM = 0.0;
    double mRightM = 0.0;
    double mBottomM = 0.0;
    double mTopM = 0.0;
    double mBackM = 0.0;
    double mFrontM = 0.0;
};

Box BoxOf(const ShapeFace& face) {
    Box box{1e9, -1e9, 1e9, -1e9, 1e9, -1e9};
    for (const WallPoint& corner : face.mCorners) {
        box.mLeftM = std::min(box.mLeftM, corner.mAlongM);
        box.mRightM = std::max(box.mRightM, corner.mAlongM);
        box.mBottomM = std::min(box.mBottomM, corner.mUpM);
        box.mTopM = std::max(box.mTopM, corner.mUpM);
        box.mBackM = std::min(box.mBackM, corner.mOutM);
        box.mFrontM = std::max(box.mFrontM, corner.mOutM);
    }
    return box;
}

// The boxes of the faces that look out in the colour called `colour`, from left to right and then
// from the bottom up.
std::vector<Box> Fronts(const std::vector<ShapeFace>& faces, std::string_view colour) {
    std::vector<Box> boxes;
    for (const ShapeFace& face : faces) {
        if (face.mSide == FaceSide::Front && face.mColour == ColourIndex(colour)) {
            boxes.push_back(BoxOf(face));
        }
    }
    std::ranges::sort(boxes, [](const Box& a, const Box& b) {
        return a.mLeftM != b.mLeftM ? a.mLeftM < b.mLeftM : a.mBottomM < b.mBottomM;
    });
    return boxes;
}

// The names of the colours of `faces`, each once, in the order of Colours().
std::vector<std::string_view> ColoursOf(const std::vector<ShapeFace>& faces) {
    std::vector<std::size_t> indices;
    for (const ShapeFace& face : faces) {
        indices.push_back(face.mColour);
    }
    std::ranges::sort(indices);
    const auto [first, last] = std::ranges::unique(indices);
    indices.erase(first, last);
    std::vector<std::string_view> names;
    for (const std::size_t index : indices) {
        names.push_back(Colours()[index].mName);
    }
    return names;
}

void ExpectBox(const Box& box, double leftM, double rightM, double bottomM, double topM,
               double outM) {
    EXPECT_NEAR(box.mLeftM, leftM, kNear);
    EXPECT_NEAR(box.mRightM, rightM, kNear);
    EXPECT_NEAR(box.mBottomM, bottomM, kNear);
    EXPECT_NEAR(box.mTopM, topM, kNear);
    EXPECT_NEAR(box.mFrontM, outM, kNear);
    EXPECT_NEAR(box.mBackM, outM, kNear);
}

// Whether the faces of a box over `left` to `right` and `bottom` to `top`, from `back` to `front`,
// are among `faces` in `colour`: a front, a top, a bottom and two sides, and no back.
void ExpectSolid(const std::vector<ShapeFace>& faces, std::string_view colour, double leftM,
                 double rightM, double bottomM, double topM, double backM, double frontM) {
    std::array<int, 5> sides{};
    for (const ShapeFace& face : faces) {
        if (face.mColour != ColourIndex(colour)) {
            continue;
        }
        const Box box = BoxOf(face);
        if (std::fabs(box.mLeftM - (face.mSide == FaceSide::Right ? rightM : leftM)) > kNear ||
            std::fabs(box.mRightM - (face.mSide == FaceSide::Left ? leftM : rightM)) > kNear ||
            std::fabs(box.mBottomM - (face.mSide == FaceSide::Top ? topM : bottomM)) > kNear ||
            std::fabs(box.mTopM - (face.mSide == FaceSide::Bottom ? bottomM : topM)) > kNear ||
            std::fabs(box.mBackM - (face.mSide == FaceSide::Front ? frontM : backM)) > kNear ||
            std::fabs(box.mFrontM - frontM) > kNear) {
            continue;
        }
        ++sides.at(static_cast<std::size_t>(face.mSide));
    }
    EXPECT_EQ(sides, (std::array<int, 5>{1, 1, 1, 1, 1})) << colour;
}

} // namespace

// ---- Window

TEST(FacadeShapes, PutsAWindowInTheMiddleOfItsPieceWithItsSillAboveTheFloor) {
    const std::vector<ShapeFace> faces = Faces("Window", Upper());
    EXPECT_EQ(ColoursOf(faces), (std::vector<std::string_view>{"white_frame", "glass"}));
    // 1.15 m wide in the middle of 3 m, from 4.8 + 0.85 m up to 2.1 m higher.
    const std::vector<Box> frames = Fronts(faces, "white_frame");
    ASSERT_EQ(frames.size(), 1U);
    ExpectBox(frames[0], 0.925 - 0.07, 2.075 + 0.07, 5.65 - 0.07, 7.75 + 0.07, 0.06);
    // Higher than 1.7 m with white frames: four panes, cut at 70 % of the height.
    const std::vector<Box> panes = Fronts(faces, "glass");
    ASSERT_EQ(panes.size(), 4U);
    const double cutM = 5.65 + (0.7 * 2.1);
    ExpectBox(panes[0], 0.925 + 0.09, 1.5 - 0.035, 5.65 + 0.09, cutM - 0.04, 0.09);
    ExpectBox(panes[1], 0.925 + 0.09, 1.5 - 0.035, cutM + 0.04, 7.75 - 0.09, 0.09);
    ExpectBox(panes[2], 1.5 + 0.035, 2.075 - 0.09, 5.65 + 0.09, cutM - 0.04, 0.09);
    ExpectBox(panes[3], 1.5 + 0.035, 2.075 - 0.09, cutM + 0.04, 7.75 - 0.09, 0.09);
}

TEST(FacadeShapes, GivesAWindowTwoPanesWhenItIsLowAndOneWhenItIsNarrowWithDarkFrames) {
    const std::vector<ShapeFace> low = Faces(
        "Window", Upper(), Settings(LevelOfDetail::Full, true, Look("white_frame", 1.15, 1.6)));
    EXPECT_EQ(Fronts(low, "glass").size(), 2U);
    const std::vector<ShapeFace> dark =
        Faces("Window", Upper(), Settings(LevelOfDetail::Full, true, Look("dark_frame")));
    EXPECT_EQ(Fronts(dark, "dark_frame").size(), 1U);
    ASSERT_EQ(Fronts(dark, "glass").size(), 1U);
    ExpectBox(Fronts(dark, "glass")[0], 1.015, 1.985, 5.74, 7.66, 0.09);
    // Wide and dark: two panes, not cut again.
    const std::vector<ShapeFace> wide =
        Faces("Window", Upper(), Settings(LevelOfDetail::Full, true, Look("dark_frame", 2.0, 2.1)));
    EXPECT_EQ(Fronts(wide, "glass").size(), 2U);
}

TEST(FacadeShapes, GivesASimplerWindowOneFrameAndOnePaneAtTheStreetAndElsewhereOnlyThePane) {
    const std::vector<ShapeFace> street =
        Faces("Window", Upper(), Settings(LevelOfDetail::Simpler));
    ASSERT_EQ(street.size(), 2U);
    ExpectBox(Fronts(street, "white_frame").at(0), 0.855, 2.145, 5.58, 7.82, 0.06);
    ExpectBox(Fronts(street, "glass").at(0), 1.015, 1.985, 5.74, 7.66, 0.09);
    const std::vector<ShapeFace> yard =
        Faces("Window", Upper(), Settings(LevelOfDetail::Simpler, false));
    ASSERT_EQ(yard.size(), 1U);
    ExpectBox(Fronts(yard, "glass").at(0), 1.015, 1.985, 5.74, 7.66, 0.09);
}

TEST(FacadeShapes, NarrowsAWindowToLeave35CentimetresFreeAndLeavesOneNarrowerThan45Plain) {
    for (const LevelOfDetail detail : {LevelOfDetail::Full, LevelOfDetail::Simpler}) {
        const std::vector<ShapeFace> fits = Faces("Window", Upper(0.801), Settings(detail));
        ASSERT_FALSE(Fronts(fits, "white_frame").empty());
        const Box frame = Fronts(fits, "white_frame")[0];
        EXPECT_NEAR(frame.mRightM - frame.mLeftM, 0.451 + 0.14, kNear);
        EXPECT_TRUE(Faces("Window", Upper(0.799), Settings(detail)).empty());
    }
}

TEST(FacadeShapes, MovesAWindowDownBelowTheTopOfItsPieceButNotBelowItsBottom) {
    for (const LevelOfDetail detail : {LevelOfDetail::Full, LevelOfDetail::Simpler}) {
        // 4.8 + 0.85 + 2.1 = 7.75 is above 7.6 - 0.1, so it moves down by 0.25 m.
        const std::vector<ShapeFace> moved = Faces("Window", Upper(3.0, 7.6), Settings(detail));
        ASSERT_FALSE(Fronts(moved, "white_frame").empty());
        EXPECT_NEAR(Fronts(moved, "white_frame")[0].mTopM, 7.5 + 0.07, kNear);
        // It fits when the piece is 0.1 + 2.1 + 0.1 m high.
        EXPECT_FALSE(Faces("Window", Upper(3.0, 4.8 + 2.301), Settings(detail)).empty());
        EXPECT_TRUE(Faces("Window", Upper(3.0, 4.8 + 2.299), Settings(detail)).empty());
    }
}

// ---- ShutteredWindow

TEST(FacadeShapes, PutsAShutterOnEachSideOfAWindowWhenTheyFit) {
    for (const LevelOfDetail detail : {LevelOfDetail::Full, LevelOfDetail::Simpler}) {
        // The window and two shutters of half its width, 0.05 m away: 2.4 m.
        const std::vector<ShapeFace> faces =
            Faces("ShutteredWindow", Upper(2.401), Settings(detail));
        const std::vector<Box> shutters = Fronts(faces, "shutter");
        ASSERT_EQ(shutters.size(), 2U);
        const double middleM = 2.401 / 2.0;
        ExpectBox(shutters[0], middleM - 0.575 - 0.05 - 0.575, middleM - 0.575 - 0.05, 5.65, 7.75,
                  0.09);
        ExpectBox(shutters[1], middleM + 0.575 + 0.05, middleM + 0.575 + 0.05 + 0.575, 5.65, 7.75,
                  0.09);
        EXPECT_EQ(Fronts(faces, "glass").size(), detail == LevelOfDetail::Full ? 4U : 1U);
        // Without room for the shutters, the window stays.
        const std::vector<ShapeFace> narrow =
            Faces("ShutteredWindow", Upper(2.399), Settings(detail));
        EXPECT_TRUE(Fronts(narrow, "shutter").empty());
        EXPECT_FALSE(Fronts(narrow, "glass").empty());
        EXPECT_FALSE(Faces("ShutteredWindow", Upper(0.801), Settings(detail)).empty());
        EXPECT_TRUE(Faces("ShutteredWindow", Upper(0.799), Settings(detail)).empty());
    }
}

// ---- TimberWall and TimberWindow

TEST(FacadeShapes, FramesATimberWallWithPostsBeamsARailAndABrace) {
    for (const LevelOfDetail detail : {LevelOfDetail::Full, LevelOfDetail::Simpler}) {
        const std::vector<ShapeFace> faces = Faces("TimberWall", Upper(2.0), Settings(detail));
        EXPECT_EQ(ColoursOf(faces), (std::vector<std::string_view>{"timber"}));
        ASSERT_EQ(faces.size(), 6U);
        const std::vector<Box> timber = Fronts(faces, "timber");
        // Half a post at each side, the beams, the rail with its top at the sill, and the brace.
        ExpectBox(timber[0], 0.0, 0.085, 4.8, 8.3, 0.03);
        ExpectBox(timber[1], 0.085, 1.915, 4.8, 4.8 + 0.22, 0.03);
        ExpectBox(timber[2], 0.085, 1.915, 4.8 + 0.22, 8.3 - 0.18, 0.03);
        ExpectBox(timber[3], 0.085, 1.915, 5.65 - 0.13, 5.65, 0.03);
        ExpectBox(timber[4], 0.085, 1.915, 8.3 - 0.18, 8.3, 0.03);
        ExpectBox(timber[5], 1.915, 2.0, 4.8, 8.3, 0.03);
        // The brace runs from corner to corner and is 0.15 m wide across.
        const std::array<WallPoint, 4>& brace = faces[5].mCorners;
        const double runM = brace[2].mAlongM - brace[1].mAlongM;
        const double riseM = brace[2].mUpM - brace[1].mUpM;
        const double widthM = (brace[1].mAlongM - brace[0].mAlongM) * riseM /
                              std::sqrt((runM * runM) + (riseM * riseM));
        EXPECT_NEAR(widthM, 0.15, kNear);
        EXPECT_NEAR(brace[0].mAlongM, 0.085, kNear);
        EXPECT_NEAR(brace[0].mUpM, 5.02, kNear);
        EXPECT_NEAR(brace[2].mAlongM, 1.915, kNear);
        EXPECT_NEAR(brace[2].mUpM, 8.12, kNear);
    }
}

TEST(FacadeShapes, LeavesTimberFramingPlainWhenItsPostsAndBeamsLeaveNoRoom) {
    for (const std::string_view shape : {"TimberWall", "TimberWindow"}) {
        for (const LevelOfDetail detail : {LevelOfDetail::Full, LevelOfDetail::Simpler}) {
            EXPECT_FALSE(Faces(shape, Upper(0.172), Settings(detail)).empty()) << shape;
            EXPECT_TRUE(Faces(shape, Upper(0.168), Settings(detail)).empty()) << shape;
            EXPECT_FALSE(Faces(shape, Upper(2.0, 4.8 + 0.402), Settings(detail)).empty()) << shape;
            EXPECT_TRUE(Faces(shape, Upper(2.0, 4.8 + 0.398), Settings(detail)).empty()) << shape;
        }
    }
}

TEST(FacadeShapes, PutsAWindowInTimberFramingWithoutABraceAndStopsTheRailAtIt) {
    for (const LevelOfDetail detail : {LevelOfDetail::Full, LevelOfDetail::Simpler}) {
        const std::vector<ShapeFace> faces = Faces("TimberWindow", Upper(2.0), Settings(detail));
        const std::vector<Box> timber = Fronts(faces, "timber");
        // Two posts, two beams and the rail in two pieces, no brace.
        ASSERT_EQ(timber.size(), 6U);
        ExpectBox(timber[1], 0.085, 1.915, 4.8, 5.02, 0.03);
        ExpectBox(timber[2], 0.085, 0.425 - 0.07, 5.52, 5.65, 0.03);
        ExpectBox(timber[4], 1.575 + 0.07, 1.915, 5.52, 5.65, 0.03);
        ASSERT_EQ(Fronts(faces, "white_frame").size(), 1U);
        ExpectBox(Fronts(faces, "white_frame")[0], 0.355, 1.645, 5.58, 7.82, 0.06);
        EXPECT_EQ(Fronts(faces, "glass").size(), detail == LevelOfDetail::Full ? 4U : 1U);
        // Too narrow for the window: the framing stays, its rail all the way.
        const std::vector<ShapeFace> narrow = Faces("TimberWindow", Upper(0.799), Settings(detail));
        EXPECT_TRUE(Fronts(narrow, "glass").empty());
        EXPECT_EQ(Fronts(narrow, "timber").size(), 5U);
        EXPECT_EQ(Fronts(Faces("TimberWindow", Upper(0.801), Settings(detail)), "glass").empty(),
                  false);
    }
}

// ---- Door and Gateway

TEST(FacadeShapes, PutsADoorWithAFrameALeafAndGlassAtTheBottomOfItsPiece) {
    const std::vector<ShapeFace> faces = Faces("Door", Ground());
    EXPECT_EQ(ColoursOf(faces), (std::vector<std::string_view>{"light_trim", "glass", "door"}));
    // 1.6 m wide, from 0.05 m up to three quarters of the ground floor's 3.9 m above that.
    const double topM = 0.05 + (0.75 * 3.9);
    const double glassM = topM - (0.22 * (topM - 0.05));
    ExpectBox(Fronts(faces, "light_trim").at(0), 0.7 - 0.14, 2.3 + 0.14, 0.05, topM + 0.14, 0.06);
    ExpectBox(Fronts(faces, "door").at(0), 0.7, 2.3, 0.05, glassM, 0.09);
    ExpectBox(Fronts(faces, "glass").at(0), 0.7, 2.3, glassM, topM, 0.09);
    // Simpler: a frame and a leaf at the street, elsewhere only the leaf.
    const std::vector<ShapeFace> street = Faces("Door", Ground(), Settings(LevelOfDetail::Simpler));
    EXPECT_EQ(ColoursOf(street), (std::vector<std::string_view>{"light_trim", "door"}));
    ExpectBox(Fronts(street, "door").at(0), 0.7, 2.3, 0.05, topM, 0.09);
    const std::vector<ShapeFace> yard =
        Faces("Door", Ground(), Settings(LevelOfDetail::Simpler, false));
    ASSERT_EQ(yard.size(), 1U);
    ExpectBox(Fronts(yard, "door").at(0), 0.7, 2.3, 0.05, topM, 0.09);
}

TEST(FacadeShapes, MakesAGatewayAsADoorAllInTheColourOfDoors) {
    const std::vector<ShapeFace> faces = Faces("Gateway", Ground(5.0));
    EXPECT_EQ(ColoursOf(faces), (std::vector<std::string_view>{"door"}));
    // Up to 3.2 m wide.
    ExpectBox(Fronts(faces, "door").at(0), 0.9 - 0.14, 4.1 + 0.14, 0.05, 2.975 + 0.14, 0.06);
    EXPECT_EQ(Fronts(faces, "door").size(), 3U);
    const std::vector<ShapeFace> simpler =
        Faces("Gateway", Ground(5.0), Settings(LevelOfDetail::Simpler));
    EXPECT_EQ(ColoursOf(simpler), (std::vector<std::string_view>{"door"}));
    EXPECT_EQ(simpler.size(), 2U);
}

TEST(FacadeShapes, LeavesADoorPlainWhenItIsNarrowerThan45OrLowerThan180Centimetres) {
    for (const std::string_view shape : {"Door", "Gateway"}) {
        for (const LevelOfDetail detail : {LevelOfDetail::Full, LevelOfDetail::Simpler}) {
            EXPECT_FALSE(Faces(shape, Ground(0.801), Settings(detail)).empty()) << shape;
            EXPECT_TRUE(Faces(shape, Ground(0.799), Settings(detail)).empty()) << shape;
            // It ends at least 0.2 m below the top of its piece.
            EXPECT_FALSE(Faces(shape, Ground(3.0, 2.051), Settings(detail)).empty()) << shape;
            EXPECT_TRUE(Faces(shape, Ground(3.0, 2.049), Settings(detail)).empty()) << shape;
        }
    }
}

// ---- Shops

TEST(FacadeShapes, FillsAPieceWithAShopWindowOfPanesAtMost280Wide) {
    const std::vector<ShapeFace> faces = Faces("Shops", Ground(8.0));
    EXPECT_EQ(ColoursOf(faces), (std::vector<std::string_view>{"white_frame", "glass"}));
    // From 0.3 m above the floor at 0.9 m to 0.4 m below the top.
    ExpectBox(Fronts(faces, "white_frame").at(0), 0.25, 7.75, 1.2, 4.4, 0.06);
    const std::vector<Box> panes = Fronts(faces, "glass");
    ASSERT_EQ(panes.size(), 3U);
    const double paneM = (7.3 - 0.2) / 3.0;
    for (std::size_t i = 0; i < panes.size(); ++i) {
        const double leftM = 0.35 + (static_cast<double>(i) * (paneM + 0.1));
        ExpectBox(panes[i], leftM, leftM + paneM, 1.3, 4.3, 0.09);
    }
    const std::vector<ShapeFace> street =
        Faces("Shops", Ground(8.0), Settings(LevelOfDetail::Simpler));
    ASSERT_EQ(street.size(), 2U);
    ExpectBox(Fronts(street, "glass").at(0), 0.35, 7.65, 1.3, 4.3, 0.09);
    const std::vector<ShapeFace> yard =
        Faces("Shops", Ground(8.0), Settings(LevelOfDetail::Simpler, false));
    ASSERT_EQ(yard.size(), 1U);
    EXPECT_EQ(ColoursOf(yard), (std::vector<std::string_view>{"glass"}));
}

TEST(FacadeShapes, LeavesAShopWindowUnder1MetreEitherWayPlain) {
    for (const LevelOfDetail detail : {LevelOfDetail::Full, LevelOfDetail::Simpler}) {
        EXPECT_FALSE(Faces("Shops", Ground(1.501), Settings(detail)).empty());
        EXPECT_TRUE(Faces("Shops", Ground(1.499), Settings(detail)).empty());
        // 0.9 + 0.3 + 1 + 0.4 m high.
        EXPECT_FALSE(Faces("Shops", Ground(8.0, 2.601), Settings(detail)).empty());
        EXPECT_TRUE(Faces("Shops", Ground(8.0, 2.599), Settings(detail)).empty());
    }
}

// ---- Balcony

TEST(FacadeShapes, PutsASlabAndARailingInFrontOfATallWindow) {
    const std::vector<ShapeFace> faces = Faces("Balcony", Upper());
    EXPECT_EQ(ColoursOf(faces),
              (std::vector<std::string_view>{"concrete", "white_frame", "glass", "railing"}));
    // The window reaches from 0.1 m above the floor to where a `Window` ends.
    ExpectBox(Fronts(faces, "white_frame").at(0), 0.855, 2.145, 4.83, 7.82, 0.06);
    ExpectSolid(faces, "concrete", 0.0, 3.0, 4.6, 4.8, 0.0, 1.5);
    ExpectSolid(faces, "railing", 0.0, 3.0, 4.92, 5.85, 1.44, 1.5);
    ExpectSolid(faces, "railing", 0.0, 0.06, 4.92, 5.85, 0.0, 1.44);
    ExpectSolid(faces, "railing", 2.94, 3.0, 4.92, 5.85, 0.0, 1.44);
    EXPECT_EQ(faces.size(), 1U + 4U + (5U * 4U));
    // At most 3.2 m wide.
    const std::vector<ShapeFace> wide = Faces("Balcony", Upper(5.0));
    ExpectSolid(wide, "concrete", 0.9, 4.1, 4.6, 4.8, 0.0, 1.5);
}

TEST(FacadeShapes, GivesASimplerBalconyOneBoxInsteadOfSlabAndRailing) {
    const std::vector<ShapeFace> faces =
        Faces("Balcony", Upper(), Settings(LevelOfDetail::Simpler));
    EXPECT_EQ(ColoursOf(faces), (std::vector<std::string_view>{"white_frame", "glass", "railing"}));
    ExpectSolid(faces, "railing", 0.0, 3.0, 4.6, 5.85, 0.0, 1.5);
    EXPECT_EQ(faces.size(), 2U + 5U);
}

TEST(FacadeShapes, MakesABalconyInTheGroundFloorOnlyItsWindow) {
    for (const LevelOfDetail detail : {LevelOfDetail::Full, LevelOfDetail::Simpler}) {
        const std::vector<ShapeFace> faces = Faces("Balcony", Ground(), Settings(detail));
        EXPECT_TRUE(Fronts(faces, "railing").empty());
        EXPECT_TRUE(Fronts(faces, "concrete").empty());
        ASSERT_FALSE(Fronts(faces, "white_frame").empty());
        EXPECT_NEAR(Fronts(faces, "white_frame")[0].mBottomM, 0.93, kNear);
    }
}

TEST(FacadeShapes, MakesABalconyOnlyItsWindowWhenItsRailingWouldReachAboveThePiece) {
    // A piece from 2 m to `topM`, with its floor 4.5 m up: the railing ends 1.05 m above that.
    const auto piece = [](double topM) {
        return ShapePiece{.mLeftM = 0.0,
                          .mRightM = 3.0,
                          .mBottomM = 2.0,
                          .mTopM = topM,
                          .mFloorM = 4.5,
                          .mStorey = 2};
    };
    for (const LevelOfDetail detail : {LevelOfDetail::Full, LevelOfDetail::Simpler}) {
        const std::vector<ShapeFace> fits = Faces("Balcony", piece(5.551), Settings(detail));
        EXPECT_FALSE(Fronts(fits, "railing").empty());
        const std::vector<ShapeFace> above = Faces("Balcony", piece(5.549), Settings(detail));
        EXPECT_TRUE(Fronts(above, "railing").empty());
        EXPECT_TRUE(Fronts(above, "concrete").empty());
        EXPECT_FALSE(Fronts(above, "glass").empty());
    }
}

TEST(FacadeShapes, LeavesABalconyPlainWhenItsWindowDoesNotFit) {
    for (const LevelOfDetail detail : {LevelOfDetail::Full, LevelOfDetail::Simpler}) {
        EXPECT_FALSE(Fronts(Faces("Balcony", Upper(0.801), Settings(detail)), "railing").empty());
        EXPECT_TRUE(Faces("Balcony", Upper(0.799), Settings(detail)).empty());
    }
}

// ---- Cornice and Band

TEST(FacadeShapes, MakesACorniceABoxThatSticksOutAsFarAsItIsHighAtMost60Centimetres) {
    for (const LevelOfDetail detail : {LevelOfDetail::Full, LevelOfDetail::Simpler}) {
        const ShapePiece low{.mLeftM = 2.0, .mRightM = 9.0, .mBottomM = 15.0, .mTopM = 15.45};
        const std::vector<ShapeFace> faces = Faces("Cornice", low, Settings(detail));
        EXPECT_EQ(faces.size(), 5U);
        ExpectSolid(faces, "light_trim", 2.0, 9.0, 15.0, 15.45, 0.0, 0.45);
        const ShapePiece high{.mLeftM = 2.0, .mRightM = 9.0, .mBottomM = 15.0, .mTopM = 16.0};
        ExpectSolid(Faces("Cornice", high, Settings(detail)), "light_trim", 2.0, 9.0, 15.0, 16.0,
                    0.0, 0.6);
    }
}

TEST(FacadeShapes, MakesABandABoxThatSticksOut14Centimetres) {
    for (const LevelOfDetail detail : {LevelOfDetail::Full, LevelOfDetail::Simpler}) {
        const ShapePiece piece{.mLeftM = 2.0, .mRightM = 9.0, .mBottomM = 4.8, .mTopM = 5.1};
        const std::vector<ShapeFace> faces = Faces("Band", piece, Settings(detail));
        EXPECT_EQ(faces.size(), 5U);
        ExpectSolid(faces, "light_trim", 2.0, 9.0, 4.8, 5.1, 0.0, 0.14);
    }
}

TEST(FacadeShapes, LeavesOutACorniceOrBandThinnerThanAMillimetre) {
    for (const std::string_view shape : {"Cornice", "Band"}) {
        for (const LevelOfDetail detail : {LevelOfDetail::Full, LevelOfDetail::Simpler}) {
            const ShapePiece fits{.mLeftM = 0.0, .mRightM = 9.0, .mBottomM = 4.8, .mTopM = 4.8011};
            const ShapePiece thin{.mLeftM = 0.0, .mRightM = 9.0, .mBottomM = 4.8, .mTopM = 4.8009};
            EXPECT_EQ(Faces(shape, fits, Settings(detail)).size(), 5U) << shape;
            EXPECT_TRUE(Faces(shape, thin, Settings(detail)).empty()) << shape;
        }
    }
}

// ---- Plain and the Shapes of a roof

TEST(FacadeShapes, GivesPlainAndTheShapesOfARoofNothing) {
    for (const std::string_view shape : {"Plain", "Dormer", "Chimney", "SolarPanels"}) {
        for (const LevelOfDetail detail : {LevelOfDetail::Full, LevelOfDetail::Simpler}) {
            EXPECT_TRUE(Faces(shape, Upper(), Settings(detail)).empty()) << shape;
        }
    }
}

TEST(FacadeShapes, KeepsEveryShapeInsideItsPieceButTheSlabOfABalcony) {
    std::size_t checked = 0;
    for (const std::string_view shape :
         {"Window", "ShutteredWindow", "TimberWall", "TimberWindow", "Door", "Gateway", "Shops",
          "Balcony", "Cornice", "Band"}) {
        for (const LevelOfDetail detail : {LevelOfDetail::Full, LevelOfDetail::Simpler}) {
            for (const ShapePiece& piece : {Upper(), Upper(0.9, 7.2), Ground(), Ground(1.2, 2.3)}) {
                for (const ShapeFace& face : Faces(shape, piece, Settings(detail))) {
                    const Box box = BoxOf(face);
                    const bool below = face.mColour == ColourIndex("concrete") ||
                                       face.mColour == ColourIndex("railing");
                    EXPECT_GE(box.mLeftM, piece.mLeftM - kNear) << shape;
                    EXPECT_LE(box.mRightM, piece.mRightM + kNear) << shape;
                    EXPECT_GE(box.mBottomM, piece.mBottomM - (below ? 0.2 : 0.0) - kNear) << shape;
                    EXPECT_LE(box.mTopM, piece.mTopM + kNear) << shape;
                    EXPECT_GE(box.mBackM, 0.0) << shape;
                    ++checked;
                }
            }
        }
    }
    EXPECT_GT(checked, 200U);
}

// ---- Limits

TEST(FacadeShapes, DecidesEveryLimitAlikeWhereverThePieceLies) {
    // The piece numbered `i` of many side by side and above each other, whose sides are sums that
    // a `double` rounds, each a little differently.
    const auto piece = [](int i, double widthM, double heightM) {
        const double leftM = i * 1.9;
        const double bottomM = 3.5 + (i * 2.5);
        return ShapePiece{.mLeftM = leftM,
                          .mRightM = leftM + widthM,
                          .mBottomM = bottomM,
                          .mTopM = bottomM + heightM,
                          .mFloorM = bottomM,
                          .mStorey = 2};
    };
    const auto withLook = [](const BuildingLook& look) {
        return Settings(LevelOfDetail::Full, true, look);
    };
    // A Shape in the piece numbered `i`, `beyondM` past one of its limits, and how many faces that
    // look out it has in one colour at the limit and past it.
    struct Limit {
        std::string mName;
        std::string_view mColour;
        std::size_t mAtLimit = 0;
        std::size_t mPastLimit = 0;
        std::function<std::vector<ShapeFace>(int i, double beyondM)> mFaces;
    };
    const std::vector<Limit> limits = {
        {"a window 0.45 wide", "white_frame", 1, 0,
         [&](int i, double beyondM) { return Faces("Window", piece(i, 0.8 - beyondM, 3.5)); }},
        {"a window 0.1 above the bottom", "white_frame", 1, 0,
         [&](int i, double beyondM) {
             return Faces("Window", piece(i, 3.0, 2.5 - beyondM),
                          withLook(Look("white_frame", 1.0, 2.3)));
         }},
        {"shutters as wide as the piece", "shutter", 2, 0,
         [&](int i, double beyondM) {
             return Faces("ShutteredWindow", piece(i, 1.9 - beyondM, 3.5),
                          withLook(Look("white_frame", 0.9, 1.25)));
         }},
        {"a window 1.7 high", "glass", 2, 4,
         [&](int i, double beyondM) {
             return Faces("Window", piece(i, 3.0, 3.5),
                          withLook(Look("white_frame", 1.0, 1.7 + beyondM)));
         }},
        {"a window 1.7 wide", "glass", 2, 1,
         [&](int i, double beyondM) {
             return Faces("Window", piece(i, 3.0, 3.5),
                          withLook(Look("dark_frame", 1.7 - beyondM, 1.4)));
         }},
        {"a rail on the bottom beam", "timber", 6, 5,
         [&](int i, double beyondM) {
             return Faces("TimberWall", piece(i, 3.0, 2.5),
                          withLook(Look("white_frame", 1.0, 1.4, 0.35 - beyondM)));
         }},
        {"a rail under the top beam", "timber", 6, 5,
         [&](int i, double beyondM) { return Faces("TimberWall", piece(i, 3.0, 1.03 - beyondM)); }},
        {"a door 0.45 wide", "door", 1, 0,
         [&](int i, double beyondM) { return Faces("Door", piece(i, 0.8 - beyondM, 3.5)); }},
        {"a door 1.8 high under the top", "door", 1, 0,
         [&](int i, double beyondM) { return Faces("Door", piece(i, 3.0, 2.05 - beyondM)); }},
        {"a door 1.8 high in a low ground floor", "door", 1, 0,
         [&](int i, double beyondM) {
             ShapeSettings settings = Settings();
             settings.mGroundFloorHeightM = 2.4 - (beyondM / 0.75);
             return Faces("Door", piece(i, 3.0, 3.5), settings);
         }},
        {"a shop window 1 wide", "white_frame", 1, 0,
         [&](int i, double beyondM) { return Faces("Shops", piece(i, 1.5 - beyondM, 3.5)); }},
        {"a shop window 1 high", "white_frame", 1, 0,
         [&](int i, double beyondM) { return Faces("Shops", piece(i, 3.0, 1.7 - beyondM)); }},
        {"a shop pane 2.8 wide", "glass", 1, 2,
         [&](int i, double beyondM) { return Faces("Shops", piece(i, 3.5 + beyondM, 3.5)); }},
        {"a railing up to the top", "railing", 3, 0,
         [&](int i, double beyondM) {
             ShapePiece high = piece(i, 3.0, 3.55 - beyondM);
             high.mFloorM = high.mBottomM + 2.5;
             return Faces("Balcony", high);
         }},
    };
    for (const Limit& limit : limits) {
        for (int i = 0; i < 40; ++i) {
            for (const double beyondM : {0.0, 0.5 * kLimitRoundingM}) {
                EXPECT_EQ(Fronts(limit.mFaces(i, beyondM), limit.mColour).size(), limit.mAtLimit)
                    << limit.mName << ", piece " << i << ", past by " << beyondM;
            }
            EXPECT_EQ(Fronts(limit.mFaces(i, 2.0 * kLimitRoundingM), limit.mColour).size(),
                      limit.mPastLimit)
                << limit.mName << ", piece " << i;
        }
    }
}
