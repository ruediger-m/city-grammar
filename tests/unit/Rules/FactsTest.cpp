#include "Rules/Facts.hpp"

#include <gtest/gtest.h>

#include <algorithm>
#include <set>
#include <string>
#include <string_view>
#include <vector>

using CityGrammar::Detail::Fact;
using CityGrammar::Detail::FactKind;
using CityGrammar::Detail::Facts;
using CityGrammar::Detail::FactsIn;
using CityGrammar::Detail::FindFact;
using CityGrammar::Detail::FindShape;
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
         {"rank", "region", "centre.distance", "phase.main_buildings", "street.main"}) {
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
    EXPECT_EQ(everywhere, (std::vector<std::string_view>{"rank", "region", "centre.distance",
                                                         "phase.main_buildings"}));
    EXPECT_TRUE(Contains(lots, "street.width"));
    EXPECT_FALSE(Contains(lots, "lot.width"));
    EXPECT_TRUE(Contains(placement, "side.number"));
    EXPECT_FALSE(Contains(placement, "building.storeys"));
    EXPECT_TRUE(Contains(buildings, "wall.faces"));
    EXPECT_FALSE(Contains(buildings, "street.width"));
    EXPECT_EQ(lots.size(), 8U);
    EXPECT_EQ(placement.size(), 15U);
    EXPECT_EQ(buildings.size(), 13U);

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
    EXPECT_EQ(names.size(), 10U);
    ASSERT_NE(FindShape("Courtyard"), nullptr);
    EXPECT_EQ(FindShape("Courtyard")->mSection, Section::Placement);
    ASSERT_NE(FindShape("Shops"), nullptr);
    EXPECT_EQ(FindShape("Shops")->mSection, Section::Buildings);
    EXPECT_EQ(FindShape("Yard"), nullptr);
}
