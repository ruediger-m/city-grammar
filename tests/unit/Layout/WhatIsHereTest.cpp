#include "Layout/WhatIsHere.hpp"

#include "Basics/Hash.hpp"
#include "Geometry/Grid.hpp"
#include "Geometry/Int128.hpp"
#include "Geometry/Polygon.hpp"
#include "Layout/Layout.hpp"
#include "Rules/Facts.hpp"
#include "Rules/RuleFile.hpp"
#include "unit/Layout/EraNets.hpp"
#include "unit/Layout/ExampleLayout.hpp"
#include "unit/Placement/RandomLots.hpp"

#include <CityGrammar/Executor.hpp>

#include <gtest/gtest.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <iterator>
#include <map>
#include <optional>
#include <regex>
#include <span>
#include <sstream>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

// What is at a point on the ground of a Layout, and where the rules that made it stand: on a
// Layout made by hand, row by row of the table of #223, and on the bent nets of BentNet with the
// Lots and buildings that the shipped Rule Files of the three Eras give them.

using CityGrammar::ThreadPool;
using CityGrammar::Detail::AboutBuilding;
using CityGrammar::Detail::AboutDistrict;
using CityGrammar::Detail::AmenityKind;
using CityGrammar::Detail::Block;
using CityGrammar::Detail::BuildingPart;
using CityGrammar::Detail::Centroid;
using CityGrammar::Detail::DescribeBuilding;
using CityGrammar::Detail::DescribeDistrict;
using CityGrammar::Detail::DistrictKind;
using CityGrammar::Detail::FindWhatIsHere;
using CityGrammar::Detail::Footprint;
using CityGrammar::Detail::GridPoint;
using CityGrammar::Detail::Int128;
using CityGrammar::Detail::Layout;
using CityGrammar::Detail::Locate;
using CityGrammar::Detail::Lot;
using CityGrammar::Detail::MetresToGu;
using CityGrammar::Detail::Multiply;
using CityGrammar::Detail::OpenLand;
using CityGrammar::Detail::OpenLandKind;
using CityGrammar::Detail::Path;
using CityGrammar::Detail::Rings;
using CityGrammar::Detail::RingSide;
using CityGrammar::Detail::RoofType;
using CityGrammar::Detail::RuleFile;
using CityGrammar::Detail::RulePlace;
using CityGrammar::Detail::RuleSource;
using CityGrammar::Detail::Section;
using CityGrammar::Detail::Street;
using CityGrammar::Detail::WhatIsHere;
using ExampleLayout::AtM;
using ExampleLayout::FootprintOn;
using ExampleLayout::RectangleHoleM;
using ExampleLayout::RectangleM;

namespace {

// ---- A Layout made by hand

// In metres. District 0 is the square from (0, 0) to (100, 100), with a hole from (80, 80) to
// (95, 95). Street 0 runs along its south edge, 12 m wide, and street 1 crosses it at (50, 0),
// running north, 8 m wide. Block 0 lies west of street 1 and holds Lots 0 and 1, which share the
// line at east 26. Block 1 lies east of it, with a hole, and is one Lot, Lot 2, with the same
// hole. Block 2 has no Lot.
//
// Footprint 0, a Main Building on Lot 0, and footprint 1, one on Lot 1, share the wall at east 26.
// Footprint 2 is a side wing of footprint 0, footprint 3 a bay of footprint 1 that juts out over
// street 0, and footprint 4 the Main Building of Lot 2, whose Lot is for a church. Open land 0 is a
// courtyard behind footprint 0, and open land 1 the green of Lot 2, under footprint 4 too.
Layout HandMade() {
    Layout layout;
    layout.mPhases.push_back({.mEra = "Gründerzeit"});
    layout.mDistricts.push_back(
        {.mOutline = {RectangleM(0, 0, 100, 100), RectangleHoleM(80, 80, 95, 95)},
         .mEra = "Gründerzeit",
         .mDistrictKind = "tenements"});
    layout.mStreets.push_back(
        {.mCentreLine = {AtM(-10, 0), AtM(50, 0), AtM(110, 0)}, .mHalfWidthGu = MetresToGu(6.0)});
    layout.mStreets.push_back(
        {.mCentreLine = {AtM(50, -10), AtM(50, 0), AtM(50, 110)}, .mHalfWidthGu = MetresToGu(4.0)});
    layout.mBlocks.push_back({.mDistrict = 0, .mArea = {RectangleM(6, 6, 46, 70)}});
    layout.mBlocks.push_back(
        {.mDistrict = 0, .mArea = {RectangleM(54, 6, 94, 70), RectangleHoleM(60, 50, 70, 60)}});
    layout.mBlocks.push_back({.mDistrict = 0, .mArea = {RectangleM(6, 74, 46, 78)}});
    layout.mLots.push_back({.mBlock = 0, .mArea = {RectangleM(6, 6, 26, 70)}});
    layout.mLots.push_back({.mBlock = 0, .mArea = {RectangleM(26, 6, 46, 70)}});
    layout.mLots.push_back(
        {.mBlock = 1, .mArea = layout.mBlocks[1].mArea, .mAmenity = AmenityKind::Church});
    constexpr BuildingPart kMain = BuildingPart::MainBuilding;
    layout.mFootprints.push_back(
        FootprintOn(0, RectangleM(6, 6, 26, 18), 3, RoofType::Gabled, kMain));
    layout.mFootprints.push_back(
        FootprintOn(1, RectangleM(26, 6, 46, 18), 4, RoofType::Mansard, kMain));
    layout.mFootprints.push_back(
        FootprintOn(0, RectangleM(6, 18, 12, 40), 2, RoofType::Flat, BuildingPart::SideWing, 0U));
    layout.mFootprints.push_back(
        FootprintOn(1, RectangleM(30, 3, 34, 6), 4, RoofType::Mansard, BuildingPart::Bay, 1U));
    layout.mFootprints.push_back(
        FootprintOn(2, RectangleM(54, 6, 70, 20), 2, RoofType::Hipped, kMain));
    layout.mOpenLand.push_back({.mKind = OpenLandKind::Courtyard,
                                .mBlock = 0,
                                .mLot = 0U,
                                .mArea = {RectangleM(12, 18, 26, 70)}});
    layout.mOpenLand.push_back(
        {.mKind = OpenLandKind::Green, .mBlock = 1, .mLot = 2U, .mArea = layout.mLots[2].mArea});
    return layout;
}

// What is in a building, with its Lot, Block and District.
WhatIsHere InBuilding(std::uint32_t building, std::uint32_t mainBuilding, std::uint32_t lot,
                      std::uint32_t block) {
    return {.mBuilding = building,
            .mMainBuilding = mainBuilding,
            .mLot = lot,
            .mBlock = block,
            .mDistrict = 0U};
}

// A point given in metres, which needn't be whole.
GridPoint At(double eastM, double northM) {
    return {.mEast = MetresToGu(eastM), .mNorth = MetresToGu(northM)};
}

} // namespace

TEST(WhatIsHere, FindsTheBuildingInsideItWithItsMainBuildingLotBlockAndDistrict) {
    const Layout layout = HandMade();
    EXPECT_EQ(FindWhatIsHere(layout, AtM(16, 12)), InBuilding(0, 0, 0, 0));
    // A side wing belongs to its Main Building.
    EXPECT_EQ(FindWhatIsHere(layout, AtM(8, 30)), InBuilding(2, 0, 0, 0));
    // The building wins over the open land under it, which then isn't asked.
    EXPECT_EQ(FindWhatIsHere(layout, AtM(60, 10)), InBuilding(4, 4, 2, 1));
}

TEST(WhatIsHere, CountsTheEdgeAndTheCornerOfABuildingAsItsOwn) {
    const Layout layout = HandMade();
    EXPECT_EQ(FindWhatIsHere(layout, AtM(16, 18)), InBuilding(0, 0, 0, 0));
    EXPECT_EQ(FindWhatIsHere(layout, AtM(70, 13)), InBuilding(4, 4, 2, 1));
    EXPECT_EQ(FindWhatIsHere(layout, AtM(70, 20)), InBuilding(4, 4, 2, 1));
    // The corner on the street, where the Block, the Lot and the District have their edges too.
    EXPECT_EQ(FindWhatIsHere(layout, AtM(54, 6)), InBuilding(4, 4, 2, 1));
}

TEST(WhatIsHere, GivesTheBuildingWithTheLowerIndexOnTheWallThatTwoShare) {
    const Layout layout = HandMade();
    EXPECT_EQ(FindWhatIsHere(layout, AtM(26, 10)), InBuilding(0, 0, 0, 0));
    EXPECT_EQ(FindWhatIsHere(layout, AtM(26, 18)), InBuilding(0, 0, 0, 0));
    // Where the side wing meets its Main Building, the Main Building has the lower index.
    EXPECT_EQ(FindWhatIsHere(layout, AtM(10, 18)), InBuilding(0, 0, 0, 0));
}

TEST(WhatIsHere, FindsABayAboveTheStreetAsABuildingOnItsLot) {
    const Layout layout = HandMade();
    EXPECT_EQ(FindWhatIsHere(layout, AtM(32, 4)), InBuilding(3, 1, 1, 0));
    EXPECT_EQ(FindWhatIsHere(layout, AtM(30, 3)), InBuilding(3, 1, 1, 0));
}

TEST(WhatIsHere, FindsTheOpenLandOfACourtyardWithItsLotBlockAndDistrict) {
    const Layout layout = HandMade();
    const WhatIsHere courtyard{.mLot = 0U, .mBlock = 0U, .mDistrict = 0U, .mOpenLand = 0U};
    EXPECT_EQ(FindWhatIsHere(layout, AtM(20, 40)), courtyard);
    // On the line that Lots 0 and 1 share, behind the buildings, Lot 0 has the lower index.
    EXPECT_EQ(FindWhatIsHere(layout, AtM(26, 50)), courtyard);
    // Lot 1 has no open land.
    EXPECT_EQ(FindWhatIsHere(layout, AtM(36, 50)),
              (WhatIsHere{.mLot = 1U, .mBlock = 0U, .mDistrict = 0U}));
    EXPECT_EQ(FindWhatIsHere(layout, AtM(80, 40)),
              (WhatIsHere{.mLot = 2U, .mBlock = 1U, .mDistrict = 0U, .mOpenLand = 1U}));
}

TEST(WhatIsHere, FindsABlockWithoutALotAndADistrictWithoutABlock) {
    const Layout layout = HandMade();
    EXPECT_EQ(FindWhatIsHere(layout, AtM(20, 76)), (WhatIsHere{.mBlock = 2U, .mDistrict = 0U}));
    EXPECT_EQ(FindWhatIsHere(layout, AtM(20, 90)), (WhatIsHere{.mDistrict = 0U}));
    // The edge of a District belongs to it.
    EXPECT_EQ(FindWhatIsHere(layout, AtM(0, 90)), (WhatIsHere{.mDistrict = 0U}));
    EXPECT_EQ(FindWhatIsHere(layout, AtM(100, 100)), (WhatIsHere{.mDistrict = 0U}));
}

TEST(WhatIsHere, LeavesTheHoleOfAnAreaOutButNotTheEdgeOfTheHole) {
    const Layout layout = HandMade();
    // The hole of Block 1 and Lot 2 lies in the District.
    EXPECT_EQ(FindWhatIsHere(layout, AtM(65, 55)), (WhatIsHere{.mDistrict = 0U}));
    EXPECT_EQ(FindWhatIsHere(layout, AtM(65, 50)),
              (WhatIsHere{.mLot = 2U, .mBlock = 1U, .mDistrict = 0U, .mOpenLand = 1U}));
    EXPECT_EQ(FindWhatIsHere(layout, AtM(60, 60)),
              (WhatIsHere{.mLot = 2U, .mBlock = 1U, .mDistrict = 0U, .mOpenLand = 1U}));
    // The hole of the District is outside everything, its edge isn't.
    EXPECT_EQ(FindWhatIsHere(layout, AtM(88, 88)), WhatIsHere{});
    EXPECT_EQ(FindWhatIsHere(layout, AtM(88, 95)), (WhatIsHere{.mDistrict = 0U}));
}

TEST(WhatIsHere, FindsTheStreetWhereThereIsNoBlock) {
    const Layout layout = HandMade();
    // Outside the District.
    EXPECT_EQ(FindWhatIsHere(layout, AtM(30, -3)), (WhatIsHere{.mStreet = 0U}));
    // Inside the District, between Blocks 0 and 1.
    EXPECT_EQ(FindWhatIsHere(layout, AtM(50, 30)), (WhatIsHere{.mDistrict = 0U, .mStreet = 1U}));
    EXPECT_EQ(FindWhatIsHere(layout, AtM(47, 30)), (WhatIsHere{.mDistrict = 0U, .mStreet = 1U}));
    // Past the end of a centre line, as far from its end as half the width.
    EXPECT_EQ(FindWhatIsHere(layout, AtM(-16, 0)), (WhatIsHere{.mStreet = 0U}));
    EXPECT_EQ(FindWhatIsHere(layout, At(-14.5, 4.5)), WhatIsHere{});
    // On the edge of a Block, the Block wins over the street.
    EXPECT_EQ(FindWhatIsHere(layout, AtM(46, 30)),
              (WhatIsHere{.mLot = 1U, .mBlock = 0U, .mDistrict = 0U}));
}

TEST(WhatIsHere, CountsAStreetAtExactlyHalfItsWidthButNotOneGridUnitFarther) {
    const Layout layout = HandMade();
    const GridPoint edge = AtM(30, -6);
    EXPECT_EQ(FindWhatIsHere(layout, edge), (WhatIsHere{.mStreet = 0U}));
    EXPECT_EQ(FindWhatIsHere(layout, {.mEast = edge.mEast, .mNorth = edge.mNorth - 1}),
              WhatIsHere{});
    // Slanted: 3 and 4 make 5, so (3, 4) m from the end of a street 5 m wide on each side is on
    // its edge.
    Layout slanted = layout;
    slanted.mStreets.push_back(
        {.mCentreLine = {AtM(200, 200), AtM(300, 200)}, .mHalfWidthGu = MetresToGu(5.0)});
    EXPECT_EQ(FindWhatIsHere(slanted, AtM(303, 204)), (WhatIsHere{.mStreet = 2U}));
    EXPECT_EQ(
        FindWhatIsHere(slanted, {.mEast = AtM(303, 204).mEast + 1, .mNorth = AtM(0, 204).mNorth}),
        WhatIsHere{});
}

TEST(WhatIsHere, GivesTheNearestStreetWhereTwoCrossAndTheLowerIndexOfTwoAsNear) {
    const Layout layout = HandMade();
    // Both centre lines hold the crossing, which lies on the edge of the District.
    EXPECT_EQ(FindWhatIsHere(layout, AtM(50, 0)), (WhatIsHere{.mDistrict = 0U, .mStreet = 0U}));
    // 2 m from both.
    EXPECT_EQ(FindWhatIsHere(layout, AtM(52, -2)), (WhatIsHere{.mStreet = 0U}));
    // 1 m from street 1 and 2 m from street 0.
    EXPECT_EQ(FindWhatIsHere(layout, AtM(51, 2)), (WhatIsHere{.mDistrict = 0U, .mStreet = 1U}));
    // 2 m from street 1 and 1 m from street 0.
    EXPECT_EQ(FindWhatIsHere(layout, AtM(48, 1)), (WhatIsHere{.mDistrict = 0U, .mStreet = 0U}));
    // 3 grid units from street 1 and 4 from street 0.
    const GridPoint near = {.mEast = AtM(50, 0).mEast - 3, .mNorth = AtM(50, 0).mNorth - 4};
    EXPECT_EQ(FindWhatIsHere(layout, near), (WhatIsHere{.mStreet = 1U}));
}

TEST(WhatIsHere, GivesNothingAtAllOutsideEverything) {
    const Layout layout = HandMade();
    EXPECT_EQ(FindWhatIsHere(layout, AtM(500, 500)), WhatIsHere{});
    EXPECT_EQ(FindWhatIsHere(layout, AtM(-500, 30)), WhatIsHere{});
    EXPECT_EQ(FindWhatIsHere(Layout{}, AtM(0, 0)), WhatIsHere{});
}

// ---- The bent nets of the three Eras

namespace {

constexpr std::uint64_t kNets = 5;

// The shipped Rule Files of the three Eras, in the order of EraNets::kEraKinds, with their texts.
struct ShippedFiles {
    std::vector<std::string> mTexts;
    /// The lines of each text, the first one at index 0.
    std::vector<std::vector<std::string>> mLines;
    std::vector<RuleFile> mFiles;
};

std::vector<std::string> LinesOf(const std::string& text) {
    std::vector<std::string> lines;
    std::istringstream in(text);
    for (std::string line; std::getline(in, line);) {
        lines.push_back(line);
    }
    return lines;
}

// The shipped Rule Files, each with `top` before its text.
ShippedFiles ReadShipped(std::string_view top = {}) {
    ShippedFiles shipped;
    for (const EraNets::EraKind& eraKind : EraNets::kEraKinds) {
        std::string text = std::string(top) + EraNets::ShippedText(eraKind.mEra);
        std::optional<RuleFile> file = EraNets::Read(text);
        EXPECT_TRUE(file.has_value()) << eraKind.mEra;
        shipped.mLines.push_back(LinesOf(text));
        shipped.mTexts.push_back(std::move(text));
        shipped.mFiles.push_back(file.value_or(RuleFile{}));
    }
    return shipped;
}

// One net with Lots and buildings.
struct Net {
    std::size_t mEra = 0;
    std::uint64_t mNet = 0;
    Layout mLayout;
};

// Nets 1 to kNets for each Era, made once for all tests.
const std::vector<Net>& Nets() {
    static const std::vector<Net> nets = [] {
        const ShippedFiles shipped = ReadShipped();
        ThreadPool pool(4);
        std::vector<Net> made;
        for (std::size_t era = 0; era < EraNets::kEraKinds.size(); ++era) {
            for (std::uint64_t net = 1; net <= kNets; ++net) {
                std::optional<Layout> layout =
                    EraNets::Make(EraNets::kEraKinds[era], shipped.mFiles[era], net, &pool);
                EXPECT_TRUE(layout.has_value()) << era << " " << net;
                made.push_back({.mEra = era, .mNet = net, .mLayout = layout.value_or(Layout{})});
            }
        }
        return made;
    }();
    return nets;
}

// What is here, found slowly and simply: every element is tried, without rectangles. An area holds
// a point that its outer ring holds, its edge included, unless a hole holds it inside. A street's
// distance is compared by cross-multiplying, which needs every coordinate within ±2^19.
struct SlowSearch {
    // A squared distance as a fraction.
    struct Fraction {
        Int128 mNumerator;
        Int128 mDenominator;
    };

    static bool AreaHolds(const Rings& rings, const GridPoint& point) {
        if (rings.empty() || Locate(rings[0], point) == RingSide::Outside) {
            return false;
        }
        for (std::size_t hole = 1; hole < rings.size(); ++hole) {
            if (Locate(rings[hole], point) == RingSide::Inside) {
                return false;
            }
        }
        return true;
    }

    static Fraction ToSegment(const GridPoint& p, const GridPoint& a, const GridPoint& b) {
        const std::int64_t ux = b.mEast - a.mEast;
        const std::int64_t uy = b.mNorth - a.mNorth;
        const std::int64_t vx = p.mEast - a.mEast;
        const std::int64_t vy = p.mNorth - a.mNorth;
        const std::int64_t dot = (ux * vx) + (uy * vy);
        const std::int64_t length = (ux * ux) + (uy * uy);
        if (dot <= 0) {
            return {.mNumerator = Int128((vx * vx) + (vy * vy)), .mDenominator = Int128(1)};
        }
        if (dot >= length) {
            const std::int64_t wx = p.mEast - b.mEast;
            const std::int64_t wy = p.mNorth - b.mNorth;
            return {.mNumerator = Int128((wx * wx) + (wy * wy)), .mDenominator = Int128(1)};
        }
        const std::int64_t cross = (ux * vy) - (uy * vx);
        return {.mNumerator = Multiply(cross, cross), .mDenominator = Int128(length)};
    }

    static bool Less(const Fraction& a, const Fraction& b) {
        return a.mNumerator * b.mDenominator < b.mNumerator * a.mDenominator;
    }

    static WhatIsHere Find(const Layout& layout, const GridPoint& point) {
        WhatIsHere here;
        for (std::uint32_t i = 0; i < layout.mFootprints.size() && !here.mBuilding; ++i) {
            if (Locate(layout.mFootprints[i].mOutline, point) != RingSide::Outside) {
                here.mBuilding = i;
                here.mMainBuilding = layout.mFootprints[i].mMainBuilding.value_or(i);
                here.mLot = layout.mFootprints[i].mLot;
            }
        }
        for (std::uint32_t i = 0; i < layout.mLots.size() && !here.mLot; ++i) {
            if (AreaHolds(layout.mLots[i].mArea, point)) {
                here.mLot = i;
            }
        }
        if (here.mLot) {
            here.mBlock = layout.mLots[*here.mLot].mBlock;
        }
        for (std::uint32_t i = 0; i < layout.mBlocks.size() && !here.mBlock; ++i) {
            if (AreaHolds(layout.mBlocks[i].mArea, point)) {
                here.mBlock = i;
            }
        }
        if (here.mBlock) {
            here.mDistrict = layout.mBlocks[*here.mBlock].mDistrict;
        }
        for (std::uint32_t i = 0; i < layout.mDistricts.size() && !here.mDistrict; ++i) {
            if (AreaHolds(layout.mDistricts[i].mOutline, point)) {
                here.mDistrict = i;
            }
        }
        for (std::uint32_t i = 0; i < layout.mOpenLand.size() && !here.mBuilding && !here.mOpenLand;
             ++i) {
            if (AreaHolds(layout.mOpenLand[i].mArea, point)) {
                here.mOpenLand = i;
            }
        }
        if (here.mBlock) {
            return here;
        }
        std::optional<Fraction> nearest;
        for (std::uint32_t i = 0; i < layout.mStreets.size(); ++i) {
            const Street& street = layout.mStreets[i];
            const Fraction half{.mNumerator = Multiply(street.mHalfWidthGu, street.mHalfWidthGu),
                                .mDenominator = Int128(1)};
            for (std::size_t s = 0; s + 1 < street.mCentreLine.size(); ++s) {
                const Fraction distance =
                    ToSegment(point, street.mCentreLine[s], street.mCentreLine[s + 1]);
                if (!Less(half, distance) && (!nearest || Less(distance, *nearest))) {
                    nearest = distance;
                    here.mStreet = i;
                }
            }
        }
        return here;
    }
};

bool WithinSlowLimit(const GridPoint& point) {
    constexpr std::int64_t kLimit = std::int64_t{1} << 19;
    return point.mEast >= -kLimit && point.mEast <= kLimit && point.mNorth >= -kLimit &&
           point.mNorth <= kLimit;
}

} // namespace

TEST(WhatIsHere, FindsEachMainBuildingAtItsMiddleWithItsLotBlockAndDistrict) {
    std::array<std::size_t, EraNets::kEraKinds.size()> checked{};
    for (const Net& net : Nets()) {
        SCOPED_TRACE(testing::Message() << EraNets::kEraKinds[net.mEra].mKind << " " << net.mNet);
        const Layout& layout = net.mLayout;
        for (std::uint32_t i = 0; i < layout.mFootprints.size(); ++i) {
            const Footprint& footprint = layout.mFootprints[i];
            if (footprint.mPart != BuildingPart::MainBuilding) {
                continue;
            }
            const std::optional<GridPoint> middle = Centroid(Rings{footprint.mOutline});
            if (!middle || Locate(footprint.mOutline, *middle) != RingSide::Inside) {
                continue;
            }
            const std::uint32_t block = layout.mLots[footprint.mLot].mBlock;
            EXPECT_EQ(FindWhatIsHere(layout, *middle),
                      (WhatIsHere{.mBuilding = i,
                                  .mMainBuilding = i,
                                  .mLot = footprint.mLot,
                                  .mBlock = block,
                                  .mDistrict = layout.mBlocks[block].mDistrict}))
                << "Main Building " << i;
            ++checked[net.mEra];
        }
    }
    for (const std::size_t count : checked) {
        EXPECT_GT(count, 200U);
    }
}

TEST(WhatIsHere, FindsAtTenThousandRandomPointsWhatASlowSearchFinds) {
    for (const std::size_t era : {std::size_t{0}, std::size_t{1}, std::size_t{2}}) {
        const Net& net = Nets()[(era * kNets) + 2];
        SCOPED_TRACE(EraNets::kEraKinds[net.mEra].mKind);
        const Layout& layout = net.mLayout;
        for (const Street& street : layout.mStreets) {
            for (const GridPoint& point : street.mCentreLine) {
                ASSERT_TRUE(WithinSlowLimit(point));
            }
        }
        // Era 1 gets the full 10,000 points, the others a share, which tells kinds apart.
        const std::uint64_t points = era == 1 ? 10'000 : 2'000;
        std::size_t buildings = 0;
        std::size_t openLand = 0;
        std::size_t streets = 0;
        std::size_t nothing = 0;
        for (std::uint64_t i = 0; i < points; ++i) {
            const auto draw = [&](std::uint64_t axis) {
                const std::uint64_t hash = CityGrammar::Detail::Hash(
                    EraNets::kSeed, CityGrammar::Detail::StreamId::Choice, era, i, axis);
                // From -20 m to 380 m, beyond the District's outline at 0 and 360 m.
                return MetresToGu(-20.0 + (400.0 * CityGrammar::Detail::ToUnitDouble(hash)));
            };
            const GridPoint point{.mEast = draw(0), .mNorth = draw(1)};
            const WhatIsHere found = FindWhatIsHere(layout, point);
            ASSERT_EQ(found, SlowSearch::Find(layout, point))
                << "point " << i << " at " << point.mEast << ", " << point.mNorth;
            buildings += found.mBuilding.has_value() ? 1U : 0U;
            openLand += found.mOpenLand.has_value() ? 1U : 0U;
            streets += found.mStreet.has_value() ? 1U : 0U;
            nothing += found == WhatIsHere{} ? 1U : 0U;
        }
        EXPECT_GT(buildings, points / 20);
        EXPECT_GT(openLand, points / 20);
        EXPECT_GT(streets, points / 20);
        EXPECT_GT(nothing, points / 100);
    }
}

// ---- Where the rules stand

namespace {

// Line `line` of `lines`, counted from 1, or empty when there is none.
std::string LineOf(const std::vector<std::string>& lines, std::int32_t line) {
    return line >= 1 && static_cast<std::size_t>(line) <= lines.size()
               ? lines[static_cast<std::size_t>(line) - 1]
               : std::string{};
}

// The bytes of `line` before the character at `column`, counted from 1 in characters of UTF-8.
std::string BeforeColumn(const std::string& line, std::int32_t column) {
    std::size_t byte = 0;
    for (std::int32_t character = 1; character < column && byte < line.size(); ++character) {
        ++byte;
        while (byte < line.size() && (static_cast<unsigned char>(line[byte]) & 0xC0U) == 0x80U) {
            ++byte;
        }
    }
    return line.substr(0, byte);
}

// The names of `kind` and of those it is based on, which may hold its rules.
std::vector<std::string> KindAndBases(const RuleFile& file, const std::string& kind) {
    std::vector<std::string> names;
    std::string name = kind;
    while (!name.empty() && names.size() < file.mDistrictKinds.size()) {
        names.push_back(name);
        const auto found = std::ranges::find(file.mDistrictKinds, name, &DistrictKind::mName);
        name = found == file.mDistrictKinds.end() ? std::string{} : found->mBasedOn;
    }
    return names;
}

// Whether `place` in `text` is the value of the key `key` in the table `[<kind>.<table>]` of one
// of `kinds`: the value right after `key =`, or after `do =` in a case of it. The key stands at
// the start of its line, that line or one above, and the table's name above that. The table may
// also be inline, `<table> = { key = … }`, in the table `[<kind>]`. With `caseNumber`, the place is
// that case of the key: the plain value for case 0, or else the `do` of that number, counted from
// 0.
::testing::AssertionResult HoldsKey(const std::vector<std::string>& text, const RulePlace& place,
                                    std::string_view key, std::string_view table,
                                    const std::vector<std::string>& kinds,
                                    std::optional<std::uint32_t> caseNumber = std::nullopt) {
    const std::string line = LineOf(text, place.mPosition.mLine);
    const std::string before = BeforeColumn(line, place.mPosition.mColumn);
    static const std::regex kValue(R"(([A-Za-z_][A-Za-z0-9_]*)\s*=\s*"?$)");
    std::smatch value;
    if (!std::regex_search(before, value, kValue)) {
        return ::testing::AssertionFailure()
               << "no value at line " << place.mPosition.mLine << " column "
               << place.mPosition.mColumn << ": " << line;
    }
    static const std::regex kKey(R"(^([A-Za-z_][A-Za-z0-9_]*)\s*=)");
    static const std::regex kTable(R"(^\[([A-Za-z_][A-Za-z0-9_]*)(\.([A-Za-z_]+))?\])");
    std::string foundKey = value[1] == "do" ? std::string{} : std::string(value[1]);
    // The key at the start of the nearest line that has one, which for an inline table, such as
    // `streets = { technique = "…" }`, is the table's name.
    std::string lineKey;
    // The `do`s from the key to the place, that before the place included.
    static const std::regex kDo(R"((^|[^A-Za-z0-9_])do\s*=)");
    std::uint32_t dos = 0;
    for (std::int32_t at = place.mPosition.mLine; at > 0; --at) {
        const std::string above = LineOf(text, at);
        if (foundKey.empty() || at == place.mPosition.mLine) {
            const std::string& counted = at == place.mPosition.mLine ? before : above;
            dos += static_cast<std::uint32_t>(std::distance(
                std::sregex_iterator(counted.begin(), counted.end(), kDo), std::sregex_iterator()));
        }
        std::smatch match;
        if (std::regex_search(above, match, kKey)) {
            if (lineKey.empty()) {
                lineKey = match[1];
            }
            if (foundKey.empty()) {
                foundKey = match[1];
            }
        }
        if (std::regex_search(above, match, kTable) && !match[2].matched) {
            if (lineKey != table || value[1].str() != key ||
                std::ranges::find(kinds, match[1].str()) == kinds.end()) {
                return ::testing::AssertionFailure()
                       << "line " << place.mPosition.mLine << " is no " << key << " of an inline "
                       << table << " of " << match[0] << ": " << line;
            }
            return ::testing::AssertionSuccess();
        }
        if (std::regex_search(above, match, kTable)) {
            if (foundKey != key) {
                return ::testing::AssertionFailure()
                       << "line " << place.mPosition.mLine << " holds " << foundKey << ", not "
                       << key << ": " << line;
            }
            if (match[3].str() != table ||
                std::ranges::find(kinds, match[1].str()) == kinds.end()) {
                return ::testing::AssertionFailure() << "line " << place.mPosition.mLine
                                                     << " stands in " << match[0] << ": " << line;
            }
            const std::uint32_t found = dos == 0 ? 0 : dos - 1;
            if (caseNumber && *caseNumber != found) {
                return ::testing::AssertionFailure()
                       << "line " << place.mPosition.mLine << " is case " << found << ", not "
                       << *caseNumber << ": " << line;
            }
            return ::testing::AssertionSuccess();
        }
    }
    return ::testing::AssertionFailure() << "no table above line " << place.mPosition.mLine;
}

// Whether `place` is that of the rule that `source` names, in Rule File `file` of `shipped`.
::testing::AssertionResult HoldsRule(const ShippedFiles& shipped, std::size_t file,
                                     const std::optional<RulePlace>& place,
                                     const RuleSource& source) {
    if (!place) {
        return ::testing::AssertionFailure() << "no place for " << source.mName;
    }
    if (place->mRuleFile != file) {
        return ::testing::AssertionFailure() << "Rule File " << place->mRuleFile;
    }
    return HoldsKey(shipped.mLines[file], *place, source.mName, "placement",
                    KindAndBases(shipped.mFiles[file], source.mDistrictKind), source.mCase);
}

} // namespace

TEST(WhatIsHere, FindsBothPlacesOfEveryBuildingOnTheLineThatHoldsItsRule) {
    const ShippedFiles shipped = ReadShipped();
    std::array<std::size_t, EraNets::kEraKinds.size()> checked{};
    std::size_t takenOver = 0;
    for (const Net& net : Nets()) {
        SCOPED_TRACE(testing::Message() << EraNets::kEraKinds[net.mEra].mKind << " " << net.mNet);
        const Layout& layout = net.mLayout;
        for (std::uint32_t i = 0; i < layout.mFootprints.size(); ++i) {
            const Footprint& footprint = layout.mFootprints[i];
            const AboutBuilding about = DescribeBuilding(layout, i, shipped.mFiles);
            EXPECT_TRUE(HoldsRule(shipped, net.mEra, about.mPlacedBy, footprint.mPlacedBy))
                << "building " << i;
            EXPECT_TRUE(HoldsRule(shipped, net.mEra, about.mStoreysFrom, footprint.mStoreysFrom))
                << "building " << i;
            EXPECT_EQ(about.mStoreys, footprint.mStoreys);
            EXPECT_EQ(about.mPart, footprint.mPart);
            EXPECT_EQ(about.mRoof, footprint.mRoofType);
            EXPECT_EQ(about.mEra, EraNets::kEraKinds[net.mEra].mEra);
            EXPECT_EQ(about.mDistrictKind, EraNets::kEraKinds[net.mEra].mKind);
            EXPECT_EQ(about.mPhase, 0U);
            EXPECT_EQ(about.mAmenity, layout.mLots[footprint.mLot].mAmenity);
            // planned_town takes its Placement rules over from grown_town, so they lead there.
            if (about.mPlacedBy && net.mEra == 0) {
                const std::string kind = "[grown_town.placement]";
                const std::size_t table = shipped.mTexts[0].find(kind);
                const std::size_t next = shipped.mTexts[0].find("\n[", table + 1);
                std::int32_t tableLine = 1;
                std::int32_t nextLine = 1;
                for (std::size_t c = 0; c < next; ++c) {
                    if (shipped.mTexts[0][c] == '\n') {
                        tableLine += c < table ? 1 : 0;
                        ++nextLine;
                    }
                }
                EXPECT_GT(about.mPlacedBy->mPosition.mLine, tableLine);
                EXPECT_LE(about.mPlacedBy->mPosition.mLine, nextLine);
                ++takenOver;
            }
            ++checked[net.mEra];
        }
    }
    for (const std::size_t count : checked) {
        // The apartments have the fewest: one Lot to a Block.
        EXPECT_GT(count, 200U);
    }
    EXPECT_GT(takenOver, 500U);
}

TEST(WhatIsHere, MovesEveryPlaceByTenLinesWithTenCommentLinesAtTheTop) {
    const ShippedFiles shipped = ReadShipped();
    std::string comments;
    for (int i = 0; i < 10; ++i) {
        comments += "# A comment line.\n";
    }
    const ShippedFiles moved = ReadShipped(comments);
    std::size_t checked = 0;
    for (const Net& net : Nets()) {
        const Layout& layout = net.mLayout;
        for (std::uint32_t i = 0; i < layout.mFootprints.size(); ++i) {
            const AboutBuilding before = DescribeBuilding(layout, i, shipped.mFiles);
            const AboutBuilding after = DescribeBuilding(layout, i, moved.mFiles);
            ASSERT_TRUE(before.mPlacedBy && after.mPlacedBy && before.mStoreysFrom &&
                        after.mStoreysFrom);
            for (const auto& [from, to] : {std::pair(*before.mPlacedBy, *after.mPlacedBy),
                                           std::pair(*before.mStoreysFrom, *after.mStoreysFrom)}) {
                EXPECT_EQ(to.mRuleFile, from.mRuleFile);
                EXPECT_EQ(to.mPosition.mLine, from.mPosition.mLine + 10);
                EXPECT_EQ(to.mPosition.mColumn, from.mPosition.mColumn);
                ++checked;
            }
        }
        const AboutDistrict before = DescribeDistrict(layout, 0, shipped.mFiles);
        const AboutDistrict after = DescribeDistrict(layout, 0, moved.mFiles);
        for (const auto& [from, to] :
             {std::pair(before.mStreets, after.mStreets), std::pair(before.mLots, after.mLots)}) {
            ASSERT_EQ(from.has_value(), to.has_value());
            if (from) {
                EXPECT_EQ(to->mPosition.mLine, from->mPosition.mLine + 10);
                EXPECT_EQ(to->mPosition.mColumn, from->mPosition.mColumn);
                ++checked;
            }
        }
    }
    EXPECT_GT(checked, 3000U);
}

TEST(WhatIsHere, FindsTheTechniquesOfTheStreetsAndLotsOfADistrict) {
    const ShippedFiles shipped = ReadShipped();
    for (std::size_t era = 0; era < EraNets::kEraKinds.size(); ++era) {
        const EraNets::EraKind& eraKind = EraNets::kEraKinds[era];
        SCOPED_TRACE(eraKind.mKind);
        const Layout& layout = Nets()[era * kNets].mLayout;
        const AboutDistrict about = DescribeDistrict(layout, 0, shipped.mFiles);
        EXPECT_EQ(about.mDistrictKind, eraKind.mKind);
        EXPECT_EQ(about.mEra, eraKind.mEra);
        EXPECT_EQ(about.mPhase, 0U);
        const std::vector<std::string> kind = {std::string(eraKind.mKind)};
        ASSERT_TRUE(about.mStreets && about.mLots);
        EXPECT_EQ(about.mStreets->mRuleFile, era);
        EXPECT_EQ(about.mLots->mRuleFile, era);
        EXPECT_TRUE(HoldsKey(shipped.mLines[era], *about.mStreets, "technique", "streets", kind));
        EXPECT_TRUE(HoldsKey(shipped.mLines[era], *about.mLots, "technique", "lots", kind));
    }
}

namespace {

// The hand-made Layout as a planned town of the Pre-industrial Era, with footprint 0 placed by
// `placedBy` and its storeys from `storeysFrom`.
Layout PlannedTown(RuleSource placedBy, RuleSource storeysFrom) {
    Layout layout = HandMade();
    layout.mPhases[0].mEra = "Pre-industrial";
    layout.mDistricts[0].mEra = "Pre-industrial";
    layout.mDistricts[0].mDistrictKind = "planned_town";
    layout.mFootprints[0].mPlacedBy = std::move(placedBy);
    layout.mFootprints[0].mStoreysFrom = std::move(storeysFrom);
    return layout;
}

RuleSource Placement(std::string name, std::uint32_t caseNumber,
                     std::string kind = "planned_town") {
    return {.mDistrictKind = std::move(kind),
            .mSection = Section::Placement,
            .mName = std::move(name),
            .mCase = caseNumber};
}

} // namespace

TEST(WhatIsHere, GivesNoPlaceForARuleOrACaseThatIsGoneAndAnswersTheRest) {
    const ShippedFiles shipped = ReadShipped();
    const RuleSource storeys = Placement("storeys", 1);
    for (const RuleSource& gone : {Placement("Gone", 0), Placement("Lot", 99)}) {
        SCOPED_TRACE(gone.mName);
        const Layout layout = PlannedTown(gone, storeys);
        const AboutBuilding about = DescribeBuilding(layout, 0, shipped.mFiles);
        EXPECT_FALSE(about.mPlacedBy.has_value());
        EXPECT_TRUE(HoldsRule(shipped, 0, about.mStoreysFrom, storeys));
        EXPECT_EQ(about.mStoreys, 3);
        EXPECT_EQ(about.mRoof, RoofType::Gabled);
        EXPECT_EQ(about.mPart, BuildingPart::MainBuilding);
        EXPECT_EQ(about.mDistrictKind, "planned_town");
        EXPECT_EQ(about.mEra, "Pre-industrial");
        EXPECT_EQ(about.mAmenity, std::nullopt);
    }
    // A case of `storeys` that is gone.
    const AboutBuilding noStoreys = DescribeBuilding(
        PlannedTown(Placement("Lot", 0), Placement("storeys", 99)), 0, shipped.mFiles);
    EXPECT_TRUE(HoldsRule(shipped, 0, noStoreys.mPlacedBy, Placement("Lot", 0)));
    EXPECT_FALSE(noStoreys.mStoreysFrom.has_value());
}

TEST(WhatIsHere, GivesNoPlaceForADistrictKindOrAnEraThatIsGoneAndAnswersTheRest) {
    const ShippedFiles shipped = ReadShipped();
    Layout goneKind =
        PlannedTown(Placement("Lot", 0, "gone_town"), Placement("storeys", 1, "gone_town"));
    goneKind.mDistricts[0].mDistrictKind = "gone_town";
    Layout goneEra = PlannedTown(Placement("Lot", 0), Placement("storeys", 1));
    goneEra.mPhases[0].mEra = "Gone";
    goneEra.mDistricts[0].mEra = "Gone";
    for (const Layout& layout : {goneKind, goneEra}) {
        SCOPED_TRACE(layout.mDistricts[0].mEra + " " + layout.mDistricts[0].mDistrictKind);
        const AboutBuilding building = DescribeBuilding(layout, 0, shipped.mFiles);
        EXPECT_FALSE(building.mPlacedBy.has_value());
        EXPECT_FALSE(building.mStoreysFrom.has_value());
        EXPECT_EQ(building.mDistrictKind, layout.mDistricts[0].mDistrictKind);
        EXPECT_EQ(building.mEra, layout.mDistricts[0].mEra);
        EXPECT_EQ(building.mAmenity, std::nullopt);
        EXPECT_EQ(building.mRoof, RoofType::Gabled);
        EXPECT_EQ(building.mStoreys, 3);
        EXPECT_EQ(DescribeDistrict(layout, 0, shipped.mFiles),
                  (AboutDistrict{.mDistrictKind = layout.mDistricts[0].mDistrictKind,
                                 .mEra = layout.mDistricts[0].mEra}));
    }
    EXPECT_EQ(DescribeBuilding(goneEra, 4, shipped.mFiles).mAmenity, AmenityKind::Church);
    // Without any Rule File, all but the places is answered too.
    EXPECT_EQ(DescribeBuilding(goneEra, 1, {}).mStoreys, 4);
}

TEST(WhatIsHere, LeadsWhatAKindTookOverWithBasedOnToTheOtherKind) {
    const ShippedFiles shipped = ReadShipped();
    const Layout layout = PlannedTown(Placement("Yard", 1), Placement("storeys", 2));
    const AboutBuilding about = DescribeBuilding(layout, 0, shipped.mFiles);
    ASSERT_TRUE(about.mPlacedBy && about.mStoreysFrom);
    // Both stand in [grown_town.placement], not in planned_town.
    const std::vector<std::string> grownTown = {"grown_town"};
    EXPECT_TRUE(HoldsKey(shipped.mLines[0], *about.mPlacedBy, "Yard", "placement", grownTown));
    EXPECT_TRUE(
        HoldsKey(shipped.mLines[0], *about.mStoreysFrom, "storeys", "placement", grownTown));
    // The second case of Yard is the line after the first.
    const AboutBuilding first = DescribeBuilding(
        PlannedTown(Placement("Yard", 0), Placement("storeys", 0)), 0, shipped.mFiles);
    ASSERT_TRUE(first.mPlacedBy);
    EXPECT_EQ(about.mPlacedBy->mPosition.mLine, first.mPlacedBy->mPosition.mLine + 1);
    EXPECT_NE(LineOf(shipped.mLines[0], about.mPlacedBy->mPosition.mLine).find("wing is yes"),
              std::string::npos);
    // The District's own `streets` and `lots` stand in planned_town.
    const AboutDistrict district = DescribeDistrict(layout, 0, shipped.mFiles);
    ASSERT_TRUE(district.mStreets && district.mLots);
    const std::vector<std::string> plannedTown = {"planned_town"};
    EXPECT_TRUE(
        HoldsKey(shipped.mLines[0], *district.mStreets, "technique", "streets", plannedTown));
    EXPECT_TRUE(HoldsKey(shipped.mLines[0], *district.mLots, "technique", "lots", plannedTown));
}

TEST(WhatIsHere, FindsTheRuleThatPlacedAPlainValueWrittenAsText) {
    const ShippedFiles shipped = ReadShipped();
    const Layout layout = PlannedTown(Placement("GapRow", 0), Placement("storeys", 3));
    const AboutBuilding about = DescribeBuilding(layout, 0, shipped.mFiles);
    ASSERT_TRUE(about.mPlacedBy);
    const std::string line = LineOf(shipped.mLines[0], about.mPlacedBy->mPosition.mLine);
    EXPECT_EQ(BeforeColumn(line, about.mPlacedBy->mPosition.mColumn), "GapRow = \"");
    // The number of the last case of `storeys` is the number itself.
    ASSERT_TRUE(about.mStoreysFrom);
    const std::string storeys = LineOf(shipped.mLines[0], about.mStoreysFrom->mPosition.mLine);
    EXPECT_EQ(BeforeColumn(storeys, about.mStoreysFrom->mPosition.mColumn), "  { do = ");
}

TEST(WhatIsHere, LeadsAGarageWithoutARuleForItsStoreysToTheRuleThatPlacedIt) {
    const std::optional<RuleFile> file = EraNets::Read(EraNets::ShippedText("Contemporary"));
    ASSERT_TRUE(file.has_value());
    const ShippedFiles shipped = ReadShipped();
    std::size_t garages = 0;
    for (std::uint64_t index = 0; index < 400 && garages < 5; ++index) {
        Layout layout =
            RandomLots::MakeRandomLot(RandomLots::kSeed, index, "Contemporary", "village_edge");
        if (!CityGrammar::Detail::PlaceDistrict(
                 layout, 0, std::span(&*file, 1),
                 RandomLots::RandomSettings(RandomLots::kSeed, index), nullptr)
                 .has_value()) {
            continue;
        }
        for (std::uint32_t i = 0; i < layout.mFootprints.size(); ++i) {
            const Footprint& garage = layout.mFootprints[i];
            if (garage.mPart != BuildingPart::Garage) {
                continue;
            }
            const AboutBuilding about = DescribeBuilding(layout, i, shipped.mFiles);
            EXPECT_EQ(garage.mStoreysFrom, garage.mPlacedBy);
            EXPECT_TRUE(HoldsRule(shipped, 2, about.mPlacedBy, garage.mPlacedBy));
            EXPECT_EQ(about.mStoreysFrom, about.mPlacedBy);
            EXPECT_EQ(about.mStoreys, 1);
            ++garages;
        }
    }
    EXPECT_GE(garages, 5U);
}
