#include "Geometry/Grid.hpp"
#include "Geometry/Polygon.hpp"
#include "HandMadeLots.hpp"
#include "Layout/Layout.hpp"
#include "Placement/Amenities.hpp"
#include "Placement/AmenityLots.hpp"
#include "Placement/AmenityValues.hpp"
#include "Placement/LotFrame.hpp"
#include "Rules/RuleFile.hpp"
#include "unit/Rules/RuleFileChecks.hpp"

#include <CityGrammar/Result.hpp>
#include <CityGrammar/RuleFiles.hpp>
#include <CityGrammar/SettlementSettings.hpp>

#include <gtest/gtest.h>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

// What the Amenities of the Centre and those of later Phases share: the values of a line, the Main
// Buildings asked for up to a Phase, open land on a Block, and a Lot at an edge with a street.

using CityGrammar::Result;
using CityGrammar::SettlementSettings;
using CityGrammar::Detail::AddOpenLand;
using CityGrammar::Detail::AmenityDefinition;
using CityGrammar::Detail::AmenityValues;
using CityGrammar::Detail::DistrictKind;
using CityGrammar::Detail::FrameOfEdge;
using CityGrammar::Detail::kTownHallBeyondEdgeM;
using CityGrammar::Detail::Layout;
using CityGrammar::Detail::LotAtEdge;
using CityGrammar::Detail::LotFrame;
using CityGrammar::Detail::OpenLandKind;
using CityGrammar::Detail::Ring;
using CityGrammar::Detail::Rings;
using CityGrammar::Detail::RuleFile;
using CityGrammar::Detail::SettlementMainBuildingsUpTo;
using CityGrammar::Detail::TwiceAreaToSquareMetres;
using CityGrammar::Detail::TwiceSignedArea;
using HandMadeLots::AtM;
using HandMadeLots::RectangleM;

namespace {

constexpr std::string_view kGruenderzeit = "Gründerzeit";

// The Gründerzeit Rule File, with the lines of `amenities` of `tenements` replaced by `lines`.
RuleFile GruenderzeitWith(std::string_view lines) {
    const CityGrammar::BuiltInRuleFile* builtIn = RuleFileChecks::BuiltInOfEra(kGruenderzeit);
    EXPECT_NE(builtIn, nullptr);
    std::string text = builtIn != nullptr ? std::string(builtIn->mText) : std::string();
    const std::size_t from = text.find("[tenements.amenities]\n");
    const std::size_t to = text.find("\n# ---------- Middle-class rows");
    EXPECT_NE(from, std::string::npos);
    EXPECT_NE(to, std::string::npos);
    if (from != std::string::npos && to != std::string::npos) {
        text.replace(from, to - from, "[tenements.amenities]\n" + std::string(lines) + "\n");
    }
    Result<RuleFile> file = CityGrammar::Detail::ReadRuleFile(text);
    EXPECT_TRUE(file.has_value()) << file.error().mMessage << " " << file.error().mKeyPath;
    return file.has_value() ? std::move(file).value() : RuleFile{};
}

// Two Phases asking for 300 and then `asked` Main Buildings, the second with the Rank `rank` and
// one District of `tenements`, District 0.
Layout TwoPhases(std::uint32_t asked, std::string rank) {
    Layout layout;
    layout.mPhases.push_back({.mEra = "Pre-industrial", .mMainBuildingsAsked = 300});
    layout.mPhases.push_back({.mEra = std::string(kGruenderzeit),
                              .mRank = std::move(rank),
                              .mMainBuildingsAsked = asked});
    layout.mDistricts.push_back(
        {.mEra = std::string(kGruenderzeit), .mDistrictKind = "tenements", .mPhase = 1});
    return layout;
}

// The line named `name` of `tenements` in `file`.
const AmenityDefinition& LineOf(const RuleFile& file, std::string_view name) {
    const auto kind = std::ranges::find(file.mDistrictKinds, "tenements", &DistrictKind::mName);
    EXPECT_NE(kind, file.mDistrictKinds.end());
    const auto line = std::ranges::find(kind->mAmenities, name, &AmenityDefinition::mName);
    EXPECT_NE(line, kind->mAmenities.end());
    return *line;
}

std::size_t TenementsIndex(const RuleFile& file) {
    return static_cast<std::size_t>(
        std::ranges::find(file.mDistrictKinds, "tenements", &DistrictKind::mName) -
        file.mDistrictKinds.begin());
}

double SquareMetresOf(const Rings& area) {
    return TwiceAreaToSquareMetres(TwiceSignedArea(area));
}

// A square of 40 m by 40 m, and the frame of its south edge.
const Rings kSquare = {RectangleM(0.0, 0.0, 40.0, 40.0)};

LotFrame SouthFrame() {
    return FrameOfEdge(kSquare.front(), 0);
}

} // namespace

// ---- The Main Buildings asked for up to a Phase

TEST(SettlementMainBuildingsUpTo, AddsUpThePhasesUpToAndWithTheOneAsked) {
    Layout layout = TwoPhases(200, "small_town");
    layout.mPhases.push_back({.mMainBuildingsAsked = 50});
    EXPECT_EQ(SettlementMainBuildingsUpTo(layout, 0), 300.0);
    EXPECT_EQ(SettlementMainBuildingsUpTo(layout, 1), 500.0);
    EXPECT_EQ(SettlementMainBuildingsUpTo(layout, 2), 550.0);
    // Phases that the Layout lacks add nothing.
    EXPECT_EQ(SettlementMainBuildingsUpTo(layout, 7), 550.0);
    EXPECT_EQ(SettlementMainBuildingsUpTo(Layout{}, 0), 0.0);
}

// ---- The values of a line

TEST(AmenityValues, TakesTheFactsOfTheDistrictsPhase) {
    const RuleFile file = GruenderzeitWith(
        R"(court = { when = "not rank is village", where = "corner", width = [ { when = "rank is big_city", do = 70 }, { do = 40 } ] })");
    const SettlementSettings settings{.mSeed = 1};
    const AmenityDefinition& court = LineOf(file, "court");

    AmenityValues city(TwoPhases(200, "big_city"), 0, file, TenementsIndex(file), settings);
    EXPECT_TRUE(city.Holds(court));
    EXPECT_EQ(city.Number(court.mWidthM, "court.width"), 70.0);
    EXPECT_EQ(city.SettlementMainBuildings(), 500.0);

    AmenityValues town(TwoPhases(200, "small_town"), 0, file, TenementsIndex(file), settings);
    EXPECT_TRUE(town.Holds(court));
    EXPECT_EQ(town.Number(court.mWidthM, "court.width"), 40.0);

    // A Rank that is no word of the fact counts as a village.
    AmenityValues unknown(TwoPhases(200, "hamlet"), 0, file, TenementsIndex(file), settings);
    EXPECT_FALSE(unknown.Holds(court));
}

TEST(AmenityValues, GivesTheFirstNumberAboveZero) {
    const RuleFile file = GruenderzeitWith(
        R"(court = { where = "corner", width = [ { do = 0 }, { do = -5 }, { when = "settlement.main_buildings >= 500", do = 30 }, { do = 20 } ] })");
    const SettlementSettings settings{.mSeed = 1};
    const AmenityDefinition& court = LineOf(file, "court");

    // 300 and 200 Main Buildings: the third case applies, as both Phases count.
    AmenityValues five(TwoPhases(200, "small_town"), 0, file, TenementsIndex(file), settings);
    EXPECT_TRUE(five.Holds(court));
    EXPECT_EQ(five.Number(court.mWidthM, "court.width"), 30.0);
    AmenityValues four(TwoPhases(199, "small_town"), 0, file, TenementsIndex(file), settings);
    EXPECT_EQ(four.Number(court.mWidthM, "court.width"), 20.0);
    // Without cases, there is none.
    EXPECT_EQ(four.Number(court.mLengthM, "court.length"), std::nullopt);
}

// ---- Open land on a Block

TEST(AmenityOpenLand, AddsEachPieceTidiedAndLeavesOutEmptyOnes) {
    Layout layout;
    layout.mOpenLand.push_back({.mKind = OpenLandKind::Square, .mBlock = 9});
    // A ring with a point twice and one along the edge, and one with no area.
    const Ring untidy = {AtM(0.0, 0.0),   AtM(5.0, 0.0),   AtM(10.0, 0.0),
                         AtM(10.0, 10.0), AtM(10.0, 10.0), AtM(0.0, 10.0)};
    const Ring flat = {AtM(20.0, 0.0), AtM(30.0, 0.0), AtM(25.0, 0.0)};
    AddOpenLand(layout, 3, OpenLandKind::Green,
                {Rings{untidy}, Rings{flat}, Rings{RectangleM(40.0, 0.0, 50.0, 5.0)}});

    ASSERT_EQ(layout.mOpenLand.size(), 3U);
    EXPECT_EQ(layout.mOpenLand[0].mBlock, 9U);
    for (std::size_t i = 1; i < layout.mOpenLand.size(); ++i) {
        EXPECT_EQ(layout.mOpenLand[i].mKind, OpenLandKind::Green);
        EXPECT_EQ(layout.mOpenLand[i].mBlock, 3U);
        EXPECT_EQ(layout.mOpenLand[i].mLot, std::nullopt);
    }
    EXPECT_EQ(layout.mOpenLand[1].mArea, (Rings{RectangleM(0.0, 0.0, 10.0, 10.0)}));
    EXPECT_EQ(layout.mOpenLand[2].mArea, (Rings{RectangleM(40.0, 0.0, 50.0, 5.0)}));
}

// ---- A Lot at an edge with a street

TEST(AmenityLotAtEdge, CutsTheRectangleBehindTheEdgeToTheLand) {
    // The rectangle reaches kTownHallBeyondEdgeM before the edge, but the cut gives that side.
    ASSERT_GT(kTownHallBeyondEdgeM, 0.0);
    const std::optional<Rings> lot = LotAtEdge(kSquare, SouthFrame(), 14.0, 26.0, 12.0, 144.0);
    ASSERT_TRUE(lot.has_value());
    EXPECT_EQ(*lot, (Rings{RectangleM(14.0, 0.0, 26.0, 12.0)}));
}

TEST(AmenityLotAtEdge, TakesTheLargestPieceAndGivesNoneBelowTheLeastArea) {
    // Half of the rectangle lies west of the land: 6 m by 10 m are left.
    const std::optional<Rings> half = LotAtEdge(kSquare, SouthFrame(), -6.0, 6.0, 10.0, 60.0);
    ASSERT_TRUE(half.has_value());
    EXPECT_EQ(*half, (Rings{RectangleM(0.0, 0.0, 6.0, 10.0)}));
    EXPECT_EQ(SquareMetresOf(*half), 60.0);

    // Just above that, none.
    const std::optional<Rings> tooSmall = LotAtEdge(kSquare, SouthFrame(), -6.0, 6.0, 10.0, 60.001);
    ASSERT_TRUE(tooSmall.has_value());
    EXPECT_TRUE(tooSmall->empty());

    // Wholly outside the land, none.
    const std::optional<Rings> outside = LotAtEdge(kSquare, SouthFrame(), 50.0, 60.0, 10.0, 0.0);
    ASSERT_TRUE(outside.has_value());
    EXPECT_TRUE(outside->empty());
}

TEST(AmenityLotAtEdge, StandsAtTheEdgeOfItsFrame) {
    // The north edge of the square, run from east to west, with `back` to the south.
    const Ring& outline = kSquare.front();
    const auto north =
        static_cast<std::size_t>(std::ranges::find(outline, AtM(40.0, 40.0)) - outline.begin());
    const LotFrame frame = FrameOfEdge(outline, north);
    const std::optional<Rings> lot = LotAtEdge(kSquare, frame, 0.0, 10.0, 15.0, 150.0);
    ASSERT_TRUE(lot.has_value());
    EXPECT_EQ(*lot, (Rings{RectangleM(30.0, 25.0, 40.0, 40.0)}));
}
