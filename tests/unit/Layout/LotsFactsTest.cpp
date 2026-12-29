#include "Layout/LotsFacts.hpp"

#include "ExampleLayout.hpp"
#include "Geometry/Grid.hpp"
#include "Layout/Layout.hpp"
#include "Rules/Evaluation.hpp"

#include <gtest/gtest.h>

#include <string>
#include <variant>

using CityGrammar::Detail::Block;
using CityGrammar::Detail::BlockDepthM;
using CityGrammar::Detail::FactValues;
using CityGrammar::Detail::GridPoint;
using CityGrammar::Detail::Layout;
using CityGrammar::Detail::LotsFacts;
using CityGrammar::Detail::MetresToGu;
using CityGrammar::Detail::PhaseFacts;
using CityGrammar::Detail::Ring;
using CityGrammar::Detail::Street;
using ExampleLayout::AtM;

namespace {

// A Block of 40 x 30 m between a Main Street 12 m wide along its south side and a lane 6 m wide
// along its west side.
Layout Corner() {
    Layout layout;
    layout.mStreets.push_back(Street{.mCentreLine = {AtM(-6, -6), AtM(100, -6)},
                                     .mHalfWidthGu = MetresToGu(6.0),
                                     .mIsMainStreet = true});
    layout.mStreets.push_back(Street{.mCentreLine = {AtM(-3, -6), AtM(-3, 100)},
                                     .mHalfWidthGu = MetresToGu(3.0),
                                     .mIsMainStreet = false});
    layout.mBlocks.push_back(Block{.mArea = {{AtM(0, 0), AtM(40, 0), AtM(40, 30), AtM(0, 30)}}});
    return layout;
}

double Number(const FactValues& facts, const char* name) {
    return std::get<double>(facts.Get(name));
}

} // namespace

TEST(LotsFacts, TakesThePhaseTheCentreTheNearestStreetAndTheBlock) {
    const Layout layout = Corner();
    const PhaseFacts phase{
        .mRank = "small_town", .mRegion = "centre_and_south", .mMainBuildings = 250.0};
    // Nearer the Main Street than the lane.
    const FactValues atMain =
        LotsFacts(layout, 0, phase,
                  {.mCentre = AtM(0, -50), .mInLot = AtM(30, -10), .mAtStreet = AtM(20, 1)});
    EXPECT_EQ(std::get<std::string>(atMain.Get("rank")), "small_town");
    EXPECT_EQ(std::get<std::string>(atMain.Get("region")), "centre_and_south");
    EXPECT_DOUBLE_EQ(Number(atMain, "phase.main_buildings"), 250.0);
    EXPECT_DOUBLE_EQ(Number(atMain, "centre.distance"), 50.0);
    EXPECT_TRUE(std::get<bool>(atMain.Get("street.main")));
    EXPECT_DOUBLE_EQ(Number(atMain, "street.width"), 12.0);
    EXPECT_DOUBLE_EQ(Number(atMain, "block.area"), 1200.0);
    EXPECT_DOUBLE_EQ(Number(atMain, "block.depth"), 30.0);

    // Nearer the lane: the street comes from `mAtStreet` alone.
    const FactValues atLane =
        LotsFacts(layout, 0, phase,
                  {.mCentre = AtM(0, -50), .mInLot = AtM(30, -10), .mAtStreet = AtM(1, 20)});
    EXPECT_FALSE(std::get<bool>(atLane.Get("street.main")));
    EXPECT_DOUBLE_EQ(Number(atLane, "street.width"), 6.0);
    EXPECT_DOUBLE_EQ(Number(atLane, "centre.distance"), 50.0);
}

TEST(LotsFacts, GivesNoStreetWhereTheLayoutHasNone) {
    Layout layout = Corner();
    layout.mStreets.clear();
    const FactValues facts =
        LotsFacts(layout, 0, PhaseFacts{},
                  {.mCentre = AtM(0, 0), .mInLot = AtM(3, 4), .mAtStreet = AtM(3, 4)});
    EXPECT_FALSE(std::get<bool>(facts.Get("street.main")));
    EXPECT_DOUBLE_EQ(Number(facts, "street.width"), 0.0);
    EXPECT_DOUBLE_EQ(Number(facts, "centre.distance"), 5.0);
}

TEST(LotsFacts, MeasuresTheDepthOfABlockAcrossItsLongestSide) {
    const auto atM = [](double eastM, double northM) {
        return GridPoint{.mEast = MetresToGu(eastM), .mNorth = MetresToGu(northM)};
    };
    EXPECT_DOUBLE_EQ(BlockDepthM(Ring{atM(0, 0)}), 0.0);
    EXPECT_DOUBLE_EQ(BlockDepthM(Ring{atM(0, 0), atM(60, 0), atM(60, 25), atM(0, 25)}), 25.0);
    // A triangle with its longest side, 50 m, from (0, 0) to (40, 30): the corner (40, 0) lies
    // 24 m from it.
    EXPECT_DOUBLE_EQ(BlockDepthM(Ring{atM(0, 0), atM(40, 0), atM(40, 30)}), 24.0);
}
