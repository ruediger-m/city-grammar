#include "Placement/LotAmenities.hpp"

#include "Geometry/Grid.hpp"
#include "Geometry/Polygon.hpp"
#include "Geometry/Rings.hpp"
#include "HandMadeLots.hpp"
#include "Layout/Layout.hpp"
#include "Layout/LayoutCheck.hpp"
#include "Layout/LayoutHash.hpp"
#include "Layout/LayoutMeasures.hpp"
#include "Objects/GroundObjects.hpp"
#include "Placement/Amenities.hpp"
#include "Placement/DistrictPlacement.hpp"
#include "Placement/PhaseEstimate.hpp"
#include "Placement/Placement.hpp"
#include "Plan/DrawLayout.hpp"
#include "Rules/RuleFile.hpp"
#include "unit/Objects/GroundChecks.hpp"
#include "unit/Rules/RuleFileChecks.hpp"

#include <CityGrammar/Executor.hpp>
#include <CityGrammar/Plan.hpp>
#include <CityGrammar/Result.hpp>
#include <CityGrammar/RuleFiles.hpp>
#include <CityGrammar/SettlementSettings.hpp>

#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <map>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

// The Amenities of the village edge that take Lots, on Layouts made by hand: which Lots the rain
// basin, the kindergarten and the playgrounds take, and what they get.

using CityGrammar::Result;
using CityGrammar::SettlementSettings;
using CityGrammar::ThreadPool;
using CityGrammar::Detail::AddLotAmenities;
using CityGrammar::Detail::AmenityKind;
using CityGrammar::Detail::Block;
using CityGrammar::Detail::DrawKind;
using CityGrammar::Detail::Footprint;
using CityGrammar::Detail::GridPoint;
using CityGrammar::Detail::Layout;
using CityGrammar::Detail::LayoutMistake;
using CityGrammar::Detail::Lot;
using CityGrammar::Detail::LotDraw;
using CityGrammar::Detail::MetresToGu;
using CityGrammar::Detail::MissingAmenities;
using CityGrammar::Detail::MissingAmenity;
using CityGrammar::Detail::OpenLand;
using CityGrammar::Detail::OpenLandKind;
using CityGrammar::Detail::RemoveLot;
using CityGrammar::Detail::Ring;
using CityGrammar::Detail::Rings;
using CityGrammar::Detail::RuleFile;
using CityGrammar::Detail::SignedSquareMetres;
using CityGrammar::Detail::Street;
using CityGrammar::Detail::Tree;
using CityGrammar::Detail::WallLine;
using HandMadeLots::AtM;
using HandMadeLots::RectangleM;

namespace {

constexpr std::string_view kContemporary = "Contemporary";

// Half the width of the streets made by hand, and the depth of their Lots, in metres.
constexpr double kHalfStreetM = 4.0;
constexpr double kDepthM = 28.0;

// The lines of `amenities` of the village edge that each test keeps.
constexpr std::string_view kRainBasin =
    R"(rain_basin = { where = "field_side", when = "phase.main_buildings >= 12" })";
constexpr std::string_view kKindergarten =
    R"(kindergarten = { one_per = 200, where = "side_street", width = 54 })";
constexpr std::string_view kPlayground = R"(playground = { one_per = 90, where = "side_street" })";

RuleFile Read(const std::string& text) {
    Result<RuleFile> file = CityGrammar::Detail::ReadRuleFile(text);
    EXPECT_TRUE(file.has_value()) << file.error().mMessage << " " << file.error().mKeyPath;
    return file.has_value() ? std::move(file).value() : RuleFile{};
}

// The built-in Contemporary Rule File, with the lines of `village_edge.amenities`, which end the
// file, replaced by `lines` when it is given.
std::vector<RuleFile> Files(std::optional<std::string_view> lines = std::nullopt) {
    const CityGrammar::BuiltInRuleFile* builtIn = RuleFileChecks::BuiltInOfEra(kContemporary);
    EXPECT_NE(builtIn, nullptr);
    std::string text = builtIn != nullptr ? std::string(builtIn->mText) : std::string();
    if (lines.has_value()) {
        const std::string header = "[village_edge.amenities]\n";
        const std::size_t from = text.find(header);
        EXPECT_NE(from, std::string::npos);
        if (from != std::string::npos) {
            text.replace(from, std::string::npos, header + std::string(*lines) + "\n");
        }
    }
    std::vector<RuleFile> files;
    files.push_back(Read(text));
    return files;
}

// A Lot made by hand: its width along its row and what it was cut for.
struct HandLot {
    double mWidthM = 18.0;
    DrawKind mCutFor = DrawKind::SingleHouse;
};

constexpr HandLot kSingle = {};
constexpr HandLot kSemi = {.mWidthM = 10.0, .mCutFor = DrawKind::SemiDetached};

std::vector<HandLot> Singles(std::size_t count, double widthM = 18.0) {
    return std::vector<HandLot>(count, HandLot{.mWidthM = widthM});
}

// A Layout of the village edge made by hand: one Block from (0, 0), two rows of Lots kDepthM deep,
// the south one at a street along its south edge, the north one at a street along its north edge.
struct RowsSpec {
    // The Lots of each row, from west to east, from east 0.
    std::vector<HandLot> mSouth = {};
    std::vector<HandLot> mNorth = {};
    // Whether the south street is a Main Street.
    bool mSouthMain = false;
    // Whether the District ends at the centre line of the north street, so that the north row lies
    // at the outer edge; else it reaches 600 m beyond the Block on every side.
    bool mNorthAtOuterEdge = true;
    // Where the Centre lies, in metres.
    double mCentreEastM = 0.0;
    double mCentreNorthM = -300.0;
    // The Main Buildings the Phase asked for.
    std::uint32_t mAsked = 20;
    // The Phase of the District, after Phases of the village edge that asked for none.
    std::uint32_t mPhase = 0;
    // The depth of the Lots, in metres.
    double mDepthM = kDepthM;
};

double RowLengthM(std::span<const HandLot> lots) {
    double lengthM = 0.0;
    for (const HandLot& lot : lots) {
        lengthM += lot.mWidthM;
    }
    return lengthM;
}

// Adds the Lots of a row to Block `block` of `layout`, from north `southM` to `northM`, their
// fronts facing `facing`. Neighbouring Lots for semi-detached houses are partners.
void AddRow(Layout& layout, std::uint32_t block, std::span<const HandLot> lots, double southM,
            double northM, const GridPoint& facing) {
    double atM = 0.0;
    for (const HandLot& hand : lots) {
        const auto index = static_cast<std::uint32_t>(layout.mLots.size());
        Lot lot{.mBlock = block,
                .mArea = {RectangleM(atM, southM, atM + hand.mWidthM, northM)},
                .mDraw = LotDraw{.mCutFor = hand.mCutFor, .mFacing = facing}};
        const bool pairs = hand.mCutFor == DrawKind::SemiDetached && index > 0 &&
                           layout.mLots.back().mBlock == block &&
                           layout.mLots.back().mDraw.has_value() &&
                           layout.mLots.back().mDraw->mCutFor == DrawKind::SemiDetached &&
                           !layout.mLots.back().mPartner.has_value();
        if (pairs) {
            lot.mPartner = index - 1;
            layout.mLots.back().mPartner = index;
        }
        layout.mLots.push_back(std::move(lot));
        atM += hand.mWidthM;
    }
}

// Adds the District, the Block, its streets and its Lots of `spec`, west of `westM` moved east by
// `westM`, to `layout`, in Phase spec.mPhase.
void AddRows(Layout& layout, const RowsSpec& spec) {
    const double lengthM = std::max(RowLengthM(spec.mSouth), RowLengthM(spec.mNorth));
    const double northM = 2.0 * spec.mDepthM;
    const std::int64_t halfGu = MetresToGu(kHalfStreetM);
    layout.mStreets.push_back(
        Street{.mCentreLine = {AtM(-60.0, -kHalfStreetM), AtM(lengthM + 60.0, -kHalfStreetM)},
               .mHalfWidthGu = halfGu,
               .mIsMainStreet = spec.mSouthMain});
    layout.mStreets.push_back(Street{.mCentreLine = {AtM(-60.0, northM + kHalfStreetM),
                                                     AtM(lengthM + 60.0, northM + kHalfStreetM)},
                                     .mHalfWidthGu = halfGu,
                                     .mIsMainStreet = false});
    const double topM = spec.mNorthAtOuterEdge ? northM + kHalfStreetM : northM + 600.0;
    const auto district = static_cast<std::uint32_t>(layout.mDistricts.size());
    layout.mDistricts.push_back({.mOutline = {RectangleM(-600.0, -600.0, lengthM + 600.0, topM)},
                                 .mEra = std::string(kContemporary),
                                 .mDistrictKind = "village_edge",
                                 .mPhase = spec.mPhase});
    const auto block = static_cast<std::uint32_t>(layout.mBlocks.size());
    layout.mBlocks.push_back(
        Block{.mDistrict = district, .mArea = {RectangleM(0.0, 0.0, lengthM, northM)}});
    // The Block's ring runs east along its south edge and west along its north edge.
    const GridPoint east = AtM(lengthM, 0.0);
    const GridPoint west{.mEast = -east.mEast, .mNorth = 0};
    AddRow(layout, block, spec.mSouth, 0.0, spec.mDepthM, east);
    AddRow(layout, block, spec.mNorth, spec.mDepthM, northM, west);
}

Layout MakeRows(const RowsSpec& spec) {
    Layout layout;
    for (std::uint32_t phase = 0; phase <= spec.mPhase; ++phase) {
        layout.mPhases.push_back({.mEra = std::string(kContemporary),
                                  .mRank = "village",
                                  .mMainBuildingsAsked = phase == spec.mPhase ? spec.mAsked : 0});
    }
    layout.mCentre = AtM(spec.mCentreEastM, spec.mCentreNorthM);
    AddRows(layout, spec);
    return layout;
}

// Lays out the Amenities that take Lots of `layout`'s last Phase with the amenities `lines`.
void LayOut(Layout& layout, std::string_view lines, std::uint64_t seed = 1) {
    AddLotAmenities(layout, static_cast<std::uint32_t>(layout.mPhases.size() - 1), Files(lines),
                    SettlementSettings{.mSeed = seed});
}

// The indices of the Lots of `layout` with the Amenity `kind`, in order.
std::vector<std::uint32_t> LotsWith(const Layout& layout, AmenityKind kind) {
    std::vector<std::uint32_t> lots;
    for (std::size_t i = 0; i < layout.mLots.size(); ++i) {
        if (layout.mLots[i].mAmenity == kind) {
            lots.push_back(static_cast<std::uint32_t>(i));
        }
    }
    return lots;
}

// The centroid of Lot `lot` of `layout`, in metres east.
double CentroidEastM(const Layout& layout, std::uint32_t lot) {
    return CityGrammar::Detail::GuToMetres(
        CityGrammar::Detail::Centroid(layout.mLots[lot].mArea).value_or(GridPoint{}).mEast);
}

std::vector<std::string> MissingNames(const Layout& layout, std::string_view lines) {
    std::vector<std::string> names;
    for (const MissingAmenity& missing :
         MissingAmenities(layout, Files(lines), SettlementSettings{.mSeed = 1})) {
        names.push_back(missing.mName);
    }
    return names;
}

} // namespace

// ---- The rain basin

TEST(LotAmenities, PutsTheRainBasinAtTheEndOfARowAtTheOuterEdgeFurthestFromTheCentre) {
    // The Block of the two rows lies at the outer edge, in the north. A second Block south of the
    // south street, Lots 10 to 14, lies further from the Centre in the north-east, but not at the
    // outer edge. Of the ends of the rows of the first Block, Lot 0 in the south-west lies
    // furthest.
    Layout layout = MakeRows({.mSouth = Singles(5),
                              .mNorth = Singles(5),
                              .mCentreEastM = 200.0,
                              .mCentreNorthM = 800.0});
    layout.mBlocks.push_back(
        Block{.mDistrict = 0, .mArea = {RectangleM(0.0, -64.0, 90.0, -2.0 * kHalfStreetM)}});
    AddRow(layout, 1, Singles(5), -2.0 * kHalfStreetM - kDepthM, -2.0 * kHalfStreetM,
           AtM(-90.0, 0.0));
    LayOut(layout, kRainBasin);
    EXPECT_EQ(LotsWith(layout, AmenityKind::RainBasin), std::vector<std::uint32_t>{0});
    EXPECT_EQ(layout.mLots.size(), 15U);

    // The water is the Lot of 18 by 28 m shrunk by 4 m, and the rest of it is green.
    ASSERT_EQ(layout.mWater.size(), 1U);
    EXPECT_NEAR(SignedSquareMetres(layout.mWater.front()), 10.0 * 20.0, 1e-6);
    double greenSquareM = 0.0;
    for (const OpenLand& land : layout.mOpenLand) {
        EXPECT_EQ(land.mKind, OpenLandKind::Green);
        EXPECT_EQ(land.mLot, std::optional<std::uint32_t>(0));
        greenSquareM += SignedSquareMetres(land.mArea);
    }
    EXPECT_NEAR(greenSquareM, (18.0 * 28.0) - (10.0 * 20.0), 1e-6);
}

TEST(LotAmenities, PutsTheRainBasinAtTheOuterEdgeWhenNoEndOfARowThereCounts) {
    // The ends of both rows are for semi-detached houses. Of the Lots for single houses at the
    // outer edge, in the north row, Lot 7 lies furthest from the Centre; Lot 1 of the south row
    // lies further, but not at the outer edge.
    Layout layout = MakeRows({.mSouth = {kSemi, kSingle, kSingle, kSingle, kSemi},
                              .mNorth = {kSemi, kSemi, kSingle, kSingle, kSingle, kSemi, kSemi},
                              .mCentreEastM = 200.0,
                              .mCentreNorthM = 800.0});
    LayOut(layout, kRainBasin);
    EXPECT_EQ(LotsWith(layout, AmenityKind::RainBasin), std::vector<std::uint32_t>{7});
}

TEST(LotAmenities, PutsTheRainBasinOnTheLotFurthestFromTheCentreWithoutALotAtTheOuterEdge) {
    Layout layout = MakeRows({.mSouth = Singles(5),
                              .mNorth = Singles(5),
                              .mNorthAtOuterEdge = false,
                              .mCentreEastM = 200.0,
                              .mCentreNorthM = 800.0});
    LayOut(layout, kRainBasin);
    EXPECT_EQ(LotsWith(layout, AmenityKind::RainBasin), std::vector<std::uint32_t>{0});
}

TEST(LotAmenities, MakesASmallRainBasinGreenAllOver) {
    // A Lot 10 m wide keeps 2 by 20 m of water, less than 60 square metres.
    Layout layout = MakeRows({.mNorth = Singles(3, 10.0), .mCentreNorthM = 800.0});
    LayOut(layout, kRainBasin);
    ASSERT_EQ(LotsWith(layout, AmenityKind::RainBasin).size(), 1U);
    EXPECT_TRUE(layout.mWater.empty());
    ASSERT_EQ(layout.mOpenLand.size(), 1U);
    EXPECT_NEAR(SignedSquareMetres(layout.mOpenLand.front().mArea), 10.0 * kDepthM, 1e-6);
}

TEST(LotAmenities, GivesNoRainBasinToAPhaseOfFewerThan12MainBuildings) {
    Layout layout = MakeRows({.mSouth = Singles(5), .mAsked = 11});
    LayOut(layout, kRainBasin);
    EXPECT_TRUE(LotsWith(layout, AmenityKind::RainBasin).empty());
}

// ---- The kindergarten

TEST(LotAmenities, JoinsThreeLotsSideBySideNearestTheCentreIntoAKindergarten) {
    // Lot 3 lies nearest the Centre, so Lots 2, 3 and 4 become one in the place of Lot 2. The pair
    // of semi-detached houses after them, Lots 6 and 7, moves to 4 and 5.
    Layout layout =
        MakeRows({.mSouth = {kSingle, kSingle, kSingle, kSingle, kSingle, kSingle, kSemi, kSemi},
                  .mCentreEastM = 63.0,
                  .mAsked = 200});
    const LotDraw middle = *layout.mLots[3].mDraw;
    LayOut(layout, kKindergarten);
    ASSERT_EQ(layout.mLots.size(), 6U);
    EXPECT_EQ(LotsWith(layout, AmenityKind::Kindergarten), std::vector<std::uint32_t>{2});
    const Lot& kindergarten = layout.mLots[2];
    EXPECT_EQ(kindergarten.mArea, Rings{RectangleM(36.0, 0.0, 90.0, kDepthM)});
    EXPECT_EQ(kindergarten.mDraw, middle);
    EXPECT_FALSE(kindergarten.mPartner.has_value());
    EXPECT_EQ(layout.mLots[4].mPartner, std::optional<std::uint32_t>(5));
    EXPECT_EQ(layout.mLots[5].mPartner, std::optional<std::uint32_t>(4));
    EXPECT_EQ(layout.mLots[3].mArea, Rings{RectangleM(90.0, 0.0, 108.0, kDepthM)});
}

TEST(LotAmenities, TakesNoLotsForSemiDetachedHousesForAKindergarten) {
    // Nearest the Centre in the west, the Lots for semi-detached houses break the row: only Lots 3,
    // 4 and 5 follow each other as Lots for single houses, and Lot 6 ends the row.
    Layout layout = MakeRows({.mSouth = {kSingle, kSemi, kSemi, kSingle, kSingle, kSingle, kSingle},
                              .mCentreEastM = 0.0,
                              .mAsked = 200});
    LayOut(layout, kKindergarten);
    EXPECT_EQ(LotsWith(layout, AmenityKind::Kindergarten), std::vector<std::uint32_t>{3});
    EXPECT_EQ(layout.mLots[3].mArea, Rings{RectangleM(38.0, 0.0, 92.0, kDepthM)});
}

TEST(LotAmenities, LeavesOutAKindergartenThatFindsNoThreeLotsWideEnough) {
    // Three Lots of 15 m are 45 m wide together, less than 85 % of 54 m.
    Layout narrow = MakeRows({.mSouth = Singles(6, 15.0), .mAsked = 200});
    LayOut(narrow, kKindergarten);
    EXPECT_TRUE(LotsWith(narrow, AmenityKind::Kindergarten).empty());
    EXPECT_EQ(narrow.mLots.size(), 6U);
    EXPECT_EQ(MissingNames(narrow, kKindergarten), std::vector<std::string>{"kindergarten"});

    // Three Lots of 15.5 m are wide enough.
    Layout wide = MakeRows({.mSouth = Singles(6, 15.5), .mAsked = 200});
    LayOut(wide, kKindergarten);
    EXPECT_EQ(LotsWith(wide, AmenityKind::Kindergarten).size(), 1U);
    EXPECT_TRUE(MissingNames(wide, kKindergarten).empty());
}

TEST(LotAmenities, PutsNoKindergartenAtAMainStreet) {
    // The south row, nearer the Centre, lies at a Main Street: Lots 7, 8 and 9 of the north row, in
    // the middle of it, become the kindergarten.
    Layout layout =
        MakeRows({.mSouth = Singles(6), .mNorth = Singles(5), .mSouthMain = true, .mAsked = 200});
    LayOut(layout, kKindergarten);
    EXPECT_EQ(LotsWith(layout, AmenityKind::Kindergarten), std::vector<std::uint32_t>{7});
    EXPECT_EQ(layout.mLots.size(), 9U);
}

TEST(LotAmenities, TakesNoLotAtTheEndOfARowForAKindergarten) {
    // Four Lots: any three hold an end of the row.
    Layout four = MakeRows({.mSouth = Singles(4), .mAsked = 200});
    LayOut(four, kKindergarten);
    EXPECT_TRUE(LotsWith(four, AmenityKind::Kindergarten).empty());
    // Five Lots: Lots 1, 2 and 3.
    Layout five = MakeRows({.mSouth = Singles(5), .mAsked = 200});
    LayOut(five, kKindergarten);
    EXPECT_EQ(LotsWith(five, AmenityKind::Kindergarten), std::vector<std::uint32_t>{1});
}

TEST(LotAmenities, TakesNoLotsTooShallowForTheBuildingOfAKindergarten) {
    const double leastM = CityGrammar::Detail::kKindergartenLeastDepthM;
    Layout shallow = MakeRows({.mSouth = Singles(5), .mAsked = 200, .mDepthM = leastM - 0.5});
    LayOut(shallow, kKindergarten);
    EXPECT_TRUE(LotsWith(shallow, AmenityKind::Kindergarten).empty());
    Layout deep = MakeRows({.mSouth = Singles(5), .mAsked = 200, .mDepthM = leastM});
    LayOut(deep, kKindergarten);
    EXPECT_EQ(LotsWith(deep, AmenityKind::Kindergarten).size(), 1U);
}

TEST(LotAmenities, TakesNoLotsTooShallowAtTheEndOfTheBuildingOfAKindergarten) {
    // Lots 1, 2 and 3 reach from 18 to 72 m, so the building, 30 m wide, from 30 to 60 m. The back
    // of Lot 3 comes nearer the street from 54 m on: at 60 m the Lot is `depthM` deep.
    const auto layOut = [](double depthM) {
        Layout layout = MakeRows({.mSouth = Singles(5), .mAsked = 200});
        const double slope = (kDepthM - depthM) / 6.0;
        layout.mLots[3].mArea = {{AtM(54.0, 0.0), AtM(72.0, 0.0),
                                  AtM(72.0, kDepthM - (18.0 * slope)), AtM(54.0, kDepthM)}};
        LayOut(layout, kKindergarten);
        return layout;
    };
    const double leastM = CityGrammar::Detail::kKindergartenLeastDepthM;
    // Joining the Lots moves their slanted edge by a grid unit or two, less than 0.05 m.
    // Deep enough 1.5 m before its end, but not at it: Placement would make it only 27 m wide.
    EXPECT_TRUE(LotsWith(layOut(leastM - 0.05), AmenityKind::Kindergarten).empty());
    EXPECT_EQ(LotsWith(layOut(leastM + 0.05), AmenityKind::Kindergarten),
              std::vector<std::uint32_t>{1});
}

TEST(LotAmenities, TakesNoLotsWithANotchBehindTheBuildingOfAKindergarten) {
    // The back of Lots 1 and 2 meets `depthM` from the street at 36 m, away from both ends and the
    // middle of the building, from 30 to 60 m.
    const auto layOut = [](double depthM) {
        Layout layout = MakeRows({.mSouth = Singles(5), .mAsked = 200});
        layout.mLots[1].mArea = {{AtM(18.0, 0.0), AtM(36.0, 0.0), AtM(36.0, depthM),
                                  AtM(31.0, kDepthM), AtM(18.0, kDepthM)}};
        layout.mLots[2].mArea = {{AtM(36.0, 0.0), AtM(54.0, 0.0), AtM(54.0, kDepthM),
                                  AtM(41.0, kDepthM), AtM(36.0, depthM)}};
        LayOut(layout, kKindergarten);
        return layout;
    };
    const double leastM = CityGrammar::Detail::kKindergartenLeastDepthM;
    EXPECT_TRUE(LotsWith(layOut(leastM - 0.05), AmenityKind::Kindergarten).empty());
    EXPECT_EQ(LotsWith(layOut(leastM + 0.05), AmenityKind::Kindergarten),
              std::vector<std::uint32_t>{1});
}

TEST(LotAmenities, KeepsASecondKindergartenAwayFromTheFirst) {
    // 30 Lots of 18 m, the Centre south of the middle: the first takes the Lots whose middle lies
    // at 261 m, the first of two as near; the second the three nearest the Centre whose middle
    // lies more than 190 m from that, at 459 m, rather than next to the first.
    Layout layout = MakeRows({.mSouth = Singles(30), .mCentreEastM = 270.0, .mAsked = 400});
    LayOut(layout, kKindergarten);
    const std::vector<std::uint32_t> kindergartens = LotsWith(layout, AmenityKind::Kindergarten);
    ASSERT_EQ(kindergartens.size(), 2U);
    EXPECT_NEAR(CentroidEastM(layout, kindergartens[0]), 261.0, 1e-3);
    EXPECT_NEAR(CentroidEastM(layout, kindergartens[1]), 459.0, 1e-3);
    EXPECT_EQ(layout.mLots.size(), 26U);

    // Where no three lie far enough, the second lies next to the first.
    Layout short12 = MakeRows({.mSouth = Singles(12), .mCentreEastM = 108.0, .mAsked = 400});
    LayOut(short12, kKindergarten);
    EXPECT_EQ(LotsWith(short12, AmenityKind::Kindergarten).size(), 2U);
}

TEST(LotAmenities, MeasuresHowFarKindergartensKeepApartFromTheCentroidOfAllThreeLots) {
    // The first takes Lots 1, 2 and 3, whose centroid lies at 45 m. Lot 10 is 60 m wide, from 180
    // to 240 m: with Lots 11 and 12 after it, the middle one lies at 249 m, more than 190 m away,
    // but the three together at 228 m, nearer. So the second takes Lots 11, 12 and 13, from 240 m.
    std::vector<HandLot> lots = Singles(10);
    lots.push_back({.mWidthM = 60.0});
    const std::vector<HandLot> after = Singles(5);
    lots.insert(lots.end(), after.begin(), after.end());
    Layout layout = MakeRows({.mSouth = lots, .mCentreEastM = 45.0, .mAsked = 400});
    LayOut(layout, kKindergarten);
    const std::vector<std::uint32_t> kindergartens = LotsWith(layout, AmenityKind::Kindergarten);
    ASSERT_EQ(kindergartens.size(), 2U);
    EXPECT_EQ(layout.mLots[kindergartens[0]].mArea, Rings{RectangleM(18.0, 0.0, 72.0, kDepthM)});
    EXPECT_EQ(layout.mLots[kindergartens[1]].mArea, Rings{RectangleM(240.0, 0.0, 294.0, kDepthM)});
}

// ---- The playgrounds

TEST(LotAmenities, PutsTheFirstPlaygroundNearestTheMiddleOfTheDistrict) {
    // The District reaches 600 m round the Block, so its middle lies at (45, 28): Lot 2 of the
    // south row and Lot 7 of the north one lie as near, and the first counts.
    Layout layout = MakeRows(
        {.mSouth = Singles(5), .mNorth = Singles(5), .mNorthAtOuterEdge = false, .mAsked = 90});
    LayOut(layout, kPlayground);
    EXPECT_EQ(LotsWith(layout, AmenityKind::Playground), std::vector<std::uint32_t>{2});
    ASSERT_EQ(layout.mOpenLand.size(), 1U);
    EXPECT_EQ(layout.mOpenLand.front().mKind, OpenLandKind::Playground);
    EXPECT_EQ(layout.mOpenLand.front().mLot, std::optional<std::uint32_t>(2));
    EXPECT_EQ(layout.mOpenLand.front().mArea, layout.mLots[2].mArea);
}

TEST(LotAmenities, PutsTheSecondPlaygroundFurthestFromTheFirst) {
    // Lots 5 and 9, the ends of the north row, lie furthest from Lot 2.
    Layout layout = MakeRows(
        {.mSouth = Singles(5), .mNorth = Singles(5), .mNorthAtOuterEdge = false, .mAsked = 180});
    LayOut(layout, kPlayground);
    EXPECT_EQ(LotsWith(layout, AmenityKind::Playground), (std::vector<std::uint32_t>{2, 5}));
}

TEST(LotAmenities, PutsAPlaygroundAtNoMainStreetWhereItCan) {
    Layout layout = MakeRows({.mSouth = Singles(5),
                              .mNorth = Singles(5),
                              .mSouthMain = true,
                              .mNorthAtOuterEdge = false,
                              .mAsked = 90});
    LayOut(layout, kPlayground);
    EXPECT_EQ(LotsWith(layout, AmenityKind::Playground), std::vector<std::uint32_t>{7});

    // With Lots only at the Main Street, one of them.
    Layout onlyMain = MakeRows({.mSouth = Singles(5), .mSouthMain = true, .mAsked = 90});
    LayOut(onlyMain, kPlayground);
    EXPECT_EQ(LotsWith(onlyMain, AmenityKind::Playground).size(), 1U);
}

TEST(LotAmenities, TakesAtMostAQuarterOfTheLandOfItsDistrictKind) {
    // The District is the Block alone, 90 by 56 m: a quarter of it, 1260 square metres, holds two
    // Lots of 18 by 28 m, but not a third.
    const Rings tight = {RectangleM(0.0, 0.0, 90.0, 2.0 * kDepthM)};
    Layout two = MakeRows({.mSouth = Singles(5), .mNorth = Singles(5), .mAsked = 180});
    two.mDistricts[0].mOutline = tight;
    LayOut(two, kPlayground);
    EXPECT_EQ(LotsWith(two, AmenityKind::Playground).size(), 2U);
    EXPECT_TRUE(MissingNames(two, kPlayground).empty());

    Layout three = MakeRows({.mSouth = Singles(5), .mNorth = Singles(5), .mAsked = 270});
    three.mDistricts[0].mOutline = tight;
    LayOut(three, kPlayground);
    EXPECT_EQ(LotsWith(three, AmenityKind::Playground).size(), 2U);
    EXPECT_EQ(MissingNames(three, kPlayground), std::vector<std::string>{"playground"});

    // The three Lots of a kindergarten, 1512 square metres, need a District of 6048.
    Layout small = MakeRows({.mSouth = Singles(5), .mNorth = Singles(5), .mAsked = 200});
    small.mDistricts[0].mOutline = {RectangleM(0.0, 0.0, 90.0, (6048.0 - 1.0) / 90.0)};
    LayOut(small, kKindergarten);
    EXPECT_TRUE(LotsWith(small, AmenityKind::Kindergarten).empty());
    EXPECT_EQ(MissingNames(small, kKindergarten), std::vector<std::string>{"kindergarten"});

    Layout enough = MakeRows({.mSouth = Singles(5), .mNorth = Singles(5), .mAsked = 200});
    enough.mDistricts[0].mOutline = {RectangleM(0.0, 0.0, 90.0, (6048.0 + 1.0) / 90.0)};
    LayOut(enough, kKindergarten);
    EXPECT_EQ(LotsWith(enough, AmenityKind::Kindergarten).size(), 1U);
}

TEST(LotAmenities, PlantsTreesRoundAPlaygroundButNotAtItsStreet) {
    Layout layout = MakeRows(
        {.mSouth = Singles(5), .mNorth = Singles(5), .mNorthAtOuterEdge = false, .mAsked = 90});
    LayOut(layout, kPlayground);
    // Lot 2 reaches from 36 to 54 m east and 28 m north of its street. The trees stand 3 m inside
    // its other edges: three along each side, about 7 m apart, and two along the back.
    ASSERT_EQ(layout.mTrees.size(), 7U);
    const double insetM = CityGrammar::Detail::kPlaygroundTreeInsetM;
    for (const Tree& tree : layout.mTrees) {
        const double eastM = CityGrammar::Detail::GuToMetres(tree.mPlace.mEast);
        const double northM = CityGrammar::Detail::GuToMetres(tree.mPlace.mNorth);
        const bool onSide =
            std::abs(eastM - (36.0 + insetM)) < 1e-3 || std::abs(eastM - (54.0 - insetM)) < 1e-3;
        const bool onBack = std::abs(northM - (kDepthM - insetM)) < 1e-3;
        EXPECT_TRUE(onSide || onBack) << eastM << " " << northM;
        // None along the edge at the street.
        EXPECT_GT(northM, insetM + 5.0) << eastM << " " << northM;
    }
}

TEST(LotAmenities,
     ShowTheBasinAsWaterAndThePlaygroundAsAPlaygroundOnThePlanInTheMeasuresAndOnTheGround) {
    // The rain basin takes Lot 0, in the south-west, furthest from the Centre; the playground Lot
    // 2, in the middle. Both are 18 by 28 m.
    Layout layout = MakeRows({.mSouth = Singles(5),
                              .mNorthAtOuterEdge = false,
                              .mCentreEastM = 200.0,
                              .mCentreNorthM = 800.0,
                              .mAsked = 90});
    LayOut(layout, std::string(kRainBasin) + "\n" + std::string(kPlayground));
    ASSERT_EQ(LotsWith(layout, AmenityKind::RainBasin), std::vector<std::uint32_t>{0});
    ASSERT_EQ(LotsWith(layout, AmenityKind::Playground), std::vector<std::uint32_t>{2});

    // The Plan, at a metre a pixel: the middle of the basin is water, that of the playground has
    // the colour of a playground.
    const CityGrammar::Plan plan =
        CityGrammar::Detail::DrawLayout(layout, nullptr, {.mScaleBar = false});
    const CityGrammar::PlanImage image =
        CityGrammar::RasterisePlan(plan, static_cast<std::int32_t>(plan.mArea.mWidthM));
    const auto colourAt = [&](double eastM, double northM) {
        const auto column = static_cast<std::int32_t>(eastM - plan.mArea.mEast);
        const auto row =
            static_cast<std::int32_t>(plan.mArea.mNorth + plan.mArea.mHeightM - northM) - 1;
        const CityGrammar::Rgba8 pixel =
            image.mPixels[static_cast<std::size_t>((row * image.mWidth) + column)];
        return CityGrammar::Rgb8{.mRed = pixel.mRed, .mGreen = pixel.mGreen, .mBlue = pixel.mBlue};
    };
    EXPECT_EQ(colourAt(9.0, 14.0), CityGrammar::Detail::HexColour(0xa9c7d8));
    EXPECT_EQ(colourAt(45.0, 14.0),
              CityGrammar::Detail::ColouredColourOf(OpenLandKind::Playground));

    // The measures count the playground.
    const std::optional<CityGrammar::Detail::LayoutMeasures> measures =
        CityGrammar::Detail::MeasureLayout(layout);
    ASSERT_TRUE(measures.has_value());
    EXPECT_NEAR(measures->mSettlement.mPlaygrounds.mSquareM, 18.0 * kDepthM, 1e-6);
    EXPECT_NEAR(measures->mSettlement.mGreen.mSquareM, (18.0 * kDepthM) - (10.0 * 20.0), 1e-6);

    // The ground shows the water of the basin and the playground as the paths and playgrounds
    // are.
    const CityGrammar::Detail::GroundObjects objects =
        CityGrammar::Detail::MakeGroundObjects(layout, nullptr, nullptr).value();
    const GroundChecks::GroundLayers layers =
        GroundChecks::LayersOf(objects.mGround, objects.mZero);
    ASSERT_EQ(layers.mFault, "");
    std::map<std::string, double> byColour;
    for (const auto& [layer, triangles] : layers.mTriangles) {
        byColour[layer.mColour] += GroundChecks::SquareMetresOf(triangles);
    }
    EXPECT_NEAR(byColour["water"], 10.0 * 20.0, 1e-6);
    EXPECT_NEAR(byColour["path"], 18.0 * kDepthM, 1e-6);
}

// ---- What they take and get

TEST(LotAmenities, TakesOutALotAndMovesWhatNamesTheLotsAfterIt) {
    Layout layout = MakeRows({.mSouth = {kSingle, kSemi, kSemi, kSingle}});
    layout.mFootprints.push_back(Footprint{.mLot = 3});
    layout.mOpenLand.push_back(OpenLand{.mLot = 2});
    layout.mWalls.push_back(WallLine{.mLot = 3});
    RemoveLot(layout, 0);
    ASSERT_EQ(layout.mLots.size(), 3U);
    EXPECT_EQ(layout.mLots[0].mPartner, std::optional<std::uint32_t>(1));
    EXPECT_EQ(layout.mLots[1].mPartner, std::optional<std::uint32_t>(0));
    EXPECT_EQ(layout.mFootprints.front().mLot, 2U);
    EXPECT_EQ(layout.mOpenLand.front().mLot, std::optional<std::uint32_t>(1));
    EXPECT_EQ(layout.mWalls.front().mLot, std::optional<std::uint32_t>(2));
    // A partner of the Lot taken out is left without one.
    RemoveLot(layout, 0);
    EXPECT_FALSE(layout.mLots[0].mPartner.has_value());
}

TEST(LotAmenities, GivesTheRainBasinAndThePlaygroundsNoBuildingAndTheKindergartenItsOwn) {
    Layout layout =
        MakeRows({.mSouth = Singles(8), .mNorth = Singles(8), .mCentreEastM = 72.0, .mAsked = 200});
    const std::vector<RuleFile> files = Files();
    AddLotAmenities(layout, 0, files, SettlementSettings{.mSeed = 1});
    ASSERT_EQ(LotsWith(layout, AmenityKind::RainBasin).size(), 1U);
    ASSERT_EQ(LotsWith(layout, AmenityKind::Playground).size(), 2U);
    ASSERT_EQ(LotsWith(layout, AmenityKind::Kindergarten).size(), 1U);
    ThreadPool pool(2);
    const CityGrammar::Detail::PlacementSettings settings{
        .mSeed = 1,
        .mPhase = 0,
        .mPhaseFacts = {.mRank = "village",
                        .mRegion = "north",
                        .mMainBuildings = 200.0,
                        .mSettlementMainBuildings = 200.0},
        .mCentre = layout.mCentre};
    const Result<void> placed =
        CityGrammar::Detail::PlaceDistrict(layout, 0, files, settings, &pool);
    ASSERT_TRUE(placed.has_value()) << placed.error().mMessage;
    for (const Footprint& footprint : layout.mFootprints) {
        const std::optional<AmenityKind> amenity = layout.mLots[footprint.mLot].mAmenity;
        EXPECT_NE(amenity, AmenityKind::RainBasin);
        EXPECT_NE(amenity, AmenityKind::Playground);
    }
    const std::uint32_t kindergarten = LotsWith(layout, AmenityKind::Kindergarten).front();
    EXPECT_EQ(std::ranges::count_if(layout.mFootprints,
                                    [&](const Footprint& footprint) {
                                        return footprint.mLot == kindergarten &&
                                               footprint.mPart ==
                                                   CityGrammar::Detail::BuildingPart::MainBuilding;
                                    }),
              1);
    EXPECT_TRUE(MissingNames(layout, kPlayground).empty());
}

TEST(LotAmenities, KeepsEverythingOfAnOlderPhase) {
    // Phase 0 has its Lots placed; Phase 1, west of it, gets all three Amenities.
    Layout layout = MakeRows({.mSouth = Singles(8), .mNorth = Singles(8), .mAsked = 0});
    const std::vector<RuleFile> files = Files();
    ThreadPool pool(2);
    const CityGrammar::Detail::PlacementSettings settings{
        .mSeed = 1,
        .mPhase = 0,
        .mPhaseFacts = {.mRank = "village", .mRegion = "north"},
        .mCentre = layout.mCentre};
    ASSERT_TRUE(CityGrammar::Detail::PlaceDistrict(layout, 0, files, settings, &pool).has_value());
    ASSERT_FALSE(layout.mFootprints.empty());
    const Layout before = layout;
    layout.mPhases.push_back(
        {.mEra = std::string(kContemporary), .mRank = "village", .mMainBuildingsAsked = 200});
    Layout newer;
    AddRows(newer, {.mSouth = Singles(8), .mNorth = Singles(8), .mPhase = 1});
    // Phase 1 lies 400 m east, its Lots after those of Phase 0.
    const auto offset = [](GridPoint& point) {
        point.mEast += MetresToGu(400.0);
    };
    for (auto& street : newer.mStreets) {
        std::ranges::for_each(street.mCentreLine, offset);
        layout.mStreets.push_back(street);
    }
    const auto district = static_cast<std::uint32_t>(layout.mDistricts.size());
    const auto block = static_cast<std::uint32_t>(layout.mBlocks.size());
    for (auto& newDistrict : newer.mDistricts) {
        for (Ring& ring : newDistrict.mOutline) {
            std::ranges::for_each(ring, offset);
        }
        layout.mDistricts.push_back(newDistrict);
    }
    for (Block& newBlock : newer.mBlocks) {
        std::ranges::for_each(newBlock.mArea.front(), offset);
        newBlock.mDistrict = district;
        layout.mBlocks.push_back(newBlock);
    }
    const auto firstLot = static_cast<std::uint32_t>(layout.mLots.size());
    for (Lot& lot : newer.mLots) {
        std::ranges::for_each(lot.mArea.front(), offset);
        lot.mBlock = block;
        if (lot.mPartner.has_value()) {
            *lot.mPartner += firstLot;
        }
        layout.mLots.push_back(lot);
    }
    const std::size_t lots = layout.mLots.size();
    AddLotAmenities(layout, 1, files, SettlementSettings{.mSeed = 1});
    EXPECT_EQ(LotsWith(layout, AmenityKind::Kindergarten).size(), 1U);
    EXPECT_EQ(LotsWith(layout, AmenityKind::RainBasin).size(), 1U);
    EXPECT_EQ(layout.mLots.size(), lots - 2);
    for (const LayoutMistake& mistake : CityGrammar::Detail::CheckOlderPhasesKept(before, layout)) {
        ADD_FAILURE() << CityGrammar::Detail::Describe(mistake);
    }
}

TEST(LotAmenities, TakesTheHousesOfTheLotsTheyTakeFromTheEstimate) {
    // A Phase of the village edge after one of the Pre-industrial Era, which counts for nothing:
    // 250 Main Buildings are due a rain basin, three playgrounds and a kindergarten.
    const auto estimate = [](std::string_view lines) {
        std::vector<RuleFile> files = Files(lines);
        const CityGrammar::BuiltInRuleFile* preIndustrial =
            RuleFileChecks::BuiltInOfEra("Pre-industrial");
        EXPECT_NE(preIndustrial, nullptr);
        files.push_back(Read(preIndustrial != nullptr ? std::string(preIndustrial->mText) : ""));
        Layout layout;
        layout.mPhases.push_back({.mEra = "Pre-industrial", .mRank = "village"});
        layout.mDistricts.push_back(
            {.mEra = "Pre-industrial", .mDistrictKind = "village", .mPhase = 0});
        layout.mPhases.push_back(
            {.mEra = std::string(kContemporary), .mRank = "village", .mMainBuildingsAsked = 250});
        AddRows(layout, {.mSouth = Singles(8), .mPhase = 1});
        layout.mBlocks.clear();
        layout.mLots.clear();
        return CityGrammar::Detail::EstimatePhaseMainBuildings(
            layout, 1, files, SettlementSettings{.mSeed = 1}, nullptr, nullptr);
    };
    const double without = estimate("");
    EXPECT_GT(without, 6.0);
    EXPECT_NEAR(estimate(std::string(kRainBasin) + "\n" + std::string(kPlayground) + "\n" +
                         std::string(kKindergarten)),
                without - 1.0 - 3.0 - 2.0, 1e-9);
}

TEST(LotAmenities, GivesTheSameLayoutOnEverySystem) {
    Layout layout = MakeRows(
        {.mSouth = Singles(20), .mNorth = Singles(20), .mCentreEastM = 50.0, .mAsked = 450});
    AddLotAmenities(layout, 0, Files(), SettlementSettings{.mSeed = 7});
    // Pinned: a change here means the Amenities on Lots moved, in every build alike.
    EXPECT_EQ(CityGrammar::Detail::HashLayout(layout), 3741691021216740614ULL);
}
