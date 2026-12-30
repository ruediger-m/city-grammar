#include "Rules/Facts.hpp"

#include <CityGrammar/SettlementSettings.hpp>

#include <gtest/gtest.h>

#include <algorithm>
#include <cstddef>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <vector>

using CityGrammar::Rank;
using CityGrammar::Region;
using CityGrammar::Detail::AmenityKind;
using CityGrammar::Detail::AmenityNames;
using CityGrammar::Detail::CutForWords;
using CityGrammar::Detail::Fact;
using CityGrammar::Detail::FactKind;
using CityGrammar::Detail::Facts;
using CityGrammar::Detail::FactsIn;
using CityGrammar::Detail::FindFact;
using CityGrammar::Detail::FindRoof;
using CityGrammar::Detail::FindShape;
using CityGrammar::Detail::RankOfWord;
using CityGrammar::Detail::RankWord;
using CityGrammar::Detail::RankWords;
using CityGrammar::Detail::RegionWord;
using CityGrammar::Detail::RegionWords;
using CityGrammar::Detail::RoofKind;
using CityGrammar::Detail::RoofName;
using CityGrammar::Detail::RoofNames;
using CityGrammar::Detail::Section;
using CityGrammar::Detail::Shape;
using CityGrammar::Detail::Shapes;

namespace {

bool Contains(const std::vector<std::string>& names, std::string_view name) {
    return std::ranges::find(names, name) != names.end();
}

} // namespace

TEST(Facts, NameEachFactOnce) {
    std::set<std::string_view> names;
    for (const Fact& fact : Facts()) {
        EXPECT_TRUE(names.insert(fact.mName).second) << fact.mName;
        EXPECT_EQ(fact.mKind == FactKind::Words, !fact.mWords.empty()) << fact.mName;
        EXPECT_EQ(FindFact(fact.mName), &fact);
    }
    EXPECT_EQ(FindFact("street.widht"), nullptr);
}

TEST(Facts, HoldTheFactsOfEachSection) {
    const std::vector<std::string> lots = FactsIn(Section::Lots);
    const std::vector<std::string> placement = FactsIn(Section::Placement);
    const std::vector<std::string> buildings = FactsIn(Section::Buildings);
    for (const std::string_view inAll :
         {"rank", "region", "centre.distance", "phase.main_buildings", "settlement.main_buildings",
          "street.main"}) {
        EXPECT_TRUE(Contains(lots, inAll)) << inAll;
        EXPECT_TRUE(Contains(placement, inAll)) << inAll;
        EXPECT_TRUE(Contains(buildings, inAll)) << inAll;
    }
    // A fact for everywhere is one of all three sections, but `street.main` is not one of those.
    std::vector<std::string_view> everywhere;
    for (const Fact& fact : Facts()) {
        if (fact.mEverywhere) {
            everywhere.push_back(fact.mName);
            EXPECT_TRUE(fact.mInLots && fact.mInPlacement && fact.mInBuildings) << fact.mName;
        }
    }
    EXPECT_EQ(everywhere,
              (std::vector<std::string_view>{"rank", "region", "centre.distance",
                                             "phase.main_buildings", "settlement.main_buildings"}));
    EXPECT_TRUE(Contains(lots, "street.width"));
    EXPECT_FALSE(Contains(lots, "lot.width"));
    EXPECT_TRUE(Contains(placement, "side.number"));
    EXPECT_TRUE(Contains(placement, "lot.cut_for"));
    EXPECT_FALSE(Contains(lots, "lot.cut_for"));
    EXPECT_FALSE(Contains(placement, "building.storeys"));
    EXPECT_TRUE(Contains(buildings, "wall.faces"));
    EXPECT_FALSE(Contains(buildings, "street.width"));
    EXPECT_EQ(lots.size(), 9U);
    EXPECT_EQ(placement.size(), 18U);
    EXPECT_EQ(buildings.size(), 19U);
    for (const std::string_view height : {"building.base_height", "building.ground_floor_height",
                                          "building.storey_height", "building.depth"}) {
        EXPECT_TRUE(Contains(buildings, height)) << height;
        EXPECT_FALSE(Contains(placement, height)) << height;
        EXPECT_FALSE(Contains(lots, height)) << height;
        ASSERT_NE(FindFact(height), nullptr) << height;
        EXPECT_EQ(FindFact(height)->mKind, FactKind::Number) << height;
    }

    const Fact* rank = FindFact("rank");
    ASSERT_NE(rank, nullptr);
    EXPECT_EQ(rank->mKind, FactKind::Words);
    EXPECT_EQ(
        std::vector<std::string_view>(rank->mWords.begin(), rank->mWords.end()),
        (std::vector<std::string_view>{"village", "small_town", "middle_sized_town", "big_city"}));
}

TEST(Shapes, BelongToPlacementOrBuildings) {
    std::set<std::string_view> names;
    for (const Shape& shape : Shapes()) {
        EXPECT_TRUE(names.insert(shape.mName).second) << shape.mName;
        EXPECT_EQ(FindShape(shape.mName), &shape);
    }
    EXPECT_EQ(names.size(), 26U);
    for (const std::string_view placement : {"Church", "Playground", "Garage", "Shed"}) {
        ASSERT_NE(FindShape(placement), nullptr) << placement;
        EXPECT_TRUE(FindShape(placement)->ExistsIn(Section::Placement)) << placement;
        EXPECT_FALSE(FindShape(placement)->ExistsIn(Section::Buildings)) << placement;
    }
    ASSERT_NE(FindShape("Courtyard"), nullptr);
    EXPECT_TRUE(FindShape("Courtyard")->ExistsIn(Section::Placement));
    ASSERT_NE(FindShape("Shops"), nullptr);
    EXPECT_TRUE(FindShape("Shops")->ExistsIn(Section::Buildings));
    EXPECT_FALSE(FindShape("Shops")->ExistsIn(Section::Placement));
    EXPECT_EQ(FindShape("Yard"), nullptr);
    // No rule of Lots ends in a shape.
    for (const Shape& shape : Shapes()) {
        EXPECT_FALSE(shape.ExistsIn(Section::Lots)) << shape.mName;
    }
}

TEST(Shapes, HaveTheBayInPlacementAndInBuildingsAndEveryOtherShapeInOneSection) {
    std::vector<std::string_view> inBoth;
    for (const Shape& shape : Shapes()) {
        if (shape.ExistsIn(Section::Placement) && shape.ExistsIn(Section::Buildings)) {
            inBoth.push_back(shape.mName);
        }
        EXPECT_TRUE(shape.ExistsIn(Section::Placement) || shape.ExistsIn(Section::Buildings))
            << shape.mName;
    }
    EXPECT_EQ(inBoth, (std::vector<std::string_view>{"Bay"}));
}

TEST(Facts, NameTheAmenityOfALotAndOfABuilding) {
    const std::vector<std::string_view> names(AmenityNames().begin(), AmenityNames().end());
    EXPECT_EQ(names, (std::vector<std::string_view>{"green", "market_square", "church", "town_hall",
                                                    "square", "school", "kindergarten", "park",
                                                    "playground", "rain_basin", "cemetery",
                                                    "market_hall", "court", "station"}));
    // AmenityKind follows the same order.
    EXPECT_EQ(names.at(static_cast<std::size_t>(AmenityKind::MarketSquare)), "market_square");
    EXPECT_EQ(names.at(static_cast<std::size_t>(AmenityKind::Station)), "station");
    std::vector<std::string_view> words = {"none"};
    words.insert(words.end(), names.begin(), names.end());
    const Fact* lot = FindFact("lot.amenity");
    ASSERT_NE(lot, nullptr);
    EXPECT_EQ(lot->mKind, FactKind::Words);
    EXPECT_EQ(std::vector<std::string_view>(lot->mWords.begin(), lot->mWords.end()), words);
    EXPECT_TRUE(Contains(FactsIn(Section::Placement), "lot.amenity"));
    EXPECT_FALSE(Contains(FactsIn(Section::Buildings), "lot.amenity"));
    const Fact* building = FindFact("building.amenity");
    ASSERT_NE(building, nullptr);
    EXPECT_EQ(std::vector<std::string_view>(building->mWords.begin(), building->mWords.end()),
              words);
    EXPECT_TRUE(Contains(FactsIn(Section::Buildings), "building.amenity"));
    EXPECT_FALSE(Contains(FactsIn(Section::Placement), "building.amenity"));
}

TEST(Shapes, HaveTheReadyMadePartsOfWallsAndRoofsInBuildings) {
    for (const std::string_view part :
         {"Plain", "Door", "Gateway", "ShutteredWindow", "TimberWindow", "TimberWall", "Balcony",
          "Cornice", "Band", "Dormer", "Chimney", "SolarPanels", "Bay", "FlatBay"}) {
        ASSERT_NE(FindShape(part), nullptr) << part;
        EXPECT_TRUE(FindShape(part)->ExistsIn(Section::Buildings)) << part;
    }
}

TEST(Shapes, KeepTheirOrderWithTheShedAfterThePlayground) {
    std::vector<std::string_view> placement;
    for (const Shape& shape : Shapes()) {
        if (shape.ExistsIn(Section::Placement)) {
            placement.push_back(shape.mName);
        }
    }
    EXPECT_EQ(placement, (std::vector<std::string_view>{"Front", "SideWing", "RearBuilding",
                                                        "Green", "Courtyard", "Bay", "Garage",
                                                        "Wall", "Church", "Playground", "Shed"}));
}

TEST(Shapes, KeepTheOrderOfTheShapesOfBuildingsWithTheBayWhereItWas) {
    std::vector<std::string_view> all;
    std::vector<std::string_view> buildings;
    for (const Shape& shape : Shapes()) {
        all.push_back(shape.mName);
        if (shape.ExistsIn(Section::Buildings)) {
            buildings.push_back(shape.mName);
        }
    }
    EXPECT_EQ(all.at(5), "Bay");
    EXPECT_EQ(buildings, (std::vector<std::string_view>{
                             "Bay", "Window", "Shops", "Plain", "Door", "Gateway",
                             "ShutteredWindow", "TimberWindow", "TimberWall", "Balcony", "Cornice",
                             "Band", "Dormer", "Chimney", "SolarPanels", "FlatBay"}));
}

TEST(Facts, NameThePartsOfABuildingWithGarageShedAndBayAtTheEnd) {
    const Fact* part = FindFact("building.part");
    ASSERT_NE(part, nullptr);
    EXPECT_EQ(part->mKind, FactKind::Words);
    EXPECT_EQ(std::vector<std::string_view>(part->mWords.begin(), part->mWords.end()),
              (std::vector<std::string_view>{"main_building", "side_wing", "rear_building",
                                             "garage", "shed", "bay"}));
}

TEST(Facts, NameTheRoofOfABuilding) {
    const std::vector<std::string_view> names(RoofNames().begin(), RoofNames().end());
    EXPECT_EQ(names, (std::vector<std::string_view>{"flat", "gabled", "hipped", "mansard",
                                                    "steep_to_street"}));
    // RoofKind follows the same order.
    EXPECT_EQ(names.at(static_cast<std::size_t>(RoofKind::Mansard)), "mansard");
    EXPECT_EQ(names.at(static_cast<std::size_t>(RoofKind::SteepToStreet)), "steep_to_street");
    EXPECT_EQ(RoofName(RoofKind::Flat), "flat");
    EXPECT_EQ(RoofName(RoofKind::SteepToStreet), "steep_to_street");
    EXPECT_EQ(FindRoof("mansard"), RoofKind::Mansard);
    EXPECT_EQ(FindRoof("pointed"), std::nullopt);
    const Fact* roof = FindFact("building.roof");
    ASSERT_NE(roof, nullptr);
    EXPECT_EQ(roof->mKind, FactKind::Words);
    EXPECT_EQ(std::vector<std::string_view>(roof->mWords.begin(), roof->mWords.end()), names);
    EXPECT_TRUE(Contains(FactsIn(Section::Buildings), "building.roof"));
    EXPECT_FALSE(Contains(FactsIn(Section::Placement), "building.roof"));
}

TEST(Facts, EachRankAndRegionIsAWordOfItsFact) {
    EXPECT_EQ(RankWord(Rank::Village), "village");
    EXPECT_EQ(RankWord(Rank::SmallTown), "small_town");
    EXPECT_EQ(RankWord(Rank::MiddleSizedTown), "middle_sized_town");
    EXPECT_EQ(RankWord(Rank::BigCity), "big_city");
    EXPECT_EQ(RegionWord(Region::North), "north");
    EXPECT_EQ(RegionWord(Region::CentreAndSouth), "centre_and_south");
}

TEST(Facts, FindsTheRankOfEachWordAndNoneForAnotherWord) {
    for (const Rank rank : {Rank::Village, Rank::SmallTown, Rank::MiddleSizedTown, Rank::BigCity}) {
        EXPECT_EQ(RankOfWord(RankWord(rank)), rank);
    }
    EXPECT_EQ(RankOfWord("town"), std::nullopt);
    EXPECT_EQ(RankOfWord(""), std::nullopt);
}

TEST(Facts, ListTheWordsOfRanksAndRegionsInTheirOrder) {
    ASSERT_EQ(RankWords().size(), 4U);
    for (const Rank rank : {Rank::Village, Rank::SmallTown, Rank::MiddleSizedTown, Rank::BigCity}) {
        EXPECT_EQ(RankWords()[static_cast<std::size_t>(rank)], RankWord(rank));
    }
    ASSERT_EQ(RegionWords().size(), 2U);
    for (const Region region : {Region::North, Region::CentreAndSouth}) {
        EXPECT_EQ(RegionWords()[static_cast<std::size_t>(region)], RegionWord(region));
    }
}

TEST(Facts, AsksWhatALotWasCutForByTheWordsOfCutForWords) {
    EXPECT_TRUE(std::ranges::equal(
        CutForWords(), std::vector<std::string_view>{"none", "single_house", "semi_detached",
                                                     "small_apartment_building"}));
    const Fact* fact = FindFact("lot.cut_for");
    ASSERT_NE(fact, nullptr);
    EXPECT_EQ(fact->mKind, FactKind::Words);
    EXPECT_TRUE(std::ranges::equal(fact->mWords, CutForWords()));
}
