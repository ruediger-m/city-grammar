#include "Plan/Legend.hpp"

#include "Layout/Layout.hpp"
#include "Plan/DrawLayout.hpp"
#include "Rules/Facts.hpp"
#include "unit/Layout/ExampleLayout.hpp"

#include <CityGrammar/Colour.hpp>
#include <CityGrammar/Plan.hpp>

#include <gtest/gtest.h>

#include <algorithm>
#include <cstdint>
#include <format>
#include <string>
#include <string_view>
#include <vector>

using CityGrammar::Plan;
using CityGrammar::PlanLayer;
using CityGrammar::Rgb8;
using CityGrammar::Shape;
using CityGrammar::Detail::AmenityKind;
using CityGrammar::Detail::Block;
using CityGrammar::Detail::BuildingPart;
using CityGrammar::Detail::District;
using CityGrammar::Detail::DrawLayout;
using CityGrammar::Detail::DrawOptions;
using CityGrammar::Detail::Footprint;
using CityGrammar::Detail::kBlackPlanBuilding;
using CityGrammar::Detail::kByEraStreetLand;
using CityGrammar::Detail::kColoured;
using CityGrammar::Detail::kColoursOfNamedEras;
using CityGrammar::Detail::kColoursOfOtherEras;
using CityGrammar::Detail::Layout;
using CityGrammar::Detail::LegendLine;
using CityGrammar::Detail::LegendMark;
using CityGrammar::Detail::LegendOf;
using CityGrammar::Detail::Lot;
using CityGrammar::Detail::PlanStyle;
using CityGrammar::Detail::RoofType;
using ExampleLayout::Example;
using ExampleLayout::FootprintOn;
using ExampleLayout::RectangleM;

namespace {

constexpr PlanStyle kStyles[]{PlanStyle::Coloured, PlanStyle::BlackPlan, PlanStyle::ByEra};

std::string StyleName(PlanStyle style) {
    switch (style) {
    case PlanStyle::Coloured:
        return "Coloured";
    case PlanStyle::BlackPlan:
        return "BlackPlan";
    case PlanStyle::ByEra:
        return "ByEra";
    }
    return "?";
}

std::string Hex(Rgb8 colour) {
    return std::format("#{:02x}{:02x}{:02x}", colour.mRed, colour.mGreen, colour.mBlue);
}

LegendLine Area(const std::string& name, Rgb8 colour) {
    return {.mName = name, .mColour = colour, .mMark = LegendMark::Area};
}

// The example Layout with a third District of an Era that has no colours of its own, with a Block,
// a Lot and a Main Building on it, and a park and a cemetery beside them, so that the Layout has
// one of everything in every style.
Layout EverythingLayout() {
    Layout layout = Example();
    const auto district = static_cast<std::uint32_t>(layout.mDistricts.size());
    const auto block = static_cast<std::uint32_t>(layout.mBlocks.size());
    const auto lot = static_cast<std::uint32_t>(layout.mLots.size());
    layout.mDistricts.push_back(District{
        .mOutline = {RectangleM(200, 0, 240, 80)}, .mEra = "Baroque", .mDistrictKind = "Squares"});
    layout.mBlocks.push_back(Block{.mDistrict = district, .mArea = {RectangleM(202, 2, 238, 38)}});
    layout.mLots.push_back(Lot{.mBlock = block, .mArea = {RectangleM(202, 2, 238, 38)}});
    layout.mFootprints.push_back(FootprintOn(lot, RectangleM(204, 4, 220, 12), 2, RoofType::Flat,
                                             BuildingPart::MainBuilding));
    layout.mBlocks.push_back(Block{.mDistrict = district,
                                   .mArea = {RectangleM(202, 42, 218, 78)},
                                   .mAmenity = AmenityKind::Park});
    layout.mBlocks.push_back(Block{.mDistrict = district,
                                   .mArea = {RectangleM(222, 42, 238, 78)},
                                   .mAmenity = AmenityKind::Cemetery});
    return layout;
}

} // namespace

TEST(Legend, HasEveryLineOfTheColouredStyleInItsOrder) {
    const std::vector<LegendLine> expected{
        Area("Main building", kColoured.mMainBuilding),
        Area("Public building", kColoured.mAmenityBuilding),
        Area("Side wing or bay", kColoured.mSideWing),
        Area("Rear building", kColoured.mRearBuilding),
        Area("Garage or shed", kColoured.mGarageOrShed),
        Area("Street", kColoured.mStreetLand),
        Area("Courtyard", kColoured.mCourtyard),
        Area("Garden or green", kColoured.mGreen),
        Area("Playground", kColoured.mPlayground),
        Area("Square", kColoured.mSquare),
        Area("Park", kColoured.mPark),
        Area("Cemetery or churchyard", kColoured.mCemetery),
        Area("Water", kColoured.mWater),
        Area("Tree", kColoured.mTree),
        Area("Block", kColoured.mBlock),
        Area("District", kColoured.mDistrict),
        Area("Fields", kColoured.mPaper),
        {.mName = "Border of a Lot", .mColour = kColoured.mLotBorder, .mMark = LegendMark::Line},
        {.mName = "Wall", .mColour = kColoured.mWall, .mMark = LegendMark::Line},
        {.mName = "Footpath", .mColour = kColoured.mFootpath, .mMark = LegendMark::Line},
    };
    EXPECT_EQ(LegendOf(EverythingLayout(), PlanStyle::Coloured), expected);
}

TEST(Legend, HasOneLineForTheBlackPlan) {
    EXPECT_EQ(LegendOf(EverythingLayout(), PlanStyle::BlackPlan),
              std::vector<LegendLine>{Area("Building", kBlackPlanBuilding)});
}

TEST(Legend, NamesEachEraInTheOrderOfItsFirstDistrictThenTheStreets) {
    const std::vector<LegendLine> expected{
        Area("Pre-industrial: main building", kColoursOfNamedEras[0].mMainBuilding),
        Area("Pre-industrial: other building", kColoursOfNamedEras[0].mBuilding),
        Area("Gründerzeit: main building", kColoursOfNamedEras[1].mMainBuilding),
        Area("Gründerzeit: other building", kColoursOfNamedEras[1].mBuilding),
        // The Baroque has only a Main Building, and takes the first of the other colours.
        Area("Baroque: main building", kColoursOfOtherEras[0].mMainBuilding),
        Area("Street", kByEraStreetLand),
    };
    EXPECT_EQ(LegendOf(EverythingLayout(), PlanStyle::ByEra), expected);
}

TEST(Legend, OfAnEmptyLayoutHasOnlyWhatItsPlanShows) {
    const Layout empty;
    EXPECT_EQ(LegendOf(empty, PlanStyle::Coloured),
              std::vector<LegendLine>{Area("Fields", kColoured.mPaper)});
    EXPECT_TRUE(LegendOf(empty, PlanStyle::BlackPlan).empty());
    EXPECT_TRUE(LegendOf(empty, PlanStyle::ByEra).empty());
}

TEST(Legend, LeavesOutWhatTheLayoutLacks) {
    // Only the older District of the example, with its Block, its Lots and a side wing on one.
    Layout layout;
    layout.mDistricts.push_back(
        District{.mOutline = {RectangleM(0, 0, 50, 50)}, .mEra = "Gründerzeit"});
    layout.mBlocks.push_back(Block{.mDistrict = 0, .mArea = {RectangleM(2, 2, 48, 48)}});
    layout.mLots.push_back(Lot{.mBlock = 0, .mArea = {RectangleM(2, 2, 48, 48)}});
    layout.mFootprints.push_back(
        FootprintOn(0, RectangleM(4, 4, 8, 20), 1, RoofType::Flat, BuildingPart::Bay, 0));
    const std::vector<LegendLine> coloured{
        Area("Side wing or bay", kColoured.mSideWing),
        Area("Block", kColoured.mBlock),
        Area("District", kColoured.mDistrict),
        Area("Fields", kColoured.mPaper),
        {.mName = "Border of a Lot", .mColour = kColoured.mLotBorder, .mMark = LegendMark::Line},
    };
    EXPECT_EQ(LegendOf(layout, PlanStyle::Coloured), coloured);
    EXPECT_EQ(LegendOf(layout, PlanStyle::ByEra),
              std::vector<LegendLine>{
                  Area("Gründerzeit: other building", kColoursOfNamedEras[1].mBuilding)});
}

TEST(Legend, NamesTheColourOfABlockWithAnAmenityAndLeavesOutTheBlockWhenEveryOneHasOne) {
    // One Block, a green, with a pond and nothing else.
    Layout layout;
    layout.mDistricts.push_back(District{.mOutline = {RectangleM(0, 0, 50, 50)}});
    layout.mBlocks.push_back(
        Block{.mDistrict = 0, .mArea = {RectangleM(2, 2, 48, 48)}, .mAmenity = AmenityKind::Green});
    layout.mWater.push_back({RectangleM(10, 10, 20, 20)});
    const std::vector<LegendLine> coloured{
        Area("Garden or green", kColoured.mGreen),
        Area("Water", kColoured.mWater),
        Area("District", kColoured.mDistrict),
        Area("Fields", kColoured.mPaper),
    };
    EXPECT_EQ(LegendOf(layout, PlanStyle::Coloured), coloured);
    // A market square takes the colour of a square.
    layout.mBlocks[0].mAmenity = AmenityKind::MarketSquare;
    EXPECT_EQ(LegendOf(layout, PlanStyle::Coloured)[0], Area("Square", kColoured.mSquare));
}

TEST(Legend, NamesTheColourOfASmallSquareAndTheStreetsOfCornerLand) {
    Layout layout;
    layout.mDistricts.push_back(District{.mOutline = {RectangleM(0, 0, 50, 50)}});
    layout.mBlocks.push_back(Block{.mDistrict = 0, .mArea = {RectangleM(2, 2, 48, 48)}});
    layout.mCornerLand.push_back({.mKind = CityGrammar::Detail::CornerLandKind::CutOff,
                                  .mArea = {{ExampleLayout::AtM(48, 48), ExampleLayout::AtM(50, 48),
                                             ExampleLayout::AtM(48, 50)}}});
    const std::vector<LegendLine> coloured{
        Area("Street", kColoured.mStreetLand),
        Area("Block", kColoured.mBlock),
        Area("District", kColoured.mDistrict),
        Area("Fields", kColoured.mPaper),
    };
    EXPECT_EQ(LegendOf(layout, PlanStyle::Coloured), coloured);
    EXPECT_EQ(LegendOf(layout, PlanStyle::ByEra),
              std::vector<LegendLine>{Area("Street", CityGrammar::Detail::kByEraStreetLand)});
    layout.mCornerLand.front().mKind = CityGrammar::Detail::CornerLandKind::SmallSquare;
    EXPECT_EQ(LegendOf(layout, PlanStyle::Coloured)[1], Area("Square", kColoured.mSquare));
}

// Later specs add colours to the Plan. Then this test fails until the legend has a line for them.
TEST(Legend, HasALineForEveryColourOfThePlanAndNoOther) {
    const Layout layout = EverythingLayout();
    for (const PlanStyle style : kStyles) {
        const Plan plan =
            DrawLayout(layout, nullptr, DrawOptions{.mStyle = style, .mScaleBar = false});
        const std::vector<LegendLine> legend = LegendOf(layout, style);
        const auto inLegend = [&](Rgb8 colour) {
            return std::ranges::any_of(
                legend, [&](const LegendLine& line) { return line.mColour == colour; });
        };
        std::vector<Rgb8> planColours;
        for (const Shape& shape : plan.mShapes) {
            planColours.push_back(shape.mColour);
        }
        // Only the coloured style tells what its paper stands for: the fields.
        if (style == PlanStyle::Coloured) {
            planColours.push_back(plan.mPaper);
        }
        for (const Rgb8 colour : planColours) {
            EXPECT_TRUE(inLegend(colour))
                << "The Plan in the style " << StyleName(style) << " has the colour " << Hex(colour)
                << ", but the legend has no line for it";
        }
        for (const LegendLine& line : legend) {
            EXPECT_TRUE(std::ranges::find(planColours, line.mColour) != planColours.end())
                << "The legend in the style " << StyleName(style) << " has a line " << line.mName
                << " in " << Hex(line.mColour) << ", which the Plan doesn't show";
        }
    }
}

// Legend.cpp and DrawLayout take the colours of the Eras from EraColoursOfDistricts. So the
// buildings that the Plan draws in the Districts of one Era have exactly the colours of that Era's
// lines, with two Eras that take the other colours in turn.
TEST(Legend, GivesEachEraTheColoursThatThePlanDrawsItsBuildingsIn) {
    Layout layout = EverythingLayout();
    const auto district = static_cast<std::uint32_t>(layout.mDistricts.size());
    const auto block = static_cast<std::uint32_t>(layout.mBlocks.size());
    const auto lot = static_cast<std::uint32_t>(layout.mLots.size());
    layout.mDistricts.push_back(District{
        .mOutline = {RectangleM(250, 0, 290, 40)}, .mEra = "Modern", .mDistrictKind = "Squares"});
    layout.mBlocks.push_back(Block{.mDistrict = district, .mArea = {RectangleM(252, 2, 288, 38)}});
    layout.mLots.push_back(Lot{.mBlock = block, .mArea = {RectangleM(252, 2, 288, 38)}});
    layout.mFootprints.push_back(FootprintOn(lot, RectangleM(254, 4, 270, 12), 2, RoofType::Flat,
                                             BuildingPart::MainBuilding));
    layout.mFootprints.push_back(
        FootprintOn(lot, RectangleM(254, 20, 262, 30), 1, RoofType::Flat, BuildingPart::Shed, 0));

    std::size_t checked = 0;
    for (const District& era : layout.mDistricts) {
        SCOPED_TRACE(era.mEra);
        // Only the buildings in the Districts of this Era.
        Layout ofEra = layout;
        std::erase_if(ofEra.mFootprints, [&](const Footprint& footprint) {
            const std::uint32_t itsDistrict =
                layout.mBlocks[layout.mLots[footprint.mLot].mBlock].mDistrict;
            return layout.mDistricts[itsDistrict].mEra != era.mEra;
        });
        const Plan plan =
            DrawLayout(ofEra, nullptr, DrawOptions{.mStyle = PlanStyle::ByEra, .mScaleBar = false});
        std::vector<Rgb8> drawn;
        for (const Shape& shape : plan.mShapes) {
            if (shape.mLayer == PlanLayer::Buildings &&
                std::ranges::find(drawn, shape.mColour) == drawn.end()) {
                drawn.push_back(shape.mColour);
            }
        }
        std::vector<Rgb8> inLegend;
        for (const LegendLine& line : LegendOf(layout, PlanStyle::ByEra)) {
            if (std::string_view(line.mName).starts_with(era.mEra + ": ")) {
                inLegend.push_back(line.mColour);
            }
        }
        std::ranges::sort(drawn, {}, Hex);
        std::ranges::sort(inLegend, {}, Hex);
        EXPECT_EQ(drawn, inLegend);
        EXPECT_FALSE(inLegend.empty());
        ++checked;
    }
    EXPECT_EQ(checked, 4U);
}
