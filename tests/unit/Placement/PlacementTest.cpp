#include "Placement/Placement.hpp"

#include "Geometry/Clipper.hpp"
#include "Geometry/Grid.hpp"
#include "Geometry/Polygon.hpp"
#include "Geometry/Rings.hpp"
#include "HandMadeLots.hpp"
#include "Layout/Layout.hpp"
#include "Layout/LayoutCheck.hpp"
#include "PlacementChecks.hpp"
#include "Rules/RuleFile.hpp"
#include "unit/Rules/RuleFileChecks.hpp"

#include <CityGrammar/Result.hpp>

#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

using CityGrammar::ErrorCode;
using CityGrammar::Result;
using CityGrammar::Detail::AddLotPlacement;
using CityGrammar::Detail::Boolean;
using CityGrammar::Detail::BooleanOperation;
using CityGrammar::Detail::BuildingPart;
using CityGrammar::Detail::CheckLayout;
using CityGrammar::Detail::Footprint;
using CityGrammar::Detail::GridPoint;
using CityGrammar::Detail::GuToMetres;
using CityGrammar::Detail::KeptChoice;
using CityGrammar::Detail::Layout;
using CityGrammar::Detail::LayoutMistake;
using CityGrammar::Detail::Lot;
using CityGrammar::Detail::LotPlacement;
using CityGrammar::Detail::MakeCanonical;
using CityGrammar::Detail::MakeCanonicalArea;
using CityGrammar::Detail::MetresToGu;
using CityGrammar::Detail::OpenLand;
using CityGrammar::Detail::OpenLandKind;
using CityGrammar::Detail::PlaceLot;
using CityGrammar::Detail::PlacementSettings;
using CityGrammar::Detail::ReadRuleFile;
using CityGrammar::Detail::Ring;
using CityGrammar::Detail::Rings;
using CityGrammar::Detail::RingsNearer;
using CityGrammar::Detail::RuleFile;
using CityGrammar::Detail::Section;
using CityGrammar::Detail::Street;
using CityGrammar::Detail::TwiceAreaToSquareMetres;
using CityGrammar::Detail::TwiceSignedArea;
using HandMadeLots::AtM;
using HandMadeLots::LotsSpec;
using HandMadeLots::MakeLots;
using HandMadeLots::RectangleM;
using HandMadeLots::Turned;
using PlacementChecks::DepthM;
using PlacementChecks::OfPart;
using PlacementChecks::Place;
using PlacementChecks::WidthM;
using RuleFileChecks::ReadTestRules;
using RuleFileChecks::ReplaceOnce;

namespace {

// Reads a Rule File's text, failing the test on a mistake.
std::optional<RuleFile> Read(const std::string& text) {
    const Result<RuleFile> read = ReadRuleFile(text);
    if (!read.has_value()) {
        ADD_FAILURE() << read.error().mMessage << " at " << read.error().mLine << ":"
                      << read.error().mColumn << ", " << read.error().mKeyPath;
        return std::nullopt;
    }
    return read.value();
}

// The text of the Rule File `name` in tests/rules, with `from` replaced by `to`, which must stand
// in it.
std::string Changed(std::string_view name, std::string_view from, std::string_view to) {
    std::string text = ReadTestRules(name);
    ReplaceOnce(text, from, to);
    return text;
}

// A Rule File with one District Kind, `test`, whose placement holds `placement`.
std::optional<RuleFile> WithPlacement(std::string_view placement, std::string_view choices = {}) {
    std::string text = "format = 1\nera = \"Test\"\n\n";
    if (!choices.empty()) {
        text += "[test.choices]\n" + std::string(choices) + "\n\n";
    }
    text += "[test.placement]\n" + std::string(placement) + "\n";
    return Read(text);
}

PlacementSettings Settings(std::uint64_t seed = 7) {
    return PlacementSettings{
        .mSeed = seed,
        .mPhase = 0,
        .mPhaseFacts = {.mRank = "big_city", .mRegion = "north", .mMainBuildings = 400.0},
        .mCentre = AtM(0.0, -500.0),
        .mBlockSides = {}};
}

// The open land of `placement` that is `kind`.
std::vector<OpenLand> OfKind(const LotPlacement& placement, OpenLandKind kind) {
    std::vector<OpenLand> found;
    std::ranges::copy_if(placement.mOpenLand, std::back_inserter(found),
                         [kind](const OpenLand& land) { return land.mKind == kind; });
    return found;
}

double AreaSquareM(const Rings& rings) {
    return TwiceAreaToSquareMetres(TwiceSignedArea(rings));
}

// `ring` mirrored at the line east = `eastM`, canonical again.
Ring Mirrored(const Ring& ring, double eastM) {
    const std::int64_t twiceGu = 2 * MetresToGu(eastM);
    Ring mirrored;
    for (auto point = ring.rbegin(); point != ring.rend(); ++point) {
        mirrored.push_back({.mEast = twiceGu - point->mEast, .mNorth = point->mNorth});
    }
    Rings rings{mirrored};
    MakeCanonical(rings);
    return rings.front();
}

// The tenements of gruenderzeit.toml, every Block packed.
std::optional<RuleFile> PackedTenements() {
    return Read(Changed("gruenderzeit.toml",
                        "from = \"25%: nearly_empty | 50%: normal | 25%: packed\"",
                        "from = \"0%: nearly_empty | 0%: normal | 100%: packed\""));
}

// A Pair of the District Kind `test` behind a slanted street, its Lots given in grid units,
// counter-clockwise from the outer front corner of `first` and from the inner one of `second`, so
// that the front runs from first[0] through second[0] to second[1]. The street's land ends about a
// grid unit in front of it.
Layout SlantedPair(const Ring& first, const Ring& second) {
    const GridPoint& from = first[0];
    const GridPoint& to = second[1];
    const auto eastGu = static_cast<double>(to.mEast - from.mEast);
    const auto northGu = static_cast<double>(to.mNorth - from.mNorth);
    const double lengthGu = std::sqrt((eastGu * eastGu) + (northGu * northGu));
    // `point` moved along the front and out onto the street, in metres.
    const auto moved = [&](const GridPoint& point, double alongM, double outM) {
        return GridPoint{
            .mEast = point.mEast + MetresToGu(((eastGu * alongM) + (northGu * outM)) / lengthGu),
            .mNorth = point.mNorth + MetresToGu(((northGu * alongM) - (eastGu * outM)) / lengthGu)};
    };
    Layout layout = MakeLots({.mDistrictKind = "test"});
    layout.mStreets[0].mCentreLine = {moved(from, -9.0, 8.0), moved(to, 9.0, 8.0)};
    layout.mDistricts[0].mOutline = {{moved(from, -20.0, 9.0), moved(to, 20.0, 9.0),
                                      moved(to, 20.0, -60.0), moved(from, -20.0, -60.0)}};
    MakeCanonicalArea(layout.mDistricts[0].mOutline);
    layout.mLots[0].mArea = {first};
    layout.mLots[1].mArea = {second};
    for (Lot& lot : layout.mLots) {
        MakeCanonicalArea(lot.mArea);
    }
    layout.mBlocks[0].mArea =
        Boolean(BooleanOperation::Union, layout.mLots[0].mArea, layout.mLots[1].mArea)
            .value_or(Rings{});
    return layout;
}

TEST(Placement, BuildsAPackedTenementLotWithFrontSideWingRearBuildingAndCourtyard) {
    const std::optional<RuleFile> file = PackedTenements();
    ASSERT_TRUE(file.has_value());
    const Layout layout = MakeLots({});
    const LotPlacement placed = Place(layout, 0, *file, Settings());

    ASSERT_EQ(placed.mFootprints.size(), 3U);
    const Footprint& front = placed.mFootprints[0];
    EXPECT_EQ(front.mPart, BuildingPart::MainBuilding);
    EXPECT_EQ(front.mOutline, RectangleM(0, 0, 18, 12.5));
    EXPECT_EQ(front.mStoreys, 4);
    EXPECT_EQ(front.mPlacedBy.mName, "Lot");
    EXPECT_EQ(front.mPlacedBy.mSection, Section::Placement);
    EXPECT_EQ(front.mPlacedBy.mDistrictKind, "tenements");
    EXPECT_EQ(front.mStoreysFrom.mName, "storeys");

    // The partner, Lot 1, lies east, so the wing stands at the east side.
    const Footprint& wing = placed.mFootprints[1];
    EXPECT_EQ(wing.mPart, BuildingPart::SideWing);
    EXPECT_EQ(wing.mOutline, RectangleM(12.5, 12.5, 18, 29.5));
    EXPECT_EQ(wing.mPlacedBy.mName, "Wing");
    EXPECT_EQ(wing.mMainBuilding, 0U);

    const Footprint& rear = placed.mFootprints[2];
    EXPECT_EQ(rear.mPart, BuildingPart::RearBuilding);
    EXPECT_EQ(rear.mOutline, RectangleM(0, 29.5, 18, 40));
    EXPECT_EQ(rear.mPlacedBy.mName, "Yard");
    EXPECT_EQ(rear.mPlacedBy.mCase, 3U);
    EXPECT_EQ(rear.mMainBuilding, 0U);

    const std::vector<OpenLand> courtyards = OfKind(placed, OpenLandKind::Courtyard);
    ASSERT_EQ(courtyards.size(), 1U);
    EXPECT_EQ(courtyards[0].mArea, Rings{RectangleM(0, 12.5, 12.5, 29.5)});
    EXPECT_EQ(courtyards[0].mLot, 0U);
    EXPECT_TRUE(OfKind(placed, OpenLandKind::Green).empty());
}

TEST(Placement, BuildsThePartnerOfATenementLotAsItsExactMirrorImage) {
    const std::optional<RuleFile> file = PackedTenements();
    ASSERT_TRUE(file.has_value());
    const Layout layout = MakeLots({});
    const LotPlacement west = Place(layout, 0, *file, Settings());
    const LotPlacement east = Place(layout, 1, *file, Settings());

    ASSERT_EQ(west.mFootprints.size(), 3U);
    ASSERT_EQ(east.mFootprints.size(), west.mFootprints.size());
    for (std::size_t i = 0; i < west.mFootprints.size(); ++i) {
        EXPECT_EQ(east.mFootprints[i].mOutline, Mirrored(west.mFootprints[i].mOutline, 18.0)) << i;
        EXPECT_EQ(east.mFootprints[i].mPart, west.mFootprints[i].mPart);
        EXPECT_EQ(east.mFootprints[i].mStoreys, west.mFootprints[i].mStoreys);
        EXPECT_EQ(east.mFootprints[i].mMainBuilding, west.mFootprints[i].mMainBuilding);
    }
    ASSERT_EQ(east.mOpenLand.size(), west.mOpenLand.size());
    for (std::size_t i = 0; i < west.mOpenLand.size(); ++i) {
        ASSERT_EQ(west.mOpenLand[i].mArea.size(), 1U);
        EXPECT_EQ(east.mOpenLand[i].mArea, Rings{Mirrored(west.mOpenLand[i].mArea[0], 18.0)});
    }
}

TEST(Placement, GivesATenementLot30MetresDeepNoRearBuilding) {
    const std::optional<RuleFile> file = Read(ReadTestRules("gruenderzeit.toml"));
    ASSERT_TRUE(file.has_value());
    const Layout layout = MakeLots({.mDepthM = 30});
    std::size_t withFront = 0;
    for (std::uint64_t seed = 0; seed < 200; ++seed) {
        const LotPlacement placed = Place(layout, 0, *file, Settings(seed));
        EXPECT_TRUE(OfPart(placed, BuildingPart::RearBuilding).empty()) << seed;
        withFront += OfPart(placed, BuildingPart::MainBuilding).size();
    }
    EXPECT_EQ(withFront, 200U);
}

TEST(Placement, RaisingTheRearShareOnlyAddsRearBuildings) {
    const std::optional<RuleFile> fifty = Read(ReadTestRules("gruenderzeit.toml"));
    const std::optional<RuleFile> fiftyFive = Read(
        Changed("gruenderzeit.toml", "rear_share = { value = 50,", "rear_share = { value = 55,"));
    ASSERT_TRUE(fifty.has_value() && fiftyFive.has_value());
    const Layout layout = MakeLots({.mCount = 10});
    std::size_t lots = 0;
    std::size_t added = 0;
    std::size_t removed = 0;
    for (std::uint64_t seed = 0; seed < 200; ++seed) {
        for (std::uint32_t lot = 0; lot < 10; ++lot) {
            const bool before =
                !OfPart(Place(layout, lot, *fifty, Settings(seed)), BuildingPart::RearBuilding)
                     .empty();
            const bool after =
                !OfPart(Place(layout, lot, *fiftyFive, Settings(seed)), BuildingPart::RearBuilding)
                     .empty();
            added += !before && after ? 1U : 0U;
            removed += before && !after ? 1U : 0U;
            ++lots;
        }
    }
    EXPECT_EQ(lots, 2000U);
    EXPECT_GT(added, 0U);
    EXPECT_EQ(removed, 0U);
}

TEST(Placement, AnUnusedChoiceChangesNoBuilding) {
    const std::optional<RuleFile> plain = Read(ReadTestRules("gruenderzeit.toml"));
    const std::optional<RuleFile> more = Read(Changed(
        "gruenderzeit.toml", "[tenements.choices]\n",
        "[tenements.choices]\nunused = { per = \"building\", from = \"50%: a | 50%: b\" }\n"));
    ASSERT_TRUE(plain.has_value() && more.has_value());
    const Layout layout = MakeLots({.mCount = 4});
    std::size_t footprints = 0;
    for (std::uint64_t seed = 0; seed < 50; ++seed) {
        for (std::uint32_t lot = 0; lot < 4; ++lot) {
            const LotPlacement before = Place(layout, lot, *plain, Settings(seed));
            const LotPlacement after = Place(layout, lot, *more, Settings(seed));
            EXPECT_EQ(after.mFootprints, before.mFootprints);
            EXPECT_EQ(after.mOpenLand, before.mOpenLand);
            footprints += before.mFootprints.size();
        }
    }
    EXPECT_GT(footprints, 200U);
}

// Whether the Main Building of a village Lot was placed by the rules of a cottage.
bool BuiltAsCottage(const LotPlacement& placed) {
    const std::vector<Footprint> mains = OfPart(placed, BuildingPart::MainBuilding);
    EXPECT_EQ(mains.size(), 1U);
    return !mains.empty() && (mains[0].mPlacedBy.mName == "CottageRow" ||
                              mains[0].mPlacedBy.mName == "LongCottageRow");
}

TEST(Placement, BuildsAVillageLotAsTheUseItKeepsWhateverItsDistanceFromTheCentre) {
    const std::optional<RuleFile> file = Read(ReadTestRules("pre_industrial.toml"));
    ASSERT_TRUE(file.has_value());
    Layout layout = MakeLots({.mDistrictKind = "village",
                              .mCount = 2,
                              .mWidthM = 32,
                              .mDepthM = 62,
                              .mPartners = false,
                              .mMainStreet = true});
    layout.mLots[0].mKeptChoices = {
        KeptChoice{.mChoice = "use", .mResult = std::string("cottage")}};
    layout.mLots[1].mKeptChoices = {KeptChoice{.mChoice = "use", .mResult = std::string("farm")}};
    std::size_t cottages = 0;
    std::size_t farms = 0;
    for (std::uint64_t seed = 0; seed < 200; ++seed) {
        PlacementSettings settings = Settings(seed);
        // More than 45 Main Buildings, so that `use` would ask `centre.distance`, which lies on one
        // side of 170 m or the other.
        settings.mPhaseFacts.mMainBuildings = 100.0;
        settings.mCentre = AtM(16.0, seed % 2 == 0 ? 131.0 : 331.0);
        cottages += BuiltAsCottage(Place(layout, 0, *file, settings)) ? 1U : 0U;
        farms += BuiltAsCottage(Place(layout, 1, *file, settings)) ? 0U : 1U;
    }
    EXPECT_EQ(cottages, 200U);
    EXPECT_EQ(farms, 200U);
}

TEST(Placement, ReportsRulesThatCallEachOtherWithTheLineOfTheCase) {
    // Lines 6 and 7.
    const std::optional<RuleFile> file =
        WithPlacement("Lot = \"Ping\"\nPing = \"Pong\"\nPong = \"Ping\"");
    ASSERT_TRUE(file.has_value());
    const Layout layout = MakeLots({.mDistrictKind = "test"});
    const Result<LotPlacement> placed = PlaceLot(layout, 0, *file, Settings());
    ASSERT_FALSE(placed.has_value());
    EXPECT_EQ(placed.error().mCode, ErrorCode::RuleFileInvalid);
    EXPECT_TRUE(placed.error().mLine == 6 || placed.error().mLine == 7) << placed.error().mLine;
    EXPECT_GT(placed.error().mColumn, 0);
    EXPECT_TRUE(placed.error().mKeyPath == "test.placement.Ping" ||
                placed.error().mKeyPath == "test.placement.Pong")
        << placed.error().mKeyPath;
    EXPECT_NE(placed.error().mMessage.find("64"), std::string::npos) << placed.error().mMessage;
}

TEST(Placement, ReportsACutThatMakesTooManyPartsWithItsCase) {
    const std::optional<RuleFile> file =
        WithPlacement("Lot = [{ when = \"lot.depth > 100\", do = \"Green\" },\n"
                      "       { do = \"across { repeat 0.001: Green }\" }]");
    ASSERT_TRUE(file.has_value());
    const Layout layout = MakeLots({.mDistrictKind = "test"});
    const Result<LotPlacement> placed = PlaceLot(layout, 0, *file, Settings());
    ASSERT_FALSE(placed.has_value());
    EXPECT_EQ(placed.error().mCode, ErrorCode::RuleFileInvalid);
    EXPECT_EQ(placed.error().mLine, 6);
    EXPECT_EQ(placed.error().mKeyPath, "test.placement.Lot[1].do");
}

TEST(Placement, RepeatsPartsWithSizesOfTheirOwnUntilTheNextDoesNotFit) {
    const std::optional<RuleFile> file =
        WithPlacement("Lot = \"back { 10: Row | rest: Green }\"\n"
                      "Row = \"across { repeat width: Front | rest: Green }\"",
                      "width = { per = \"building\", from = \"50%: 4 | 50%: 6\" }");
    ASSERT_TRUE(file.has_value());
    const Layout layout = MakeLots({.mDistrictKind = "test", .mWidthM = 30});
    std::size_t fours = 0;
    std::size_t sixes = 0;
    for (std::uint64_t seed = 0; seed < 50; ++seed) {
        const LotPlacement placed = Place(layout, 0, *file, Settings(seed));
        double usedM = 0.0;
        for (const Footprint& front : placed.mFootprints) {
            const double widthM = WidthM(front.mOutline);
            EXPECT_TRUE(widthM == 4.0 || widthM == 6.0) << widthM;
            fours += widthM == 4.0 ? 1U : 0U;
            sixes += widthM == 6.0 ? 1U : 0U;
            usedM += widthM;
        }
        EXPECT_LE(usedM, 30.0);
        // The next one, at most 6 m, didn't fit.
        EXPECT_GT(usedM, 24.0);
    }
    EXPECT_GT(fours, 20U);
    EXPECT_GT(sixes, 20U);
}

// How many Fronts `across { greenM: Green | repeat 10: Front }` makes on a Lot 30 m wide.
std::size_t FrontsAfterGreen(std::string_view greenM) {
    const std::optional<RuleFile> file =
        WithPlacement("Lot = \"across { " + std::string(greenM) + ": Green | repeat 10: Front }\"");
    if (!file.has_value()) {
        return 0;
    }
    const Layout layout = MakeLots({.mDistrictKind = "test", .mWidthM = 30});
    return Place(layout, 0, *file, Settings()).mFootprints.size();
}

TEST(Placement, CountsOneMoreRepeatedPartAsFittingWhenLessThan2CentimetresAreMissing) {
    EXPECT_EQ(FrontsAfterGreen("0.01"), 3U);
    EXPECT_EQ(FrontsAfterGreen("0.03"), 2U);
}

TEST(Placement, StretchesRepeatedPartsToFillACutWithoutRest) {
    const std::optional<RuleFile> file = WithPlacement("Lot = \"across { repeat 7: Front }\"");
    ASSERT_TRUE(file.has_value());
    const Layout layout = MakeLots({.mDistrictKind = "test", .mWidthM = 30});
    const LotPlacement placed = Place(layout, 0, *file, Settings());
    ASSERT_EQ(placed.mFootprints.size(), 4U);
    for (const Footprint& front : placed.mFootprints) {
        EXPECT_NEAR(WidthM(front.mOutline), 7.5, 1.0 / 1024.0);
    }
    // Each is a building of its own, with a key of its own.
    EXPECT_NE(placed.mFootprints[0].mBuildingKey, placed.mFootprints[1].mBuildingKey);
    EXPECT_TRUE(placed.mOpenLand.empty());
}

TEST(Placement, FallsThroughToTheNextCaseWhenACutDoesNotFit) {
    const std::optional<RuleFile> file = WithPlacement(
        "Lot = [{ do = \"back { 50: Front | rest: Green }\" }, { do = \"back { 10: Front | rest: "
        "Green }\" }]");
    ASSERT_TRUE(file.has_value());
    const Layout layout = MakeLots({.mDistrictKind = "test"});
    const LotPlacement placed = Place(layout, 0, *file, Settings());
    ASSERT_EQ(placed.mFootprints.size(), 1U);
    EXPECT_EQ(placed.mFootprints[0].mOutline, RectangleM(0, 0, 18, 10));
    EXPECT_EQ(placed.mFootprints[0].mPlacedBy.mCase, 1U);
    const std::vector<OpenLand> green = OfKind(placed, OpenLandKind::Green);
    ASSERT_EQ(green.size(), 1U);
    EXPECT_EQ(green[0].mArea, Rings{RectangleM(0, 10, 18, 40)});
}

TEST(Placement, LeavesTheLandGreenWhenNoCaseFits) {
    const std::optional<RuleFile> file = WithPlacement("Lot = \"back { 50: Front }\"");
    ASSERT_TRUE(file.has_value());
    const Layout layout = MakeLots({.mDistrictKind = "test"});
    const LotPlacement placed = Place(layout, 0, *file, Settings());
    EXPECT_TRUE(placed.mFootprints.empty());
    ASSERT_EQ(placed.mOpenLand.size(), 1U);
    EXPECT_EQ(placed.mOpenLand[0].mKind, OpenLandKind::Green);
    EXPECT_EQ(placed.mOpenLand[0].mArea, layout.mLots[0].mArea);
}

TEST(Placement, GivesAGarageAndAShedOneStorey) {
    const std::optional<RuleFile> file =
        WithPlacement("storeys = \"4\"\nLot = \"across { 6: Garage | 6: Shed | rest: Front }\"");
    ASSERT_TRUE(file.has_value());
    const Layout layout = MakeLots({.mDistrictKind = "test"});
    const LotPlacement placed = Place(layout, 0, *file, Settings());
    ASSERT_EQ(placed.mFootprints.size(), 3U);
    EXPECT_EQ(placed.mFootprints[0].mPart, BuildingPart::Garage);
    EXPECT_EQ(placed.mFootprints[0].mStoreys, 1);
    EXPECT_EQ(placed.mFootprints[1].mPart, BuildingPart::Shed);
    EXPECT_EQ(placed.mFootprints[1].mStoreys, 1);
    EXPECT_EQ(placed.mFootprints[2].mPart, BuildingPart::MainBuilding);
    EXPECT_EQ(placed.mFootprints[2].mStoreys, 4);
    // They touch the Main Building, which they belong to.
    EXPECT_EQ(placed.mFootprints[0].mMainBuilding, 2U);
    EXPECT_EQ(placed.mFootprints[1].mMainBuilding, 2U);
}

TEST(Placement, GivesABuildingToTheMainBuildingItTouchesRatherThanTheNearest) {
    // Main Building A, 12 x 30 m at the west, has its centroid nearer the wing than B, 24 x 3 m at
    // the east, which the wing touches.
    const std::optional<RuleFile> file =
        WithPlacement("Lot = \"across { 12: West | 4: Green | rest: East }\"\n"
                      "West = \"back { 30: Front | rest: Green }\"\n"
                      "East = \"back { 3: Front | rest: Behind }\"\n"
                      "Behind = \"across { 4 x 20: SideWing | rest: Green }\"");
    ASSERT_TRUE(file.has_value());
    const Layout layout = MakeLots({.mDistrictKind = "test", .mWidthM = 40});
    const LotPlacement placed = Place(layout, 0, *file, Settings());
    ASSERT_EQ(placed.mFootprints.size(), 3U);
    EXPECT_EQ(placed.mFootprints[0].mOutline, RectangleM(0, 0, 12, 30));
    EXPECT_EQ(placed.mFootprints[1].mOutline, RectangleM(16, 0, 40, 3));
    EXPECT_EQ(placed.mFootprints[2].mOutline, RectangleM(16, 3, 20, 23));
    EXPECT_EQ(placed.mFootprints[2].mMainBuilding, 1U);
}

TEST(Placement, GivesABuildingThatTouchesNoMainBuildingToTheNearest) {
    const std::optional<RuleFile> file =
        WithPlacement("Lot = \"across { 10: West | 20: Green | rest: East }\"\n"
                      "West = \"back { 10: Front | 5: Green | 5: Garage | rest: Green }\"\n"
                      "East = \"back { 10: Front | rest: Green }\"");
    ASSERT_TRUE(file.has_value());
    const Layout layout = MakeLots({.mDistrictKind = "test", .mWidthM = 40});
    const LotPlacement placed = Place(layout, 0, *file, Settings());
    ASSERT_EQ(placed.mFootprints.size(), 3U);
    EXPECT_EQ(placed.mFootprints[1].mPart, BuildingPart::Garage);
    EXPECT_EQ(placed.mFootprints[1].mMainBuilding, 0U);
}

TEST(Placement, JoinsTheOpenLandOfOneKindAndKeepsItsPiecesApart) {
    const std::optional<RuleFile> file =
        WithPlacement("Lot = \"back { 5: Green | 5: Green | 10: Front | rest: Courtyard }\"");
    ASSERT_TRUE(file.has_value());
    const Layout layout = MakeLots({.mDistrictKind = "test"});
    const LotPlacement placed = Place(layout, 0, *file, Settings());
    const std::vector<OpenLand> green = OfKind(placed, OpenLandKind::Green);
    ASSERT_EQ(green.size(), 1U);
    EXPECT_EQ(green[0].mArea, Rings{RectangleM(0, 0, 18, 10)});
    EXPECT_DOUBLE_EQ(AreaSquareM(OfKind(placed, OpenLandKind::Courtyard)[0].mArea), 18.0 * 20.0);

    const std::optional<RuleFile> apart =
        WithPlacement("Lot = \"back { 5: Green | 10: Front | rest: Green }\"");
    ASSERT_TRUE(apart.has_value());
    EXPECT_EQ(OfKind(Place(layout, 0, *apart, Settings()), OpenLandKind::Green).size(), 2U);
}

TEST(Placement, LeavesOutABuildingUnder2MetresAndGreensItsLand) {
    const std::optional<RuleFile> file =
        WithPlacement("Lot = \"back { 1.5: Front | 2: Front | rest: Green }\"");
    ASSERT_TRUE(file.has_value());
    const Layout layout = MakeLots({.mDistrictKind = "test"});
    const LotPlacement placed = Place(layout, 0, *file, Settings());
    ASSERT_EQ(placed.mFootprints.size(), 1U);
    EXPECT_EQ(placed.mFootprints[0].mOutline, RectangleM(0, 1.5, 18, 3.5));
    EXPECT_EQ(OfKind(placed, OpenLandKind::Green).size(), 2U);
}

TEST(Placement, PutsARectanglePartAtTheFrontOfAnAcrossCut) {
    const std::optional<RuleFile> file =
        WithPlacement("Lot = \"across { 2: Green | 10 x 12: Front | rest: Green }\"");
    ASSERT_TRUE(file.has_value());
    const Layout layout = MakeLots({.mDistrictKind = "test"});
    const LotPlacement placed = Place(layout, 0, *file, Settings());
    ASSERT_EQ(placed.mFootprints.size(), 1U);
    EXPECT_EQ(placed.mFootprints[0].mOutline, RectangleM(2, 0, 12, 12));
    const std::vector<OpenLand> green = OfKind(placed, OpenLandKind::Green);
    ASSERT_EQ(green.size(), 1U);
    EXPECT_DOUBLE_EQ(AreaSquareM(green[0].mArea), (18.0 * 40.0) - (10.0 * 12.0));
}

TEST(Placement, StartsACutFromTheSideAChoiceGives) {
    const std::optional<RuleFile> file =
        WithPlacement("Lot = \"across from side { 6: Front | rest: Green }\"",
                      "side = { per = \"lot\", from = \"50%: left | 50%: right\" }");
    ASSERT_TRUE(file.has_value());
    const Layout layout = MakeLots({.mDistrictKind = "test"});
    std::size_t left = 0;
    std::size_t right = 0;
    for (std::uint64_t seed = 0; seed < 40; ++seed) {
        const LotPlacement placed = Place(layout, 0, *file, Settings(seed));
        ASSERT_EQ(placed.mFootprints.size(), 1U);
        const Ring& outline = placed.mFootprints[0].mOutline;
        left += outline == RectangleM(0, 0, 6, 40) ? 1U : 0U;
        right += outline == RectangleM(12, 0, 18, 40) ? 1U : 0U;
    }
    EXPECT_EQ(left + right, 40U);
    EXPECT_GT(left, 5U);
    EXPECT_GT(right, 5U);
}

TEST(Placement, DoesNotFitACutFromThePairedSideOnALotWithoutAPartner) {
    const std::optional<RuleFile> file =
        WithPlacement("Lot = [{ do = \"across from paired_side { 6: Front | rest: Green }\" }, { "
                      "do = \"Green\" }]");
    ASSERT_TRUE(file.has_value());
    const Layout layout = MakeLots({.mDistrictKind = "test", .mCount = 1});
    const LotPlacement placed = Place(layout, 0, *file, Settings());
    EXPECT_TRUE(placed.mFootprints.empty());
}

TEST(Placement, DrawsAWallThroughTheMiddleOfItsPieceWithAGate) {
    const std::optional<RuleFile> file =
        WithPlacement("Lot = \"back { 0.4: Wall | rest: Courtyard }\"");
    ASSERT_TRUE(file.has_value());
    const Layout layout = MakeLots({.mDistrictKind = "test"});
    const LotPlacement placed = Place(layout, 0, *file, Settings());
    ASSERT_EQ(placed.mWalls.size(), 2U);
    EXPECT_EQ(placed.mWalls[0].mLine, (std::vector{AtM(0, 0.2), AtM(7.5, 0.2)}));
    EXPECT_EQ(placed.mWalls[1].mLine, (std::vector{AtM(10.5, 0.2), AtM(18, 0.2)}));
}

TEST(Placement, CutsFromTheStreetWhicheverSideOfTheLotItIsOn) {
    const std::optional<RuleFile> file =
        WithPlacement("Lot = \"back { 10: Front | rest: Behind }\"\n"
                      "Behind = \"across { 5: Green | rest: Courtyard }\"");
    ASSERT_TRUE(file.has_value());
    Layout layout = MakeLots({.mDistrictKind = "test", .mCount = 1});
    // The street runs along the north of the Lot instead, so `back` runs south and `across` west.
    for (GridPoint& point : layout.mStreets[0].mCentreLine) {
        point.mNorth = MetresToGu(48.0);
    }
    // The Block holds room for another Lot east of this one, so that this one isn't the whole
    // Block, which measures from its longest side.
    layout.mBlocks[0].mArea = {RectangleM(0, 0, 36, 40)};
    const LotPlacement placed = Place(layout, 0, *file, Settings());
    ASSERT_EQ(placed.mFootprints.size(), 1U);
    EXPECT_EQ(placed.mFootprints[0].mOutline, RectangleM(0, 30, 18, 40));
    const std::vector<OpenLand> green = OfKind(placed, OpenLandKind::Green);
    ASSERT_EQ(green.size(), 1U);
    EXPECT_EQ(green[0].mArea, Rings{RectangleM(13, 0, 18, 30)});
}

TEST(Placement, AsksTheFactsOfTheLot) {
    const std::optional<RuleFile> file = WithPlacement(
        "Lot = [{ when = \"lot.width is 18 and lot.depth is 40 and lot.area is 720 and "
        "street.width is 16 and not street.main and block.area is 1440 and block.depth is 36 and "
        "side.number is 0 and not lot.corner and lot.amenity is none and not block.park and "
        "centre.distance is 100\", do = \"Front\" }, { do = \"Green\" }]");
    ASSERT_TRUE(file.has_value());
    const Layout layout = MakeLots({.mDistrictKind = "test"});
    PlacementSettings settings = Settings();
    // The Block is 36 x 40 m, so its depth is 36 m at right angles to its longest side, 40 m. The
    // Lot's centroid is (9, 20).
    settings.mCentre = AtM(9, 120);
    EXPECT_EQ(Place(layout, 0, *file, settings).mFootprints.size(), 1U);
}

TEST(Placement, AddsWhatItMadeWithTheMainBuildingsOfTheLayout) {
    const std::optional<RuleFile> file = PackedTenements();
    ASSERT_TRUE(file.has_value());
    Layout layout = MakeLots({});
    const LotPlacement first = Place(layout, 0, *file, Settings());
    AddLotPlacement(layout, first);
    const LotPlacement second = Place(layout, 1, *file, Settings());
    AddLotPlacement(layout, second);
    ASSERT_EQ(layout.mFootprints.size(), 6U);
    EXPECT_EQ(layout.mFootprints[4].mMainBuilding, 3U);
    EXPECT_EQ(layout.mFootprints[4].mLot, 1U);
    EXPECT_TRUE(CheckLayout(layout).empty());
}

TEST(Placement, LeavesALotWithNoEdgeAtAStreetGreen) {
    const std::optional<RuleFile> file = WithPlacement("Lot = \"Front\"");
    ASSERT_TRUE(file.has_value());
    Layout layout = MakeLots({.mDistrictKind = "test"});
    // The street moves 100 m south, out of reach of every edge. Such a Layout fails CheckLayout,
    // so the result isn't added to it.
    for (GridPoint& point : layout.mStreets[0].mCentreLine) {
        point.mNorth -= MetresToGu(100.0);
    }
    const Result<LotPlacement> result = PlaceLot(layout, 0, *file, Settings());
    ASSERT_TRUE(result.has_value());
    const LotPlacement& placed = result.value();
    EXPECT_TRUE(placed.mFootprints.empty());
    ASSERT_EQ(placed.mOpenLand.size(), 1U);
    EXPECT_EQ(placed.mOpenLand[0].mKind, OpenLandKind::Green);
    EXPECT_EQ(placed.mOpenLand[0].mArea, layout.mLots[0].mArea);
}

TEST(Placement, LeavesALotGreenWhenItsDistrictKindHasNoRuleLot) {
    const std::optional<RuleFile> file = WithPlacement("Row = \"Front\"");
    ASSERT_TRUE(file.has_value());
    const Layout layout = MakeLots({.mDistrictKind = "test"});
    const LotPlacement placed = Place(layout, 0, *file, Settings());
    EXPECT_TRUE(placed.mFootprints.empty());
    ASSERT_EQ(placed.mOpenLand.size(), 1U);
    EXPECT_EQ(placed.mOpenLand[0].mKind, OpenLandKind::Green);
    EXPECT_EQ(placed.mOpenLand[0].mArea, layout.mLots[0].mArea);
}

// The width of the one Front that `across { width: Front | rest: Green }` makes on Lot 0, which
// keeps `kept` as the result of `width`.
double WidthOfFrontKeeping(double keptM, std::uint64_t seed) {
    const std::optional<RuleFile> file =
        WithPlacement("Lot = \"across { width: Front | rest: Green }\"",
                      "width = { per = \"lot\", from = \"50%: 4 | 50%: 6\" }");
    if (!file.has_value()) {
        return 0.0;
    }
    Layout layout = MakeLots({.mDistrictKind = "test"});
    layout.mLots[0].mKeptChoices = {KeptChoice{.mChoice = "width", .mResult = keptM}};
    const LotPlacement placed = Place(layout, 0, *file, Settings(seed));
    EXPECT_EQ(placed.mFootprints.size(), 1U);
    return placed.mFootprints.empty() ? 0.0 : WidthM(placed.mFootprints[0].mOutline);
}

TEST(Placement, RollsAKeptResultAgainThatTheChoiceCannotHave) {
    std::size_t fours = 0;
    std::size_t sixes = 0;
    for (std::uint64_t seed = 0; seed < 50; ++seed) {
        EXPECT_EQ(WidthOfFrontKeeping(6.0, seed), 6.0);
        const double rolledM = WidthOfFrontKeeping(5.0, seed);
        fours += rolledM == 4.0 ? 1U : 0U;
        sixes += rolledM == 6.0 ? 1U : 0U;
    }
    // 5 m isn't a result of `width`, so it is rolled again, and gives either.
    EXPECT_EQ(fours + sixes, 50U);
    EXPECT_GT(fours, 10U);
    EXPECT_GT(sixes, 10U);
}

// The Fronts that `Lot = "Front"` makes on Lot 0, 18 m wide, whose back is a zigzag between 38 and
// 40 m deep with `backCorners` corners, so that the Front, which takes the Lot's shape, has two
// corners more.
std::size_t FrontsOnZigzagLot(std::int64_t backCorners) {
    const std::optional<RuleFile> file = WithPlacement("Lot = \"Front\"");
    if (!file.has_value()) {
        return 0;
    }
    Layout layout = MakeLots({.mDistrictKind = "test"});
    Ring outline{AtM(0, 0), AtM(18, 0)};
    for (std::int64_t corner = 0; corner < backCorners; ++corner) {
        const double eastM =
            18.0 - (18.0 * static_cast<double>(corner) / static_cast<double>(backCorners - 1));
        outline.push_back(AtM(eastM, corner % 2 == 0 ? 40.0 : 38.0));
    }
    Rings area{outline};
    MakeCanonical(area);
    layout.mLots[0].mArea = area;
    return Place(layout, 0, *file, Settings()).mFootprints.size();
}

TEST(Placement, LeavesOutABuildingWithMoreThan12Corners) {
    EXPECT_EQ(FrontsOnZigzagLot(10), 1U);
    EXPECT_EQ(FrontsOnZigzagLot(11), 0U);
}

// The land of `placement`, buildings and open land together, in square metres.
double LandSquareM(const LotPlacement& placement) {
    double areaSquareM = 0.0;
    for (const Footprint& footprint : placement.mFootprints) {
        areaSquareM += AreaSquareM({footprint.mOutline});
    }
    for (const OpenLand& land : placement.mOpenLand) {
        areaSquareM += AreaSquareM(land.mArea);
    }
    return areaSquareM;
}

TEST(Placement, PlacesALotAlongASlantedStreetLikeOneAlongTheGrid) {
    // Rounding to the grid leaves the corners of a turned Lot up to a grid unit beside a rectangle.
    struct Case {
        std::string_view mFile;
        std::string mDistrictKind;
        std::int64_t mWidthM = 0;
        std::int64_t mDepthM = 0;
    };
    const std::vector<Case> cases{{"gruenderzeit.toml", "tenements", 18, 40},
                                  {"gruenderzeit.toml", "rows", 8, 35},
                                  {"gruenderzeit.toml", "villas", 20, 45},
                                  {"pre_industrial.toml", "village", 32, 62},
                                  {"pre_industrial.toml", "village", 16, 34},
                                  {"pre_industrial.toml", "grown_town", 14, 32},
                                  {"pre_industrial.toml", "planned_town", 9, 32},
                                  {"contemporary.toml", "village_edge", 18, 28},
                                  {"contemporary.toml", "village_edge", 27, 28},
                                  {"contemporary.toml", "village_edge", 12, 28},
                                  {"example.toml", "tenements", 18, 60},
                                  {"example.toml", "rows", 8, 35}};
    // Pythagorean triples: how far east points east and north, and the length of that.
    constexpr std::array<std::array<double, 3>, 5> kTurns{{{3.0, 4.0, 5.0},
                                                           {-5.0, 12.0, 13.0},
                                                           {20.0, -21.0, 29.0},
                                                           {99.0, 20.0, 101.0},
                                                           {-8.0, -15.0, 17.0}}};
    std::size_t footprints = 0;
    for (const Case& each : cases) {
        const std::optional<RuleFile> file = Read(ReadTestRules(each.mFile));
        ASSERT_TRUE(file.has_value());
        const Layout straight = MakeLots({.mDistrictKind = each.mDistrictKind,
                                          .mCount = 2,
                                          .mWidthM = each.mWidthM,
                                          .mDepthM = each.mDepthM});
        for (const auto& [east, north, length] : kTurns) {
            SCOPED_TRACE(each.mDistrictKind + " turned to " + std::to_string(east) + ", " +
                         std::to_string(north));
            const Layout turned = Turned(straight, east, north, length);
            for (std::uint64_t seed = 0; seed < 12; ++seed) {
                PlacementSettings settings = Settings(seed);
                settings.mCentre = AtM(0, 0);
                for (std::uint32_t lot = 0; lot < 2; ++lot) {
                    const LotPlacement expected = Place(straight, lot, *file, settings);
                    const LotPlacement placed = Place(turned, lot, *file, settings);
                    ASSERT_EQ(placed.mFootprints.size(), expected.mFootprints.size());
                    for (std::size_t i = 0; i < placed.mFootprints.size(); ++i) {
                        EXPECT_EQ(placed.mFootprints[i].mPart, expected.mFootprints[i].mPart);
                        EXPECT_EQ(placed.mFootprints[i].mMainBuilding,
                                  expected.mFootprints[i].mMainBuilding);
                        EXPECT_NEAR(AreaSquareM({placed.mFootprints[i].mOutline}),
                                    AreaSquareM({expected.mFootprints[i].mOutline}), 0.1);
                    }
                    EXPECT_EQ(placed.mOpenLand.size(), expected.mOpenLand.size());
                    EXPECT_EQ(placed.mWalls.size(), expected.mWalls.size());
                    EXPECT_NEAR(LandSquareM(placed), LandSquareM(expected), 0.3);
                    footprints += placed.mFootprints.size();
                }
            }
        }
    }
    EXPECT_GT(footprints, 1440U);
}

TEST(Placement, MeasuresTheDepthOfALotWithALeaningSide) {
    Layout layout = MakeLots({.mDistrictKind = "test", .mCount = 1});
    // The east side leans inwards by 2 m, so the Lot has no depth at its south-east corner. At its
    // other corners it is 40 m deep in the west and 30 m in the east.
    layout.mLots[0].mArea = {{AtM(0, 0), AtM(18, 0), AtM(16, 30), AtM(0, 40)}};
    const std::optional<RuleFile> file =
        WithPlacement("Lot = [{ when = \"lot.depth is 30\", do = \"Front\" "
                      "}, { do = \"Green\" }]");
    ASSERT_TRUE(file.has_value());
    EXPECT_EQ(Place(layout, 0, *file, Settings()).mFootprints.size(), 1U);
}

TEST(Placement, CutsASlantedLotBackToItsDeepestPointWhileLotDepthIsItsSmallestDepth) {
    // A Lot 8 m wide, 9 m deep at its west side and 17 m at its east side. `lot.depth` says 9 m,
    // but a front row of 11 m fits, cut to the Lot.
    const std::optional<RuleFile> file = WithPlacement(
        "Lot = [ { when = \"lot.depth > 9.01 or lot.depth < 8.99\", do = \"Green\" }, "
        "{ do = \"back { 11: Front | rest: Courtyard }\" } ]");
    ASSERT_TRUE(file.has_value());
    Layout layout = MakeLots({.mDistrictKind = "test", .mWidthM = 8, .mDepthM = 17});
    layout.mLots[0].mArea = {{AtM(0, 0), AtM(8, 0), AtM(8, 17), AtM(0, 9)}};
    const LotPlacement placed = Place(layout, 0, *file, Settings());
    ASSERT_EQ(placed.mFootprints.size(), 1U);
    EXPECT_EQ(placed.mFootprints[0].mOutline,
              (Ring{AtM(0, 0), AtM(8, 0), AtM(8, 11), AtM(2, 11), AtM(0, 9)}));
    const std::vector<OpenLand> courtyards = OfKind(placed, OpenLandKind::Courtyard);
    ASSERT_EQ(courtyards.size(), 1U);
    // The triangle behind the row, up to rounding along its slanted side.
    EXPECT_NEAR(AreaSquareM(courtyards[0].mArea), 18.0, 0.05);
}

TEST(Placement, KeepsNeighboursApartThatBothReachOverTheirSideByRounding) {
    // The side that the two Lots share leans by 5 grid units over its 20 m, as rounding makes the
    // sides of slanted Lots lean. Each building is a rectangle that starts at its Lot's outermost
    // point there: the west one would reach 5 units over the side at its back, and the east one at
    // its front, so that they would overlap by 5 units all along.
    const std::optional<RuleFile> file =
        WithPlacement("Lot = \"across from paired_side { rest: Front | 2: Green }\"");
    ASSERT_TRUE(file.has_value());
    Layout layout = MakeLots({.mDistrictKind = "test", .mWidthM = 8, .mDepthM = 20});
    const GridPoint back{.mEast = MetresToGu(8.0) - 5, .mNorth = MetresToGu(20.0)};
    layout.mLots[0].mArea = {{AtM(0, 0), AtM(8, 0), back, AtM(0, 20)}};
    layout.mLots[1].mArea = {{AtM(8, 0), AtM(16, 0), AtM(16, 20), back}};
    for (const std::uint32_t lot : {0U, 1U}) {
        AddLotPlacement(layout, Place(layout, lot, *file, Settings()));
    }
    for (const LayoutMistake& mistake : CheckLayout(layout)) {
        ADD_FAILURE() << Describe(mistake);
    }
    ASSERT_EQ(layout.mFootprints.size(), 2U);
    for (const Footprint& footprint : layout.mFootprints) {
        // Pulled back by no more than those few grid units, not made smaller by a tenth.
        EXPECT_NEAR(WidthM(footprint.mOutline), 6.0, GuToMetres(5));
        EXPECT_NEAR(DepthM(footprint.mOutline), 20.0, GuToMetres(5));
    }
}

TEST(Placement, KeepsTheSideWingsOfAPairApartAlongASlantedSide) {
    // Each wing is a rectangle in the frame of its own Lot. Rounding turns the two frames a little
    // against the side that the Lots share, so both wings may reach over it at the same place.
    struct Case {
        std::string_view mWhy;
        std::string_view mLot;
        double mWingM = 0.0;
        double mWingDepthM = 0.0;
        Ring mFirst;
        Ring mSecond;
    };
    const std::vector<Case> cases{
        // Each reaches over the side by about 2 grid units all along, which CheckLayout takes for
        // rounding in one building, but not in two.
        {"both reach over it a little",
         "back { 15.5: Green | 8: Wing | rest: Green }",
         3.8,
         8.0,
         {{26846, 14047}, {20480, 20480}, {-5611, -5335}, {-5151, -5813}, {654, -11866}},
         {{20480, 20480}, {14115, 26914}, {-11874, 1200}, {-11411, 719}, {-5609, -5334}}},
        // The first reaches 4 grid units over the side at the street and none at its back. Clipper2
        // loses that wedge from what lies outside the Lot.
        {"one reaches over it in a wedge",
         "back { rest: Wing }",
         4.0,
         20.0,
         {{-4238, 4448}, {0, 0}, {14830, 14124}, {10593, 18573}},
         {{0, 0}, {4238, -4451}, {19068, 9675}, {14830, 14124}}}};
    for (const Case& each : cases) {
        SCOPED_TRACE(each.mWhy);
        const std::optional<RuleFile> file = WithPlacement(
            "Lot = \"" + std::string(each.mLot) + "\"\nWing = \"across from paired_side { " +
            std::to_string(each.mWingM) + ": SideWing | rest: Green }\"");
        ASSERT_TRUE(file.has_value());
        Layout layout = SlantedPair(each.mFirst, each.mSecond);
        for (const std::uint32_t lot : {0U, 1U}) {
            AddLotPlacement(layout, Place(layout, lot, *file, Settings()));
        }
        for (const LayoutMistake& mistake : CheckLayout(layout)) {
            ADD_FAILURE() << Describe(mistake);
        }
        ASSERT_EQ(layout.mFootprints.size(), 2U);
        for (const Footprint& footprint : layout.mFootprints) {
            EXPECT_EQ(footprint.mPart, BuildingPart::SideWing);
            // Pulled back by a few grid units, not made smaller by a tenth.
            EXPECT_NEAR(AreaSquareM({footprint.mOutline}), each.mWingM * each.mWingDepthM, 0.15);
        }
    }
}

TEST(Placement, PullsARectangleBackThatReachesMoreThanHalfAGridUnitBeyondItsLot) {
    const std::optional<RuleFile> file =
        WithPlacement("Lot = \"across from right { rest: Front | 2: Green }\"");
    ASSERT_TRUE(file.has_value());
    // How far the building's east side lies from its Lot's, in grid units, when the Lot's side
    // leans in by `leanGu` towards the back.
    const auto pulledGu = [&](std::int64_t leanGu) -> std::int64_t {
        Layout layout = MakeLots({.mDistrictKind = "test", .mWidthM = 8, .mDepthM = 20});
        const GridPoint back{.mEast = MetresToGu(8.0) - leanGu, .mNorth = MetresToGu(20.0)};
        layout.mLots[0].mArea = {{AtM(0, 0), AtM(8, 0), back, AtM(0, 20)}};
        const LotPlacement placed = Place(layout, 0, *file, Settings());
        if (placed.mFootprints.size() != 1) {
            return -1;
        }
        const Ring& outline = placed.mFootprints[0].mOutline;
        return MetresToGu(8.0) - std::ranges::max(outline, {}, &GridPoint::mEast).mEast;
    };
    EXPECT_EQ(pulledGu(0), 0);
    // Pulled back until half a grid unit is left, which rounding to the grid makes a whole one.
    EXPECT_EQ(pulledGu(1), 0);
    EXPECT_EQ(pulledGu(2), 1);
    EXPECT_EQ(pulledGu(3), 2);
    EXPECT_EQ(pulledGu(4), 3);
}

TEST(Placement, FitsACutThatIsTooLongByNoMoreThanRounding) {
    const Layout layout = MakeLots({.mDistrictKind = "test"});
    const auto fronts = [&](std::string_view placement) {
        const std::optional<RuleFile> file = WithPlacement(placement);
        return file.has_value() ? Place(layout, 0, *file, Settings()).mFootprints
                                : std::vector<Footprint>{};
    };
    // The Lot is 18 m wide. 2 grid units are 1.95 mm.
    const std::vector<Footprint> fits = fronts("Lot = \"across { 9: Green | 9.0019: Front }\"");
    ASSERT_EQ(fits.size(), 1U);
    EXPECT_EQ(fits[0].mOutline, RectangleM(9, 0, 18, 40));
    EXPECT_TRUE(fronts("Lot = \"across { 9: Green | 9.0021: Front }\"").empty());
    EXPECT_EQ(fronts("Lot = \"across { 9 x 40.0019: Front }\"").size(), 1U);
    EXPECT_TRUE(fronts("Lot = \"across { 9 x 40.0021: Front }\"").empty());
}

TEST(Placement, GivesTheLastPartAStripThatIsNoMoreThanRounding) {
    const Layout layout = MakeLots({.mDistrictKind = "test"});
    const std::optional<RuleFile> file = WithPlacement("Lot = \"back { 39.9981: Front }\"");
    const std::optional<RuleFile> wider = WithPlacement("Lot = \"back { 39.99: Front }\"");
    ASSERT_TRUE(file.has_value() && wider.has_value());
    const LotPlacement whole = Place(layout, 0, *file, Settings());
    ASSERT_EQ(whole.mFootprints.size(), 1U);
    EXPECT_EQ(whole.mFootprints[0].mOutline, RectangleM(0, 0, 18, 40));
    EXPECT_TRUE(whole.mOpenLand.empty());
    EXPECT_EQ(Place(layout, 0, *wider, Settings()).mOpenLand.size(), 1U);
}

TEST(Placement, GreensTheWholePartOfARectangleWithoutASecondSize) {
    const std::optional<RuleFile> file =
        WithPlacement("Lot = \"across { 6 x 0: Front | rest: Courtyard }\"");
    ASSERT_TRUE(file.has_value());
    const LotPlacement placed = Place(MakeLots({.mDistrictKind = "test"}), 0, *file, Settings());
    EXPECT_TRUE(placed.mFootprints.empty());
    ASSERT_EQ(placed.mOpenLand.size(), 2U);
    EXPECT_EQ(placed.mOpenLand[0].mArea, Rings{RectangleM(0, 0, 6, 40)});
}

TEST(Placement, KeepsTheRingsOfOpenLandSimpleWhereTwoBuildingsTouchAtACorner) {
    // Green all round two Fronts that touch at a corner in the middle of the Lot.
    const std::optional<RuleFile> file =
        WithPlacement("Lot = \"back { 5: Green | 10: West | 10: East | rest: Green }\"\n"
                      "West = \"across { 4: Green | 5: Front | rest: Green }\"\n"
                      "East = \"across { 9: Green | 5: Front | rest: Green }\"");
    ASSERT_TRUE(file.has_value());
    const Layout straight = MakeLots({.mDistrictKind = "test"});
    // Place checks the rings.
    for (const Layout& layout : {straight, Turned(straight, 3.0, 4.0, 5.0)}) {
        const LotPlacement placed = Place(layout, 0, *file, Settings());
        EXPECT_EQ(placed.mFootprints.size(), 2U);
        EXPECT_NEAR(LandSquareM(placed), 720.0, 0.1);
    }
}

} // namespace

namespace {

// `layout` from MakeLots with a second street along the west side of Lot 0, which meets the first
// at the south-west, so that Lot 0 is a corner Lot.
Layout WithWestStreet(Layout layout) {
    Street& south = layout.mStreets[0];
    const GridPoint corner{.mEast = -south.mHalfWidthGu, .mNorth = south.mCentreLine[0].mNorth};
    south.mCentreLine[0] = corner;
    layout.mStreets.push_back(Street{.mCentreLine = {corner, AtM(-8.0, 100.0)},
                                     .mHalfWidthGu = south.mHalfWidthGu,
                                     .mIsMainStreet = false});
    return layout;
}

// Whether `outline` lies on Lot `lot` of `layout`, up to no more than rounding.
bool LiesOnLot(const Ring& outline, const Layout& layout, std::uint32_t lot) {
    const std::optional<Rings> outside =
        Boolean(BooleanOperation::Difference, Rings{outline}, layout.mLots[lot].mArea);
    return outside.has_value() && AreaSquareM(*outside) < 0.001;
}

} // namespace

TEST(Placement, GivesATenementCornerLotAnLShapedFrontFromBothStreetsAndNoWing) {
    const std::optional<RuleFile> file = Read(ReadTestRules("gruenderzeit.toml"));
    ASSERT_TRUE(file.has_value());
    const Layout layout = WithWestStreet(MakeLots({}));
    Rings front{{AtM(0, 0), AtM(18, 0), AtM(18, 12.5), AtM(12.5, 12.5), AtM(12.5, 40), AtM(0, 40)}};
    MakeCanonical(front);
    for (std::uint64_t seed = 0; seed < 20; ++seed) {
        const LotPlacement placed = Place(layout, 0, *file, Settings(seed));
        ASSERT_EQ(placed.mFootprints.size(), 1U) << seed;
        EXPECT_EQ(placed.mFootprints[0].mPart, BuildingPart::MainBuilding);
        EXPECT_EQ(placed.mFootprints[0].mOutline, front.front());
        const std::vector<OpenLand> courtyards = OfKind(placed, OpenLandKind::Courtyard);
        ASSERT_EQ(courtyards.size(), 1U);
        EXPECT_EQ(courtyards[0].mArea, Rings{RectangleM(12.5, 12.5, 18, 40)});
    }
    // Lot 1 has one street and keeps its wing.
    EXPECT_FALSE(
        OfPart(Place(layout, 1, *PackedTenements(), Settings()), BuildingPart::SideWing).empty());
}

TEST(Placement, PutsTheHouseOfAFarmOnAWedgeShapedLotCompletelyOnIt) {
    const std::optional<RuleFile> file = Read(ReadTestRules("pre_industrial.toml"));
    ASSERT_TRUE(file.has_value());
    Layout layout = MakeLots({.mDistrictKind = "village",
                              .mCount = 1,
                              .mWidthM = 32,
                              .mDepthM = 62,
                              .mPartners = false,
                              .mMainStreet = true});
    // Its sides lean inwards by 6 m over its depth.
    layout.mLots[0].mArea = {{AtM(0, 0), AtM(32, 0), AtM(26, 62), AtM(6, 62)}};
    layout.mLots[0].mKeptChoices = {KeptChoice{.mChoice = "use", .mResult = std::string("farm")}};
    std::size_t houses = 0;
    std::size_t smaller = 0;
    for (std::uint64_t seed = 0; seed < 40; ++seed) {
        const LotPlacement placed = Place(layout, 0, *file, Settings(seed));
        const std::vector<Footprint> mains = OfPart(placed, BuildingPart::MainBuilding);
        ASSERT_EQ(mains.size(), 1U) << seed;
        EXPECT_TRUE(LiesOnLot(mains[0].mOutline, layout, 0)) << seed;
        for (const Footprint& footprint : placed.mFootprints) {
            EXPECT_TRUE(LiesOnLot(footprint.mOutline, layout, 0)) << seed;
        }
        ++houses;
        // A house at its full size, 8.5 x 17 m, would reach over the leaning side.
        smaller += AreaSquareM({mains[0].mOutline}) < (8.5 * 17.0) - 0.01 ? 1U : 0U;
    }
    EXPECT_EQ(houses, 40U);
    EXPECT_EQ(smaller, 40U);
}

namespace {

// `text` with every `from` replaced by `to`.
std::string ReplacedEverywhere(std::string text, std::string_view from, std::string_view to) {
    for (std::size_t at = text.find(from); at != std::string::npos;
         at = text.find(from, at + to.size())) {
        text.replace(at, from.size(), to);
    }
    return text;
}

// How many buildings a corner Lot gets, and how many of them are longer than 12 m along either
// street.
struct CornerBuildings {
    std::size_t mBuildings = 0;
    std::size_t mLonger = 0;
};

// The buildings of Lot 0 of two corner Lots 14 x 32 m of District Kind `kind`, counted over 40
// seeds.
CornerBuildings CountCornerBuildings(const RuleFile& file, const std::string& kind) {
    const Layout layout = WithWestStreet(MakeLots(
        {.mDistrictKind = kind, .mCount = 2, .mWidthM = 14, .mDepthM = 32, .mPartners = false}));
    CornerBuildings counted;
    for (std::uint64_t seed = 0; seed < 40; ++seed) {
        for (const Footprint& footprint : Place(layout, 0, file, Settings(seed)).mFootprints) {
            ++counted.mBuildings;
            counted.mLonger +=
                WidthM(footprint.mOutline) > 12.001 || DepthM(footprint.mOutline) > 12.001 ? 1U
                                                                                           : 0U;
        }
    }
    return counted;
}

} // namespace

TEST(Placement, CutsBackABuildingOnACornerLotOfAnOldTownCentreTo12MetresAlongEachStreet) {
    const std::optional<RuleFile> file = Read(ReadTestRules("pre_industrial.toml"));
    ASSERT_TRUE(file.has_value());
    // planned_town takes the market square over from grown_town.
    for (const std::string kind : {"grown_town", "planned_town"}) {
        SCOPED_TRACE(kind);
        const CornerBuildings counted = CountCornerBuildings(*file, kind);
        EXPECT_GE(counted.mBuildings, 40U);
        EXPECT_EQ(counted.mLonger, 0U);
    }
}

TEST(Placement, CutsBackCornerBuildingsInAnyDistrictKindWithAMarketSquareWhateverItsNameAndEra) {
    const std::string text = ReplacedEverywhere(
        Changed("pre_industrial.toml", "era = \"Pre-industrial\"", "era = \"Industrial\""),
        "grown_town", "market_town");
    const std::optional<RuleFile> file = Read(text);
    ASSERT_TRUE(file.has_value());
    ASSERT_EQ(file->mEra, "Industrial");
    const CornerBuildings counted = CountCornerBuildings(*file, "market_town");
    EXPECT_GE(counted.mBuildings, 40U);
    EXPECT_EQ(counted.mLonger, 0U);
}

TEST(Placement, LeavesCornerBuildingsWholeInAGrownTownWithoutAMarketSquare) {
    const std::optional<RuleFile> file =
        Read(Changed("pre_industrial.toml",
                     "market_square = { at_most = 1, where = \"centre\", area = 1400 }", ""));
    ASSERT_TRUE(file.has_value());
    for (const std::string kind : {"grown_town", "planned_town"}) {
        SCOPED_TRACE(kind);
        const CornerBuildings counted = CountCornerBuildings(*file, kind);
        EXPECT_GE(counted.mLonger, 40U);
    }
}

namespace {

// A Lot 18 m wide and 11.5 m deep with a notch `notchM` deep in its front from east 2 to 12, so
// that it is at the street only west and east of the notch.
Layout NotchedLot(double notchM) {
    Layout layout = MakeLots({.mDistrictKind = "test", .mCount = 1, .mDepthM = 12});
    layout.mLots[0].mArea = {{AtM(0, 0), AtM(2, 0), AtM(2, notchM), AtM(12, notchM), AtM(12, 0),
                              AtM(18, 0), AtM(18, 11.5), AtM(0, 11.5)}};
    return layout;
}

} // namespace

TEST(Placement, PlacesARectangleThatOnlyFitsAt80PercentAnd3MetresFurtherBackSo) {
    // 10 x 10 m from east 2 to 12 meets the notch 3 m deep, which 1.5 m back still does, and 3 m
    // back reaches beyond the Lot's back at 90 % of its size, but not at 80 %.
    const std::optional<RuleFile> file =
        WithPlacement("Lot = \"across { 2: Green | 10 x 10: Front | rest: Green }\"");
    ASSERT_TRUE(file.has_value());
    const Layout layout = NotchedLot(3.0);
    const LotPlacement placed = Place(layout, 0, *file, Settings());
    ASSERT_EQ(placed.mFootprints.size(), 1U);
    EXPECT_EQ(placed.mFootprints[0].mOutline, RectangleM(3, 3, 11, 11));
    // Its land that the building leaves stays open, and no open land lies under it.
    EXPECT_NEAR(LandSquareM(placed), AreaSquareM(layout.mLots[0].mArea), 0.01);
}

TEST(Placement, KeepsTheLandOfABuildingOpenWhenNothingFits) {
    // The notch is 6 m deep, further than the building is ever tried back.
    const std::optional<RuleFile> file =
        WithPlacement("Lot = \"across { 2: Green | 10 x 10: Front | rest: Green }\"");
    ASSERT_TRUE(file.has_value());
    const Layout layout = NotchedLot(6.0);
    const LotPlacement placed = Place(layout, 0, *file, Settings());
    EXPECT_TRUE(placed.mFootprints.empty());
    EXPECT_NEAR(LandSquareM(placed), AreaSquareM(layout.mLots[0].mArea), 0.01);
    EXPECT_EQ(OfKind(placed, OpenLandKind::Green).size(), placed.mOpenLand.size());
}

TEST(Placement, PlacesALotWithStreetsAtItsFrontAndBackAsOneWithAStreetAtItsFront) {
    const std::optional<RuleFile> file = PackedTenements();
    ASSERT_TRUE(file.has_value());
    const Layout one = MakeLots({});
    // A second street leaves the end of the first, turns round the Block and runs along its north.
    Layout both = one;
    both.mStreets.push_back(Street{.mCentreLine = {AtM(56, -8), AtM(56, 48), AtM(-20, 48)},
                                   .mHalfWidthGu = one.mStreets[0].mHalfWidthGu,
                                   .mIsMainStreet = false});
    for (std::uint64_t seed = 0; seed < 20; ++seed) {
        const LotPlacement expected = Place(one, 0, *file, Settings(seed));
        const LotPlacement placed = Place(both, 0, *file, Settings(seed));
        EXPECT_EQ(OfPart(placed, BuildingPart::MainBuilding).size(), 1U) << seed;
        EXPECT_EQ(placed.mFootprints, expected.mFootprints) << seed;
        EXPECT_EQ(placed.mOpenLand, expected.mOpenLand) << seed;
    }
}

TEST(Placement, CutsBackABuildingInAGrownTownAlongStreetsOnThreeSides) {
    const std::optional<RuleFile> file = Read(ReadTestRules("pre_industrial.toml"));
    ASSERT_TRUE(file.has_value());
    // The second street runs along the west and then along the north.
    Layout layout = WithWestStreet(MakeLots({.mDistrictKind = "grown_town",
                                             .mCount = 1,
                                             .mWidthM = 14,
                                             .mDepthM = 32,
                                             .mPartners = false}));
    layout.mStreets[1].mCentreLine = {AtM(-8, -8), AtM(-8, 40), AtM(34, 40)};
    // Room for another Lot east of this one, so that this one isn't the whole Block.
    layout.mBlocks[0].mArea = {RectangleM(0, 0, 28, 32)};
    std::size_t buildings = 0;
    for (std::uint64_t seed = 0; seed < 40; ++seed) {
        for (const Footprint& footprint : Place(layout, 0, *file, Settings(seed)).mFootprints) {
            EXPECT_LE(WidthM(footprint.mOutline), 12.001) << seed;
            EXPECT_LE(DepthM(footprint.mOutline), 12.001) << seed;
            ++buildings;
        }
    }
    EXPECT_GE(buildings, 40U);
}

TEST(Placement, KeepsTheEndAtTheCornerOfABuildingCutBackAtASharpCorner) {
    const std::optional<RuleFile> file = Read(ReadTestRules("pre_industrial.toml"));
    ASSERT_TRUE(file.has_value());
    // The second street leaves the corner at a slope of 4 in 3, so its long side leans over the
    // short one along the first.
    Layout layout = MakeLots({.mDistrictKind = "grown_town",
                              .mCount = 1,
                              .mWidthM = 38,
                              .mDepthM = 32,
                              .mPartners = false});
    layout.mLots[0].mArea = {{AtM(0, 0), AtM(14, 0), AtM(38, 32), AtM(24, 32)}};
    // The Lot is 11.2 m deep from the second street, so a building 13 m deep wouldn't fit.
    layout.mLots[0].mKeptChoices = {KeptChoice{.mChoice = "gap", .mResult = 0.0},
                                    KeptChoice{.mChoice = "depth", .mResult = 9.0}};
    // Room for another Lot east of this one, so that this one isn't the whole Block.
    layout.mBlocks[0].mArea = {{AtM(0, 0), AtM(28, 0), AtM(52, 32), AtM(24, 32)}};
    layout.mStreets[0].mCentreLine[0] = AtM(-16, -8);
    layout.mStreets.push_back(Street{.mCentreLine = {AtM(-16, -8), AtM(29, 52)},
                                     .mHalfWidthGu = layout.mStreets[0].mHalfWidthGu,
                                     .mIsMainStreet = false});
    std::size_t atCorner = 0;
    for (std::uint64_t seed = 0; seed < 40; ++seed) {
        const LotPlacement placed = Place(layout, 0, *file, Settings(seed));
        const std::vector<Footprint> mains = OfPart(placed, BuildingPart::MainBuilding);
        ASSERT_EQ(mains.size(), 1U) << seed;
        const Ring& outline = mains[0].mOutline;
        atCorner += std::ranges::find(outline, AtM(0, 0)) != outline.end() ? 1U : 0U;
    }
    EXPECT_EQ(atCorner, 40U);
}

TEST(Placement, MeasuresBackOnACornerLotOnlyFromTheStreetFrontThatTurns) {
    const std::optional<RuleFile> file = Read(ReadTestRules("gruenderzeit.toml"));
    ASSERT_TRUE(file.has_value());
    // A step in its east side leaves only the edge north of it at a third street, which is a
    // street front of its own.
    Layout corner = WithWestStreet(MakeLots({.mCount = 1, .mPartners = false}));
    corner.mLots[0].mArea = {
        {AtM(0, 0), AtM(16, 0), AtM(16, 30), AtM(18, 30), AtM(18, 40), AtM(0, 40)}};
    corner.mStreets[0].mCentreLine[1] = AtM(26, -8);
    Layout third = corner;
    third.mStreets.push_back(Street{.mCentreLine = {AtM(26, -8), AtM(26, 60)},
                                    .mHalfWidthGu = corner.mStreets[0].mHalfWidthGu,
                                    .mIsMainStreet = false});
    for (std::uint64_t seed = 0; seed < 20; ++seed) {
        const LotPlacement expected = Place(corner, 0, *file, Settings(seed));
        const LotPlacement placed = Place(third, 0, *file, Settings(seed));
        EXPECT_EQ(OfPart(placed, BuildingPart::MainBuilding).size(), 1U) << seed;
        EXPECT_EQ(placed.mFootprints, expected.mFootprints) << seed;
        EXPECT_EQ(placed.mOpenLand, expected.mOpenLand) << seed;
    }
}

namespace {

// The text of the Rule File `name` in tests/rules with each of `changes`, a text and what replaces
// it, which must stand in it.
std::string ChangedAll(std::string_view name,
                       std::span<const std::pair<std::string_view, std::string_view>> changes) {
    std::string text = ReadTestRules(name);
    for (const auto& [from, to] : changes) {
        const std::size_t at = text.find(from);
        EXPECT_NE(at, std::string::npos) << from;
        if (at != std::string::npos) {
            text.replace(at, from.size(), to);
        }
    }
    return text;
}

// The inner city of contemporary.toml with `pattern` made `pattern`, `open_side` and
// `first_corner` made 1, and every gap 0.
std::optional<RuleFile> InnerCity(std::string_view pattern) {
    const std::string patterns = std::string("from = \"") + (pattern == "closed" ? "100" : "0") +
                                 "%: closed | " + (pattern == "one_side_open" ? "100" : "0") +
                                 "%: one_side_open | " + (pattern == "two_angles" ? "100" : "0") +
                                 "%: two_angles\"";
    const std::array<std::pair<std::string_view, std::string_view>, 4> changes = {{
        {"from = \"40%: closed | 35%: one_side_open | 25%: two_angles\"", patterns},
        {"from = \"25%: 1 | 25%: 2 | 25%: 3 | 25%: 4\"",
         "from = \"100%: 1 | 0%: 2 | 0%: 3 | 0%: 4\""},
        {"from = \"50%: 1 | 50%: 2\"", "from = \"100%: 1 | 0%: 2\""},
        {"from = \"12%: 11 | 88%: 0\"", "from = \"0%: 11 | 100%: 0\""},
    }};
    return Read(ChangedAll("contemporary.toml", changes));
}

// A whole Block of `widthM` x `depthM` m of the District Kind `kind`, one Lot, with its street
// along its south.
Layout WholeBlock(std::string kind, std::int64_t widthM, std::int64_t depthM) {
    return MakeLots({.mDistrictKind = std::move(kind),
                     .mCount = 1,
                     .mWidthM = widthM,
                     .mDepthM = depthM,
                     .mPartners = false});
}

// The area of the Footprints of `placement` within `rectangle`, in square metres.
double BuiltWithinSquareM(const LotPlacement& placement, const Ring& rectangle) {
    double areaSquareM = 0.0;
    for (const Footprint& footprint : placement.mFootprints) {
        const std::optional<Rings> common =
            Boolean(BooleanOperation::Intersection, Rings{footprint.mOutline}, Rings{rectangle});
        EXPECT_TRUE(common.has_value());
        areaSquareM += common.has_value() ? AreaSquareM(*common) : 0.0;
    }
    return areaSquareM;
}

// The area of the green open land of `placement` within `rectangle`, in square metres.
double GreenWithinSquareM(const LotPlacement& placement, const Ring& rectangle) {
    double areaSquareM = 0.0;
    for (const OpenLand& green : OfKind(placement, OpenLandKind::Green)) {
        const std::optional<Rings> common =
            Boolean(BooleanOperation::Intersection, green.mArea, Rings{rectangle});
        EXPECT_TRUE(common.has_value());
        areaSquareM += common.has_value() ? AreaSquareM(*common) : 0.0;
    }
    return areaSquareM;
}

// The ring pieces of `around { 14: … }` on a Block of 100 x 76 m with its south-west corner at the
// origin, side 1 first: each side owns its first corner, counter-clockwise.
const std::array<Ring, 4> kRingPieces = {RectangleM(0, 0, 86, 14), RectangleM(86, 0, 100, 62),
                                         RectangleM(14, 62, 100, 76), RectangleM(0, 14, 14, 76)};

} // namespace

TEST(Placement, BuildsARingAroundAWholeBlockWithoutGapsAtTheCornersOrOverlaps) {
    const std::optional<RuleFile> file = InnerCity("closed");
    ASSERT_TRUE(file.has_value());
    const Layout layout = WholeBlock("inner_city", 100, 76);
    for (std::uint64_t seed = 0; seed < 10; ++seed) {
        // Place checks the result with CheckLayout, overlaps included.
        const LotPlacement placed = Place(layout, 0, *file, Settings(seed));
        // The pieces are 86, 62, 86 and 62 m long and 14 m deep, and buildings fill each.
        for (const Ring& piece : kRingPieces) {
            EXPECT_NEAR(BuiltWithinSquareM(placed, piece), AreaSquareM({piece}), 0.01) << seed;
        }
        // Each building lies in one piece.
        for (const Footprint& footprint : placed.mFootprints) {
            const double areaSquareM = AreaSquareM({footprint.mOutline});
            const std::size_t holding =
                static_cast<std::size_t>(std::ranges::count_if(kRingPieces, [&](const Ring& piece) {
                    LotPlacement one;
                    one.mFootprints.push_back(footprint);
                    return std::abs(BuiltWithinSquareM(one, piece) - areaSquareM) < 0.01;
                }));
            EXPECT_EQ(holding, 1U) << seed;
        }
        // The rest, 72 x 48 m, stays green, but for the playground of its shared courtyard, which
        // is cut out of it (Placement/SharedCourtyards.hpp).
        const std::vector<OpenLand> green = OfKind(placed, OpenLandKind::Green);
        ASSERT_EQ(green.size(), 1U) << seed;
        const std::vector<OpenLand> playground = OfKind(placed, OpenLandKind::Playground);
        ASSERT_EQ(playground.size(), 1U) << seed;
        ASSERT_EQ(green[0].mArea.size(), 2U) << seed;
        EXPECT_EQ(green[0].mArea.front(), RectangleM(14, 14, 86, 62)) << seed;
        EXPECT_EQ(AreaSquareM(green[0].mArea) + AreaSquareM(playground[0].mArea), 72.0 * 48.0)
            << seed;
        EXPECT_NEAR(LandSquareM(placed), 7600.0, 0.01) << seed;
    }
}

TEST(Placement, LeavesTheOpenSideOfABlockOpenOnOneSideWithoutBuildings) {
    const std::optional<RuleFile> file = InnerCity("one_side_open");
    ASSERT_TRUE(file.has_value());
    const Layout layout = WholeBlock("inner_city", 100, 76);
    for (std::uint64_t seed = 0; seed < 10; ++seed) {
        const LotPlacement placed = Place(layout, 0, *file, Settings(seed));
        // `open_side` is 1, the longest side, the first of the two along the south.
        EXPECT_NEAR(BuiltWithinSquareM(placed, kRingPieces[0]), 0.0, 0.01) << seed;
        for (std::size_t side = 1; side < kRingPieces.size(); ++side) {
            EXPECT_NEAR(BuiltWithinSquareM(placed, kRingPieces.at(side)),
                        AreaSquareM({kRingPieces.at(side)}), 0.01)
                << seed;
        }
        EXPECT_NEAR(LandSquareM(placed), 7600.0, 0.01) << seed;
    }
}

TEST(Placement, LeavesTwoAnglesGreenForSixteenMetresAtTheEndOfTwoSides) {
    const std::optional<RuleFile> file = InnerCity("two_angles");
    ASSERT_TRUE(file.has_value());
    const Layout layout = WholeBlock("inner_city", 100, 76);
    // `first_corner` is 1, so sides 1 and 3 end in 16 m of green: side 1 runs east and ends at
    // east 86, side 3 runs west and ends at east 14.
    const std::array<Ring, 2> greens = {RectangleM(70, 0, 86, 14), RectangleM(14, 62, 30, 76)};
    const std::array<Ring, 2> rows = {RectangleM(0, 0, 70, 14), RectangleM(30, 62, 100, 76)};
    for (std::uint64_t seed = 0; seed < 10; ++seed) {
        const LotPlacement placed = Place(layout, 0, *file, Settings(seed));
        for (std::size_t i = 0; i < greens.size(); ++i) {
            EXPECT_NEAR(BuiltWithinSquareM(placed, greens.at(i)), 0.0, 0.01) << seed;
            EXPECT_NEAR(GreenWithinSquareM(placed, greens.at(i)), AreaSquareM({greens.at(i)}), 0.01)
                << seed;
            EXPECT_NEAR(BuiltWithinSquareM(placed, rows.at(i)), AreaSquareM({rows.at(i)}), 0.01)
                << seed;
        }
        EXPECT_NEAR(BuiltWithinSquareM(placed, kRingPieces[1]), AreaSquareM({kRingPieces[1]}), 0.01)
            << seed;
        EXPECT_NEAR(BuiltWithinSquareM(placed, kRingPieces[3]), AreaSquareM({kRingPieces[3]}), 0.01)
            << seed;
        EXPECT_NEAR(LandSquareM(placed), 7600.0, 0.01) << seed;
    }
}

TEST(Placement, NumbersTheLongestSideOfAWholeBlockOneAndCountsOnCounterClockwise) {
    const std::optional<RuleFile> file = WithPlacement(
        "Lot = \"around { 10: Side | rest: Green }\"\n"
        "Side = [{ when = \"side.number is 1\", do = \"Front\" }, "
        "{ when = \"side.number is 2\", do = \"RearBuilding\" }, { do = \"Green\" }]");
    ASSERT_TRUE(file.has_value());
    // 76 m along its street and 100 m deep, so its longest sides run north, and the first of them
    // in its ring, from its south-east corner, is the east side. Back measures from it, not from
    // the street.
    const Layout layout = WholeBlock("test", 76, 100);
    const LotPlacement placed = Place(layout, 0, *file, Settings());
    const std::vector<Footprint> first = OfPart(placed, BuildingPart::MainBuilding);
    ASSERT_EQ(first.size(), 1U);
    EXPECT_EQ(first[0].mOutline, RectangleM(66, 0, 76, 90));
    // The north side follows it counter-clockwise.
    const std::vector<Footprint> second = OfPart(placed, BuildingPart::RearBuilding);
    ASSERT_EQ(second.size(), 1U);
    EXPECT_EQ(second[0].mOutline, RectangleM(10, 90, 76, 100));
    EXPECT_NEAR(LandSquareM(placed), 7600.0, 0.01);
}

namespace {

// The apartments of contemporary.toml, every Block freestanding, with each of `more` changed too.
std::optional<RuleFile>
FreestandingApartments(std::span<const std::pair<std::string_view, std::string_view>> more = {}) {
    std::vector<std::pair<std::string_view, std::string_view>> changes = {
        {"from = \"50%: open_edge | 30%: freestanding | 20%: rows\"",
         "from = \"0%: open_edge | 100%: freestanding | 0%: rows\""}};
    changes.insert(changes.end(), more.begin(), more.end());
    return Read(ChangedAll("contemporary.toml", changes));
}

// `layout` with its Block twice as wide, so that its one Lot is no longer the whole Block and its
// buildings keep no distances.
Layout NotWhole(Layout layout) {
    Ring& outline = layout.mBlocks[0].mArea.front();
    const std::int64_t widthGu = outline[1].mEast - outline[0].mEast;
    outline[1].mEast += widthGu;
    outline[2].mEast += widthGu;
    return layout;
}

// Whether `footprint` lies within the rectangle from `west`, `south` to `east`, `north`, in metres.
bool Within(const Footprint& footprint, double west, double south, double east, double north) {
    return std::ranges::all_of(footprint.mOutline, [&](const GridPoint& point) {
        return point.mEast >= MetresToGu(west) && point.mEast <= MetresToGu(east) &&
               point.mNorth >= MetresToGu(south) && point.mNorth <= MetresToGu(north);
    });
}

} // namespace

TEST(Placement, KeepsTheBuildingInTheMiddleOfAWholeBlock14AndAHalfMetresFromAllOthers) {
    const std::optional<RuleFile> file = FreestandingApartments();
    ASSERT_TRUE(file.has_value());
    // Within 4 m of green and a ring 15 m deep, the Court is 102 x 62 m, and within its 15 m of
    // green the middle is 72 x 32 m.
    const Layout layout = WholeBlock("apartments", 140, 100);
    for (std::uint64_t seed = 0; seed < 10; ++seed) {
        const LotPlacement placed = Place(layout, 0, *file, Settings(seed));
        std::size_t middles = 0;
        for (const Footprint& middle : placed.mFootprints) {
            if (!Within(middle, 34, 34, 106, 66)) {
                continue;
            }
            ++middles;
            for (const Footprint& other : placed.mFootprints) {
                if (&other != &middle) {
                    EXPECT_FALSE(RingsNearer(middle.mOutline, other.mOutline, MetresToGu(14.5)))
                        << seed;
                }
            }
        }
        EXPECT_EQ(middles, 1U) << seed;
        EXPECT_GT(placed.mFootprints.size(), middles) << seed;
    }
}

TEST(Placement, LeavesOutTheBuildingInTheMiddleOfAWholeBlockNearerThan14AndAHalfMetres) {
    // The middle building stands 1 m within the Court's 1 m of green, so 2 m from the ring.
    const std::array<std::pair<std::string_view, std::string_view>, 2> nearer = {{
        {"around { 15: Green | rest: Middle }", "around { 1: Green | rest: Middle }"},
        {"Middle    = \"back { rest: Green | 15: MiddleRow | rest: Green }\"",
         "Middle    = \"back { 1: Green | 15: MiddleRow | rest: Green }\""},
    }};
    const std::optional<RuleFile> file = FreestandingApartments(nearer);
    ASSERT_TRUE(file.has_value());
    const Layout layout = WholeBlock("apartments", 100, 76);
    for (std::uint64_t seed = 0; seed < 10; ++seed) {
        // On a Lot that isn't the whole Block, it stands there.
        const LotPlacement anyLot = Place(NotWhole(layout), 0, *file, Settings(seed));
        EXPECT_EQ(std::ranges::count_if(
                      anyLot.mFootprints,
                      [](const Footprint& footprint) { return Within(footprint, 20, 20, 80, 56); }),
                  1)
            << seed;
        const LotPlacement placed = Place(layout, 0, *file, Settings(seed));
        EXPECT_EQ(std::ranges::count_if(
                      placed.mFootprints,
                      [](const Footprint& footprint) { return Within(footprint, 20, 20, 80, 56); }),
                  0)
            << seed;
        // Its land stays green.
        EXPECT_NEAR(LandSquareM(placed), 7600.0, 0.01) << seed;
    }
}

TEST(Placement, LeavesOutABuildingOfAWholeBlockNearerThan6MetresToAnEarlierOne) {
    // Each building of the ring is 16 m long, before the cut stretches it, with 4 m of green after.
    const std::array<std::pair<std::string_view, std::string_view>, 2> close = {{
        {"LoosePiece = \"across { rest: Front | 12: Green }\"",
         "LoosePiece = \"across { rest: Front | 4: Green }\""},
        {"length  = { per = \"building\", from = \"25%: 16 | 25%: 19 | 25%: 22 | 25%: 25\" }",
         "length  = { per = \"building\", from = \"100%: 16 | 0%: 19 | 0%: 22 | 0%: 25\" }"},
    }};
    const std::optional<RuleFile> file = FreestandingApartments(close);
    ASSERT_TRUE(file.has_value());
    const Layout layout = WholeBlock("apartments", 100, 76);
    // Buildings touch at most kRoundingGu apart, and RingsNearer asks for less than its distance.
    const std::int64_t touchingGu = CityGrammar::Detail::kRoundingGu + 1;
    for (std::uint64_t seed = 0; seed < 10; ++seed) {
        // On a Lot that isn't the whole Block, buildings stand 4 m apart.
        const LotPlacement anyLot = Place(NotWhole(layout), 0, *file, Settings(seed));
        std::size_t near = 0;
        for (std::size_t i = 0; i < anyLot.mFootprints.size(); ++i) {
            for (std::size_t j = 0; j < i; ++j) {
                const Ring& a = anyLot.mFootprints[i].mOutline;
                const Ring& b = anyLot.mFootprints[j].mOutline;
                near +=
                    RingsNearer(a, b, MetresToGu(6)) && !RingsNearer(a, b, touchingGu) ? 1U : 0U;
            }
        }
        EXPECT_GT(near, 0U) << seed;

        const LotPlacement placed = Place(layout, 0, *file, Settings(seed));
        EXPECT_FALSE(placed.mFootprints.empty()) << seed;
        EXPECT_LT(placed.mFootprints.size(), anyLot.mFootprints.size()) << seed;
        for (std::size_t i = 0; i < placed.mFootprints.size(); ++i) {
            // Those kept stand where they stood.
            EXPECT_NE(std::ranges::find(anyLot.mFootprints, placed.mFootprints[i]),
                      anyLot.mFootprints.end())
                << seed;
            for (std::size_t j = 0; j < i; ++j) {
                const Ring& a = placed.mFootprints[i].mOutline;
                const Ring& b = placed.mFootprints[j].mOutline;
                EXPECT_TRUE(!RingsNearer(a, b, MetresToGu(6)) || RingsNearer(a, b, touchingGu))
                    << seed;
            }
        }
        // The land of those left out stays green.
        EXPECT_NEAR(LandSquareM(placed), 7600.0, 0.01) << seed;
    }
}

namespace {

// A whole Block of 40 x 20 m with a Front 10 m wide at one end and one over the rest, `gap` metres
// of green between them.
LotPlacement TwoFrontsOnAWholeBlock(std::string_view gap) {
    const std::optional<RuleFile> file = WithPlacement(
        "Lot = \"across { 10: Front | " + std::string(gap) + ": Green | rest: Front }\"");
    EXPECT_TRUE(file.has_value());
    return file.has_value() ? Place(WholeBlock("test", 40, 20), 0, *file, Settings())
                            : LotPlacement{};
}

} // namespace

TEST(Placement, KeepsBuildingsOfAWholeBlockThatTouchWithinRounding) {
    // 2 grid units apart, kRoundingGu: they touch.
    EXPECT_EQ(TwoFrontsOnAWholeBlock("0.001953125").mFootprints.size(), 2U);
}

TEST(Placement, LeavesOutABuildingOfAWholeBlockJustBeyondTouching) {
    // 3 grid units apart, beyond kRoundingGu: they don't touch, and are nearer than 6 m.
    const LotPlacement placed = TwoFrontsOnAWholeBlock("0.0029296875");
    ASSERT_EQ(placed.mFootprints.size(), 1U);
    EXPECT_NEAR(AreaSquareM({placed.mFootprints[0].mOutline}), 200.0, 0.01);
    EXPECT_NEAR(LandSquareM(placed), 800.0, 0.01);
}

namespace {

// The extent of all the Footprints of `placement` along `east` or north, in metres.
double ExtentM(const LotPlacement& placement, bool east) {
    Ring all;
    for (const Footprint& footprint : placement.mFootprints) {
        all.insert(all.end(), footprint.mOutline.begin(), footprint.mOutline.end());
    }
    return all.empty() ? 0.0 : (east ? WidthM(all) : DepthM(all));
}

// One Lot of `widthM` x `depthM` for the Amenity `amenity`, of the District Kind `kind`.
Layout AmenityLot(CityGrammar::Detail::AmenityKind amenity, std::int64_t widthM,
                  std::int64_t depthM, std::string kind = "tenements") {
    Layout layout = MakeLots({.mDistrictKind = std::move(kind),
                              .mCount = 1,
                              .mWidthM = widthM,
                              .mDepthM = depthM,
                              .mPartners = false});
    layout.mLots[0].mAmenity = amenity;
    return layout;
}

constexpr CityGrammar::Detail::AmenityKind kChurch = CityGrammar::Detail::AmenityKind::Church;

// The church of the tenements of amenities.toml with `line` as its line of `amenities`, on a Lot
// of `widthM` x `depthM`.
LotPlacement ChurchWith(std::string_view line, std::int64_t widthM, std::int64_t depthM) {
    const std::optional<RuleFile> file = Read(Changed(
        "amenities.toml",
        "church      = { one_per = 600,  where = \"square\", width = 26, length = 50 }", line));
    EXPECT_TRUE(file.has_value());
    return file.has_value() ? Place(AmenityLot(kChurch, widthM, depthM), 0, *file, Settings())
                            : LotPlacement{};
}

} // namespace

TEST(Placement, BuildsAChurchOf26By50MetresAsANaveWithATowerAndTwoArmsThatBelongToIt) {
    const std::optional<RuleFile> file = Read(ReadTestRules("amenities.toml"));
    ASSERT_TRUE(file.has_value());
    // The Lot's longest side, the first in its ring, is its east side, which runs north: the
    // church's long axis does too, with its tower at the south end.
    const LotPlacement placed = Place(AmenityLot(kChurch, 40, 60), 0, *file, Settings());
    ASSERT_EQ(placed.mFootprints.size(), 4U);
    const Footprint& nave = placed.mFootprints[0];
    EXPECT_EQ(nave.mPart, BuildingPart::MainBuilding);
    EXPECT_FALSE(nave.mMainBuilding.has_value());
    EXPECT_LE(nave.mOutline.size(), 8U);
    EXPECT_EQ(nave.mPlacedBy.mName, "Lot");
    for (std::size_t i = 1; i < placed.mFootprints.size(); ++i) {
        EXPECT_EQ(placed.mFootprints[i].mPart, BuildingPart::SideWing);
        EXPECT_EQ(placed.mFootprints[i].mMainBuilding, 0U);
    }
    // 26 m across its arms and 50 m long, centred on the Lot.
    EXPECT_NEAR(ExtentM(placed, true), 26.0, 0.01);
    EXPECT_NEAR(ExtentM(placed, false), 50.0, 0.01);
    const Footprint& tower = placed.mFootprints[1];
    EXPECT_NEAR(WidthM(tower.mOutline), 9.6, 0.01);
    EXPECT_NEAR(DepthM(tower.mOutline), 9.6, 0.01);
    EXPECT_NEAR(CityGrammar::Detail::GuToMetres(
                    std::ranges::min(tower.mOutline, {}, &GridPoint::mNorth).mNorth),
                5.0, 0.01);
    // w = 0.36 * 26 = 9.36 m: the nave is 33.4 m long and 2w wide up to its choir, which is 7 m
    // long, 1.5w wide at the nave and 1.2w at its end.
    const double w = 0.36 * 26.0;
    EXPECT_NEAR(AreaSquareM({nave.mOutline}), (33.4 * 2.0 * w) + (7.0 * 1.35 * w), 0.05);
    EXPECT_NEAR(WidthM(nave.mOutline), 2.0 * w, 0.01);
    // Each arm reaches 0.42 * 26 m along the church and from w to 13 m to its side.
    for (const std::size_t arm : {2U, 3U}) {
        EXPECT_NEAR(DepthM(placed.mFootprints[arm].mOutline), 0.42 * 26.0, 0.01);
        EXPECT_NEAR(WidthM(placed.mFootprints[arm].mOutline), 13.0 - w, 0.01);
    }
    // The arms start 0.08 * 50 m from the middle of the church, 5 m + 25 m north of the street.
    for (const std::size_t arm : {2U, 3U}) {
        EXPECT_NEAR(
            CityGrammar::Detail::GuToMetres(
                std::ranges::min(placed.mFootprints[arm].mOutline, {}, &GridPoint::mNorth).mNorth),
            30.0 + (0.08 * 50.0), 0.01);
    }
    // The tower is twice as high as the nave, and the arms as high.
    EXPECT_EQ(tower.mEavesHeightGu, 2 * nave.mEavesHeightGu);
    EXPECT_EQ(placed.mFootprints[2].mEavesHeightGu, nave.mEavesHeightGu);
    // The rest of the Lot stays green, up to the rounding of the green beside the slanted sides of
    // the choir.
    EXPECT_NEAR(LandSquareM(placed), 40.0 * 60.0, 0.05);
}

TEST(Placement, TurnsAChurchWithTheLongestSideOfItsLot) {
    const std::optional<RuleFile> file = Read(ReadTestRules("amenities.toml"));
    ASSERT_TRUE(file.has_value());
    // Now the south side, at the street, is the longest.
    const LotPlacement placed = Place(AmenityLot(kChurch, 60, 40), 0, *file, Settings());
    ASSERT_EQ(placed.mFootprints.size(), 4U);
    EXPECT_NEAR(ExtentM(placed, true), 50.0, 0.01);
    EXPECT_NEAR(ExtentM(placed, false), 26.0, 0.01);
    // On a Lot along a slanted street, its corners off the grid, it is the same church and passes
    // CheckLayout.
    const LotPlacement turned =
        Place(Turned(AmenityLot(kChurch, 60, 40), 3, 4, 5), 0, *file, Settings());
    ASSERT_EQ(turned.mFootprints.size(), 4U);
    for (std::size_t i = 0; i < 4; ++i) {
        EXPECT_NEAR(AreaSquareM({turned.mFootprints[i].mOutline}),
                    AreaSquareM({placed.mFootprints[i].mOutline}), 0.05);
    }
}

TEST(Placement, TurnsAChurchAQuarterWhenItFitsAlongTheLongestSideAtNoSize) {
    const std::optional<RuleFile> file = Read(ReadTestRules("amenities.toml"));
    ASSERT_TRUE(file.has_value());
    // The long sides run in four edges each, as along a bending street, so the south side, 30 m,
    // is the longest: along it, not even 68 % of 50 m fit. Turned to the north, it fits whole.
    Layout layout = AmenityLot(kChurch, 30, 56);
    const Ring split = {AtM(0, 0),   AtM(30, 0), AtM(30, 14), AtM(30, 28), AtM(30, 42),
                        AtM(30, 56), AtM(0, 56), AtM(0, 42),  AtM(0, 28),  AtM(0, 14)};
    layout.mLots[0].mArea = {split};
    layout.mBlocks[0].mArea = {split};
    const LotPlacement placed = Place(layout, 0, *file, Settings());
    ASSERT_EQ(placed.mFootprints.size(), 4U);
    EXPECT_NEAR(ExtentM(placed, true), 26.0, 0.01);
    EXPECT_NEAR(ExtentM(placed, false), 50.0, 0.01);
}

TEST(Placement, BuildsAChurchOnAChurchyardThatReachesNoStreet) {
    const std::optional<RuleFile> file = Read(ReadTestRules("amenities.toml"));
    ASSERT_TRUE(file.has_value());
    // A churchyard on a green: the whole Block, 30 m north of the street.
    Layout layout = AmenityLot(kChurch, 40, 60);
    layout.mBlocks[0].mArea = {RectangleM(0, 30, 40, 90)};
    layout.mBlocks[0].mAmenity = kChurch;
    layout.mLots[0].mArea = layout.mBlocks[0].mArea;
    const LotPlacement placed = Place(layout, 0, *file, Settings());
    ASSERT_EQ(placed.mFootprints.size(), 4U);
    EXPECT_NEAR(ExtentM(placed, true), 26.0, 0.01);
    EXPECT_NEAR(ExtentM(placed, false), 50.0, 0.01);
    // Without its Amenity, a Lot that reaches no street stays green. CheckLayout finds such a Lot,
    // so it is placed without Place's checks.
    layout.mLots[0].mAmenity.reset();
    const CityGrammar::Result<LotPlacement> ordinary =
        CityGrammar::Detail::PlaceLot(layout, 0, *file, Settings());
    ASSERT_TRUE(ordinary.has_value());
    EXPECT_TRUE(ordinary->mFootprints.empty());
    EXPECT_NEAR(LandSquareM(*ordinary), 40.0 * 60.0, 0.05);
}

TEST(Placement, BuildsAChurch30MetresLongWithoutArms) {
    const LotPlacement placed = ChurchWith("church = { where = \"square\", length = 30 }", 40, 60);
    ASSERT_EQ(placed.mFootprints.size(), 2U);
    EXPECT_EQ(placed.mFootprints[0].mPart, BuildingPart::MainBuilding);
    EXPECT_EQ(placed.mFootprints[1].mMainBuilding, 0U);
    // Only a length: the width is half of it, and the nave is 2 * 0.36 * 15 m wide.
    EXPECT_NEAR(ExtentM(placed, false), 30.0, 0.01);
    EXPECT_NEAR(ExtentM(placed, true), 0.72 * 15.0, 0.01);
}

TEST(Placement, SizesAChurchFromItsWidthOrItsAreaAlone) {
    // Only a width: twice as long. From 40 m on, it has arms.
    const LotPlacement byWidth = ChurchWith("church = { where = \"square\", width = 20 }", 40, 60);
    EXPECT_EQ(byWidth.mFootprints.size(), 4U);
    EXPECT_NEAR(ExtentM(byWidth, true), 20.0, 0.01);
    EXPECT_NEAR(ExtentM(byWidth, false), 40.0, 0.01);
    // Only an area: as wide as sqrt(area / 2) and twice as long.
    const LotPlacement byArea = ChurchWith("church = { where = \"square\", area = 1250 }", 40, 60);
    EXPECT_NEAR(ExtentM(byArea, true), 25.0, 0.01);
    EXPECT_NEAR(ExtentM(byArea, false), 50.0, 0.01);
    // Neither: 26 x 50 m, with the tower as high as `tower_height` says.
    const LotPlacement plain =
        ChurchWith("church = { where = \"square\", tower_height = 37 }", 40, 60);
    ASSERT_EQ(plain.mFootprints.size(), 4U);
    EXPECT_NEAR(ExtentM(plain, true), 26.0, 0.01);
    EXPECT_NEAR(ExtentM(plain, false), 50.0, 0.01);
    EXPECT_EQ(plain.mFootprints[1].mEavesHeightGu, MetresToGu(37.0));
}

TEST(Placement, BuildsTheTowerOfAChurchTwiceAsHighAsItsNaveWhenTowerHeightGivesNoWalls) {
    // 0 m, and less than a grid unit, would give the tower walls without a height.
    for (const std::string_view height : {"0", "0.0004"}) {
        const LotPlacement placed = ChurchWith(
            "church = { where = \"square\", tower_height = " + std::string(height) + " }", 40, 60);
        ASSERT_EQ(placed.mFootprints.size(), 4U) << height;
        EXPECT_EQ(placed.mFootprints[1].mEavesHeightGu, 2 * placed.mFootprints[0].mEavesHeightGu)
            << height;
    }
    // One grid unit is enough.
    const LotPlacement low =
        ChurchWith("church = { where = \"square\", tower_height = 0.0009765625 }", 40, 60);
    ASSERT_EQ(low.mFootprints.size(), 4U);
    EXPECT_EQ(low.mFootprints[1].mEavesHeightGu, 1);
}

TEST(Placement, TriesAChurchThatDoesNotFitSmallerAndKeepsItsLandGreenWhenNothingFits) {
    const std::optional<RuleFile> file = Read(ReadTestRules("amenities.toml"));
    ASSERT_TRUE(file.has_value());
    // 46 m deep: 50 m doesn't fit, 45 m does.
    const LotPlacement smaller = Place(AmenityLot(kChurch, 30, 46), 0, *file, Settings());
    ASSERT_EQ(smaller.mFootprints.size(), 4U);
    EXPECT_NEAR(ExtentM(smaller, false), 45.0, 0.01);
    EXPECT_NEAR(ExtentM(smaller, true), 0.9 * 26.0, 0.01);

    const LotPlacement none = Place(AmenityLot(kChurch, 12, 20), 0, *file, Settings());
    EXPECT_TRUE(none.mFootprints.empty());
    EXPECT_NEAR(AreaSquareM(OfKind(none, OpenLandKind::Green).at(0).mArea), 12.0 * 20.0, 0.01);
}

TEST(Placement, MovesAChurchThatDoesNotFitFurtherAlongTheNormalOfItsLongAxis) {
    // The District Kind has no `church` line: 26 x 50 m. Centred on its piece, 20 m deep, it would
    // reach 3 m beyond the street; moved 3 m, it stands at the street, in its full size.
    const std::optional<RuleFile> file =
        WithPlacement("Lot = \"back { 20: Church | rest: Green }\"");
    ASSERT_TRUE(file.has_value());
    const LotPlacement placed = Place(
        MakeLots({.mDistrictKind = "test", .mWidthM = 60, .mDepthM = 40}), 0, *file, Settings());
    ASSERT_EQ(placed.mFootprints.size(), 4U);
    EXPECT_NEAR(ExtentM(placed, true), 50.0, 0.01);
    EXPECT_NEAR(ExtentM(placed, false), 26.0, 0.01);
    // Its southern arm reaches the street.
    double southM = 40.0;
    for (const Footprint& footprint : placed.mFootprints) {
        southM = std::min(southM,
                          CityGrammar::Detail::GuToMetres(
                              std::ranges::min(footprint.mOutline, {}, &GridPoint::mNorth).mNorth));
    }
    EXPECT_NEAR(southM, 0.0, 0.01);
}

TEST(Placement, GivesASchoolLotAMainBuildingByItsAmenity) {
    const std::optional<RuleFile> file = Read(ReadTestRules("amenities.toml"));
    ASSERT_TRUE(file.has_value());
    const LotPlacement placed =
        Place(AmenityLot(CityGrammar::Detail::AmenityKind::School, 40, 40), 0, *file, Settings());
    ASSERT_EQ(placed.mFootprints.size(), 1U);
    EXPECT_EQ(placed.mFootprints[0].mPart, BuildingPart::MainBuilding);
    EXPECT_EQ(placed.mFootprints[0].mOutline, RectangleM(0, 0, 40, 20));
    // `storeys` asks for `lot.amenity is school`.
    EXPECT_EQ(placed.mFootprints[0].mStoreys, 3);
    EXPECT_EQ(OfKind(placed, OpenLandKind::Playground).size(), 1U);
}

TEST(Placement, KeepsARearBuildingOnALotWithAnAmenityAndMakesAGarageThereAMainBuilding) {
    const std::optional<RuleFile> file = WithPlacement(
        "Lot = \"back { 10: Front | 7: Green | 10: RearBuilding | 7: Green | 10: Garage | rest: "
        "Green }\"");
    ASSERT_TRUE(file.has_value());
    // The Lot is a whole Block, so its buildings keep 6 m apart, and `back` runs from its longest
    // side, at the street.
    const LotPlacement placed = Place(
        AmenityLot(CityGrammar::Detail::AmenityKind::School, 60, 50, "test"), 0, *file, Settings());
    ASSERT_EQ(placed.mFootprints.size(), 3U);
    EXPECT_EQ(placed.mFootprints[0].mPart, BuildingPart::MainBuilding);
    EXPECT_EQ(placed.mFootprints[1].mPart, BuildingPart::RearBuilding);
    EXPECT_EQ(placed.mFootprints[1].mMainBuilding, 0U);
    EXPECT_EQ(placed.mFootprints[2].mPart, BuildingPart::MainBuilding);
}

TEST(Placement, MakesSideWingsAndRearBuildingsMainBuildingsOnALotWithAnAmenityButNoFront) {
    const std::optional<RuleFile> file =
        WithPlacement("Lot = \"back { 10: RearBuilding | rest: Wings }\"\n"
                      "Wings = \"across { 5: SideWing | rest: Green | 5: SideWing }\"");
    ASSERT_TRUE(file.has_value());
    const LotPlacement placed = Place(
        AmenityLot(CityGrammar::Detail::AmenityKind::School, 40, 30, "test"), 0, *file, Settings());
    ASSERT_EQ(placed.mFootprints.size(), 3U);
    EXPECT_EQ(OfPart(placed, BuildingPart::MainBuilding).size(), 3U);
    // Without an Amenity, they stay what they are.
    const LotPlacement plain =
        Place(MakeLots({.mDistrictKind = "test", .mCount = 1, .mWidthM = 40, .mDepthM = 30}), 0,
              *file, Settings());
    ASSERT_EQ(plain.mFootprints.size(), 3U);
    EXPECT_EQ(OfPart(plain, BuildingPart::RearBuilding).size(), 1U);
    EXPECT_EQ(OfPart(plain, BuildingPart::SideWing).size(), 2U);
}

namespace {

// Places Lot 0, 30 m wide, with a Front 12 m deep behind a strip 2 m deep at the street, made by
// the rule `Street`, and the land behind it, made by the rule `Behind`, which by default puts a
// side wing of 4 x 10 m at its east end. `more` holds more rules. A side wing has 2 storeys and a
// flat roof, and any other building 4 storeys and a hipped roof.
LotPlacement WithBays(std::string_view street,
                      std::string_view behind = "across { rest: Green | 4 x 10: SideWing }",
                      std::string_view more = {}) {
    const std::optional<RuleFile> file = WithPlacement(
        "storeys = [{ when = \"building.part is side_wing\", do = 2 }, { do = 4 }]\n"
        "roof = [{ when = \"building.part is side_wing\", do = \"flat\" }, { do = \"hipped\" }]\n"
        "Lot = \"back { 2: Street | 12: Front | rest: Behind }\"\n"
        "Street = \"" +
        std::string(street) + "\"\nBehind = \"" + std::string(behind) + "\"\n" + std::string(more));
    EXPECT_TRUE(file.has_value());
    return file.has_value()
               ? Place(MakeLots({.mDistrictKind = "test", .mWidthM = 30}), 0, *file, Settings())
               : LotPlacement{};
}

} // namespace

TEST(Placement, BuildsABayOnTheBuildingItTouchesWithItsStoreysHeightsAndRoof) {
    // The Bay is placed before the Front, which it touches.
    const LotPlacement placed = WithBays("across { 10: Green | 6: Bay | rest: Green }");
    ASSERT_EQ(placed.mFootprints.size(), 3U);
    const Footprint& bay = placed.mFootprints[0];
    const Footprint& front = placed.mFootprints[1];
    EXPECT_EQ(bay.mPart, BuildingPart::Bay);
    EXPECT_EQ(bay.mOutline, RectangleM(10, 0, 16, 2));
    EXPECT_EQ(bay.mMainBuilding, 1U);
    EXPECT_EQ(bay.mStoreys, 4);
    EXPECT_EQ(bay.mStoreys, front.mStoreys);
    EXPECT_EQ(bay.mEavesHeightGu, front.mEavesHeightGu);
    EXPECT_EQ(bay.mGroundFloorHeightGu, front.mGroundFloorHeightGu);
    EXPECT_EQ(bay.mStoreyHeightGu, front.mStoreyHeightGu);
    EXPECT_EQ(bay.mRoofType, CityGrammar::Detail::RoofType::Hipped);
    EXPECT_EQ(bay.mRoofPitch, front.mRoofPitch);
    EXPECT_EQ(bay.mStoreysFrom, front.mStoreysFrom);
    EXPECT_EQ(bay.mPlacedBy.mName, "Street");
}

TEST(Placement, GivesABayOnASideWingTheWingsStoreysAndRoofAndItsMainBuilding) {
    // The Bay, 2 x 3 m, stands 4 m behind the Front, on the west side of the wing, which is placed
    // after it.
    const LotPlacement placed =
        WithBays("Green", "across { rest: Green | 2: Side | 4 x 10: SideWing }",
                 "Side = \"back { 4: Green | 3: Bay | rest: Green }\"");
    ASSERT_EQ(placed.mFootprints.size(), 3U);
    const Footprint& bay = placed.mFootprints[1];
    const Footprint& wing = placed.mFootprints[2];
    EXPECT_EQ(bay.mPart, BuildingPart::Bay);
    EXPECT_EQ(bay.mOutline, RectangleM(24, 18, 26, 21));
    EXPECT_EQ(wing.mPart, BuildingPart::SideWing);
    EXPECT_EQ(bay.mMainBuilding, 0U);
    EXPECT_EQ(bay.mStoreys, 2);
    EXPECT_EQ(bay.mRoofType, CityGrammar::Detail::RoofType::Flat);
    EXPECT_EQ(bay.mEavesHeightGu, wing.mEavesHeightGu);
}

namespace {

// The Footprints of a Bay 6 x 2 m at the street, `gap` metres of green in front of a Front 12 m
// deep.
std::vector<Footprint> BayInFrontOf(std::string_view gap) {
    const std::optional<RuleFile> file = WithPlacement(
        "Lot = \"back { 2: Street | " + std::string(gap) +
        ": Green | 12: Front | rest: Green }\"\nStreet = \"across { 10: Green | 6: Bay | rest: "
        "Green }\"\n");
    EXPECT_TRUE(file.has_value());
    return file.has_value()
               ? Place(MakeLots({.mDistrictKind = "test", .mWidthM = 30}), 0, *file, Settings())
                     .mFootprints
               : std::vector<Footprint>{};
}

} // namespace

TEST(Placement, BuildsABayThatTouchesTheBuildingWithinRounding) {
    // 2 grid units apart, kRoundingGu: the middle of the Bay's back lies on the Front grown by it.
    const std::vector<Footprint> footprints = BayInFrontOf("0.001953125");
    ASSERT_EQ(footprints.size(), 2U);
    EXPECT_EQ(footprints[0].mPart, BuildingPart::Bay);
    EXPECT_EQ(footprints[0].mMainBuilding, 1U);
}

TEST(Placement, LeavesOutABayJustBeyondTouching) {
    // 3 grid units apart, beyond kRoundingGu: they don't touch.
    const std::vector<Footprint> footprints = BayInFrontOf("0.0029296875");
    ASSERT_EQ(footprints.size(), 1U);
    EXPECT_EQ(footprints[0].mPart, BuildingPart::MainBuilding);
}

TEST(Placement, LeavesABayThatTouchesNoBuildingOutAndItsLandGreen) {
    const std::optional<RuleFile> file =
        WithPlacement("Lot = \"back { 2: Bay | 2: Green | 12: Front | rest: Green }\"");
    ASSERT_TRUE(file.has_value());
    const LotPlacement placed = Place(MakeLots({.mDistrictKind = "test"}), 0, *file, Settings());
    ASSERT_EQ(placed.mFootprints.size(), 1U);
    EXPECT_EQ(placed.mFootprints[0].mPart, BuildingPart::MainBuilding);
    const std::vector<OpenLand> green = OfKind(placed, OpenLandKind::Green);
    ASSERT_EQ(green.size(), 2U);
    EXPECT_EQ(green[0].mArea, Rings{RectangleM(0, 0, 18, 4)});
}

namespace {

// How many Footprints of `placement` are the tower or an arm of a church.
std::size_t ChurchPartsOf(const LotPlacement& placement) {
    return OfPart(placement, BuildingPart::SideWing).size();
}

// Places the whole Block of 60 x 50 m by the rules `lot`, with `Street` a strip that holds a Bay
// 6 m wide.
LotPlacement WholeBlockWithBay(std::string_view lot) {
    const std::optional<RuleFile> file = WithPlacement(
        std::string(lot) + "\nStreet = \"across { 10: Green | 6: Bay | rest: Green }\"");
    EXPECT_TRUE(file.has_value());
    return file.has_value() ? Place(WholeBlock("test", 60, 50), 0, *file, Settings())
                            : LotPlacement{};
}

// Places a Front 10 m wide and 12 m deep at the west end of a Lot, and beside it a Bay of 3 x 8 m
// that starts `backM` metres from the street.
LotPlacement BayBesideFront(std::string_view backM) {
    const std::optional<RuleFile> file =
        WithPlacement("Lot = \"across { 10: House | 3: Side | rest: Green }\"\n"
                      "House = \"back { 12: Front | rest: Green }\"\n"
                      "Side = \"back { " +
                      std::string(backM) + ": Green | 8: Bay | rest: Green }\"");
    EXPECT_TRUE(file.has_value());
    return file.has_value()
               ? Place(MakeLots({.mDistrictKind = "test", .mWidthM = 30}), 0, *file, Settings())
               : LotPlacement{};
}

} // namespace

TEST(Placement, KeepsAChurchInTheMiddleOfAWholeBlockWithItsTowerAndArms) {
    const std::optional<RuleFile> file =
        WithPlacement("Lot = \"around { 15: Green | rest: Church }\"");
    ASSERT_TRUE(file.has_value());
    const LotPlacement placed = Place(AmenityLot(kChurch, 80, 100, "test"), 0, *file, Settings());
    EXPECT_EQ(placed.mFootprints.size(), 4U);
    EXPECT_EQ(ChurchPartsOf(placed), 3U);
}

TEST(Placement, LeavesOutAWholeChurchWhenOneOfItsPartsIsTooNearAnotherBuilding) {
    // The church stands in the middle of its piece, so its nearer arm is 9 m from the Front, or
    // 4 m, while its nave is over 6 m away both times.
    const std::array<std::pair<std::string_view, std::size_t>, 2> cases = {{
        {"Lot = \"back { 5: Front | 44: Church | rest: Green }\"", 5U},
        {"Lot = \"back { 5: Front | 34: Church | rest: Green }\"", 1U},
    }};
    for (const auto& [rules, footprints] : cases) {
        const std::optional<RuleFile> file = WithPlacement(rules);
        ASSERT_TRUE(file.has_value());
        const LotPlacement placed =
            Place(AmenityLot(kChurch, 60, 70, "test"), 0, *file, Settings());
        EXPECT_EQ(placed.mFootprints.size(), footprints) << rules;
        // The land of the parts left out stays green.
        EXPECT_NEAR(LandSquareM(placed), 60.0 * 70.0, 0.05) << rules;
    }

    // In the middle, 12 m from the ring around it, it is left out whole too.
    const std::optional<RuleFile> middle =
        WithPlacement("Lot = \"around { 15: Front | rest: Church }\"");
    ASSERT_TRUE(middle.has_value());
    const LotPlacement placed = Place(AmenityLot(kChurch, 80, 100, "test"), 0, *middle, Settings());
    EXPECT_EQ(placed.mFootprints.size(), 4U);
    EXPECT_EQ(ChurchPartsOf(placed), 0U);
}

TEST(Placement, KeepsTheBuildingOfAWholeBlockThatABayStandsNear) {
    // The Bay is placed first, 3 m in front of the Front: it touches nothing, so only it goes.
    const LotPlacement apart = WholeBlockWithBay(
        "Lot = \"back { 5: Green | 2: Street | 3: Green | 12: Front | rest: Green }\"");
    ASSERT_EQ(apart.mFootprints.size(), 1U);
    EXPECT_EQ(apart.mFootprints[0].mPart, BuildingPart::MainBuilding);
    EXPECT_NEAR(LandSquareM(apart), 60.0 * 50.0, 0.01);
}

TEST(Placement, KeepsABayInTheMiddleOfAWholeBlockWithTheBuildingItTouches) {
    // Whichever of the two is placed first.
    for (const std::string_view middle : {"back { 2: Street | 12: Front | rest: Green }",
                                          "back { 12: Front | 2: Street | rest: Green }"}) {
        const LotPlacement placed =
            WholeBlockWithBay("Lot = \"around { 5: Green | rest: Middle }\"\nMiddle = \"" +
                              std::string(middle) + "\"");
        EXPECT_EQ(placed.mFootprints.size(), 2U) << middle;
        EXPECT_EQ(OfPart(placed, BuildingPart::Bay).size(), 1U) << middle;
    }
}

TEST(Placement, BuildsABayThatSharesOnlyTheEndOfAWall) {
    // The last 3 m of the Front's side and the first 3 m of the Bay's, so the middle of neither
    // side lies at the other building.
    const LotPlacement placed = BayBesideFront("9");
    ASSERT_EQ(placed.mFootprints.size(), 2U);
    EXPECT_EQ(placed.mFootprints[1].mPart, BuildingPart::Bay);
    EXPECT_EQ(placed.mFootprints[1].mOutline, RectangleM(10, 9, 13, 17));
    EXPECT_EQ(placed.mFootprints[1].mMainBuilding, 0U);
}

TEST(Placement, LeavesOutABayThatTouchesABuildingOnlyAtACorner) {
    // At the corner exactly, and along 4 grid units, which rounding explains.
    EXPECT_EQ(BayBesideFront("12").mFootprints.size(), 1U);
    EXPECT_EQ(BayBesideFront("11.99609375").mFootprints.size(), 1U);
    // 5 grid units are a stretch of wall.
    EXPECT_EQ(BayBesideFront("11.9951171875").mFootprints.size(), 2U);
}

TEST(Placement, EndsAWallAtAChurchThatLeavesItsPieceAndGoesOnBehindIt) {
    // The church is 26 m wide on a piece 20 m deep. Moved back 1.5 m, it lies 0.5 to 26.5 m from
    // the street, across the wall 1 m from it, whose gate reaches from 28.5 to 31.5 m.
    const std::optional<RuleFile> file =
        WithPlacement("Lot = \"back { 2: Wall | 20: Church | rest: Green }\"");
    ASSERT_TRUE(file.has_value());
    const LotPlacement placed = Place(
        MakeLots({.mDistrictKind = "test", .mWidthM = 60, .mDepthM = 40}), 0, *file, Settings());
    ASSERT_EQ(placed.mFootprints.size(), 4U);
    const Ring& arm = placed.mFootprints[2].mOutline;
    const std::int64_t westGu = std::ranges::min(arm, {}, &GridPoint::mEast).mEast;
    const std::int64_t eastGu = std::ranges::max(arm, {}, &GridPoint::mEast).mEast;
    const std::int64_t northGu = MetresToGu(1.0);
    ASSERT_EQ(placed.mWalls.size(), 3U);
    EXPECT_EQ(placed.mWalls[0].mLine, (std::vector{AtM(0, 1), AtM(28.5, 1)}));
    EXPECT_EQ(placed.mWalls[1].mLine, (std::vector{AtM(31.5, 1), GridPoint{westGu, northGu}}));
    EXPECT_EQ(placed.mWalls[2].mLine, (std::vector{GridPoint{eastGu, northGu}, AtM(60, 1)}));
}
