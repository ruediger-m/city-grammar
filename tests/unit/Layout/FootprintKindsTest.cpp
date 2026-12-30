#include "Layout/FootprintKinds.hpp"

#include "Layout/Layout.hpp"
#include "Rules/Facts.hpp"

#include <gtest/gtest.h>

#include <array>
#include <cstddef>
#include <string_view>

using CityGrammar::Detail::BuildingPart;
using CityGrammar::Detail::FindFact;
using CityGrammar::Detail::PartWord;
using CityGrammar::Detail::RoofKind;
using CityGrammar::Detail::RoofKindOf;
using CityGrammar::Detail::RoofType;
using CityGrammar::Detail::RoofTypeOf;

TEST(FootprintKinds, TurnEachRoofOfARuleFileIntoTheLayoutsAndBack) {
    constexpr std::array kKinds = {RoofKind::Flat, RoofKind::Gabled, RoofKind::Hipped,
                                   RoofKind::Mansard, RoofKind::SteepToStreet};
    constexpr std::array kTypes = {RoofType::Flat, RoofType::Gabled, RoofType::Hipped,
                                   RoofType::Mansard, RoofType::SteepToStreet};
    for (std::size_t i = 0; i < kKinds.size(); ++i) {
        EXPECT_EQ(RoofTypeOf(kKinds[i]), kTypes[i]) << i;
        EXPECT_EQ(RoofKindOf(kTypes[i]), kKinds[i]) << i;
    }
}

TEST(FootprintKinds, NameEachPartWithItsWordOfTheFact) {
    EXPECT_EQ(PartWord(BuildingPart::MainBuilding), "main_building");
    EXPECT_EQ(PartWord(BuildingPart::SideWing), "side_wing");
    EXPECT_EQ(PartWord(BuildingPart::RearBuilding), "rear_building");
    EXPECT_EQ(PartWord(BuildingPart::Garage), "garage");
    EXPECT_EQ(PartWord(BuildingPart::Shed), "shed");
    EXPECT_EQ(PartWord(BuildingPart::Bay), "bay");
    // And those are all the words the fact has.
    const auto* fact = FindFact("building.part");
    ASSERT_NE(fact, nullptr);
    EXPECT_EQ(fact->mWords.size(), static_cast<std::size_t>(BuildingPart::Bay) + 1);
}
