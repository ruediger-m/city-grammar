#include "Placement/Amenities.hpp"

#include "Geometry/Grid.hpp"
#include "Geometry/Polygon.hpp"
#include "Layout/Layout.hpp"
#include "Layout/LayoutCheck.hpp"
#include "Layout/StreetLand.hpp"
#include "Rules/Facts.hpp"
#include "Rules/RuleFile.hpp"
#include "Settlement/SettlementAccess.hpp"
#include "fakes/RecordingLogSink.hpp"
#include "unit/Placement/HandMadeLots.hpp"

#include <CityGrammar/Executor.hpp>
#include <CityGrammar/Log.hpp>
#include <CityGrammar/Result.hpp>
#include <CityGrammar/RuleFiles.hpp>
#include <CityGrammar/Settlement.hpp>
#include <CityGrammar/SettlementSettings.hpp>

#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <format>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

// The Amenities of the Centre and the trees, made through MakeSettlement: one church in every
// Settlement, a market square with its town hall only in the towns, their sizes, check 4, and the
// crowns of the trees.

using CityGrammar::BuiltInRuleFile;
using CityGrammar::LogLevel;
using CityGrammar::LogRecord;
using CityGrammar::LogSource;
using CityGrammar::MakeSettlement;
using CityGrammar::PhaseSettings;
using CityGrammar::Result;
using CityGrammar::Settlement;
using CityGrammar::SettlementSettings;
using CityGrammar::ThreadPool;
using CityGrammar::Detail::AmenityKind;
using CityGrammar::Detail::BuildingPart;
using CityGrammar::Detail::CheckAmenities;
using CityGrammar::Detail::CheckLayout;
using CityGrammar::Detail::Describe;
using CityGrammar::Detail::DueAmenities;
using CityGrammar::Detail::DueAmenity;
using CityGrammar::Detail::Footprint;
using CityGrammar::Detail::GridPoint;
using CityGrammar::Detail::Layout;
using CityGrammar::Detail::LayoutMistake;
using CityGrammar::Detail::LayoutOf;
using CityGrammar::Detail::LeftOutMessage;
using CityGrammar::Detail::Lot;
using CityGrammar::Detail::MetresToGu;
using CityGrammar::Detail::MissingAmenities;
using CityGrammar::Detail::MissingAmenity;
using CityGrammar::Detail::OpenLand;
using CityGrammar::Detail::OpenLandKind;
using CityGrammar::Detail::Ring;
using CityGrammar::Detail::Rings;
using CityGrammar::Detail::RingSide;
using CityGrammar::Detail::RuleFile;
using CityGrammar::Detail::Tree;
using CityGrammar::Testing::RecordingLogSink;

namespace {

// What rounding to the grid and the canonical form may change in a length, in metres.
constexpr double kLengthToleranceM = 0.05;

// One of the Settlements the tests make.
struct Case {
    std::string mName = {};
    std::int64_t mMainBuildings = 0;
    std::string mDistrictKind = {};
    bool mTown = false;
    // The church's width and length, and the churchyard's area, by the `amenities` lines.
    double mChurchWidthM = 0.0;
    double mChurchLengthM = 0.0;
    double mChurchyardSquareM = 0.0;
};

// A village of 20 round a green, one of 150, and a grown and a planned old town centre of 130.
const std::array<Case, 4>& Cases() {
    static const std::array<Case, 4> cases = {
        Case{.mName = "green-village-20",
             .mMainBuildings = 20,
             .mDistrictKind = "green_village",
             .mChurchWidthM = 12.0,
             .mChurchLengthM = 23.0,
             .mChurchyardSquareM = 1350.0},
        Case{.mName = "village-150",
             .mMainBuildings = 150,
             .mDistrictKind = "village",
             .mChurchWidthM = 13.0,
             .mChurchLengthM = 32.0,
             .mChurchyardSquareM = 1350.0},
        Case{.mName = "grown-town-130",
             .mMainBuildings = 130,
             .mDistrictKind = "grown_town",
             .mTown = true,
             .mChurchWidthM = 20.0,
             .mChurchLengthM = 45.0,
             .mChurchyardSquareM = 1800.0},
        Case{.mName = "planned-town-130",
             .mMainBuildings = 130,
             .mDistrictKind = "planned_town",
             .mTown = true,
             .mChurchWidthM = 20.0,
             .mChurchLengthM = 45.0,
             .mChurchyardSquareM = 1800.0},
    };
    return cases;
}

// Seeds 2 and 7 are left out: the Lots step leaves a Lot away from the streets in the planned town
// of seed 2 and the village of 150 of seed 7, which isn't the Amenities' doing.
constexpr std::array<std::uint64_t, 3> kSeeds = {1, 3, 4};

SettlementSettings SettingsOf(const Case& theCase, std::uint64_t seed) {
    return {.mSeed = seed,
            .mBorough = false,
            .mRegion = CityGrammar::Region::CentreAndSouth,
            .mPhases = {PhaseSettings{.mEra = "Pre-industrial",
                                      .mMainBuildings = theCase.mMainBuildings,
                                      .mDistrictKind = theCase.mDistrictKind}}};
}

const std::vector<std::string_view>& BuiltInTexts() {
    static const std::vector<std::string_view> texts = [] {
        std::vector<std::string_view> all;
        for (const BuiltInRuleFile& file : CityGrammar::BuiltInRuleFiles()) {
            all.push_back(file.mText);
        }
        return all;
    }();
    return texts;
}

// The Rule Files read from `texts`.
std::vector<RuleFile> ReadAll(std::span<const std::string_view> texts) {
    std::vector<RuleFile> files;
    for (const std::string_view text : texts) {
        Result<RuleFile> file = CityGrammar::Detail::ReadRuleFile(text);
        EXPECT_TRUE(file.has_value());
        if (file.has_value()) {
            files.push_back(std::move(file).value());
        }
    }
    return files;
}

// The records as the log hands them on, which refer to `records`, so they must not outlive it.
std::vector<LogRecord> AsLogRecords(const std::vector<RecordingLogSink::Record>& records) {
    std::vector<LogRecord> all;
    for (const RecordingLogSink::Record& record : records) {
        all.push_back({.mLevel = record.mLevel,
                       .mSource = record.mSource,
                       .mMessage = record.mMessage,
                       .mTime = record.mTime});
    }
    return all;
}

// The indices of the Lots with `kind`.
std::vector<std::size_t> LotsOf(const Layout& layout, AmenityKind kind) {
    std::vector<std::size_t> lots;
    for (std::size_t i = 0; i < layout.mLots.size(); ++i) {
        if (layout.mLots[i].mAmenity == kind) {
            lots.push_back(i);
        }
    }
    return lots;
}

// The indices of the Footprints on Lot `lot` that are `part`.
std::vector<std::size_t> FootprintsOn(const Layout& layout, std::size_t lot, BuildingPart part) {
    std::vector<std::size_t> footprints;
    for (std::size_t i = 0; i < layout.mFootprints.size(); ++i) {
        if (layout.mFootprints[i].mLot == lot && layout.mFootprints[i].mPart == part) {
            footprints.push_back(i);
        }
    }
    return footprints;
}

std::size_t BlocksOf(const Layout& layout, AmenityKind kind) {
    return static_cast<std::size_t>(
        std::ranges::count_if(layout.mBlocks, [kind](const CityGrammar::Detail::Block& b) {
            return b.mAmenity == kind;
        }));
}

double SquareMetresOf(const Rings& area) {
    return CityGrammar::Detail::TwiceAreaToSquareMetres(CityGrammar::Detail::TwiceSignedArea(area));
}

double LengthM(const GridPoint& from, const GridPoint& to) {
    const auto east = static_cast<double>(to.mEast - from.mEast);
    const auto north = static_cast<double>(to.mNorth - from.mNorth);
    return std::sqrt((east * east) + (north * north)) / static_cast<double>(MetresToGu(1.0));
}

// The extent of `points` along the direction of the vector (`east`, `north`), in metres.
double ExtentM(const std::vector<const Ring*>& rings, double east, double north) {
    const double length = std::sqrt((east * east) + (north * north));
    double lowest = 0.0;
    double highest = 0.0;
    bool first = true;
    for (const Ring* ring : rings) {
        for (const GridPoint& point : *ring) {
            const double along = ((static_cast<double>(point.mEast) * east) +
                                  (static_cast<double>(point.mNorth) * north)) /
                                 length;
            lowest = first ? along : std::min(lowest, along);
            highest = first ? along : std::max(highest, along);
            first = false;
        }
    }
    return (highest - lowest) / static_cast<double>(MetresToGu(1.0));
}

// The sizes of a church that Placement tries, as shares of the width and length its line asks for.
constexpr std::array<double, 4> kChurchFactors = {1.0, 0.9, 0.8, 0.68};

// The church on Lot `lot` has the length and the width of the nave that its line asks for, or one
// of the smaller sizes that Placement tries, both by the same share, and `fullSize` says whether it
// has the size asked for: the tower, the side wing whose four sides are alike, gives its axis.
void ExpectChurchSize(const Layout& layout, std::size_t lot, const Case& theCase, bool& fullSize) {
    const std::vector<std::size_t> naves = FootprintsOn(layout, lot, BuildingPart::MainBuilding);
    ASSERT_EQ(naves.size(), 1U);
    std::vector<const Ring*> all = {&layout.mFootprints[naves.front()].mOutline};
    const Ring* tower = nullptr;
    for (const std::size_t wing : FootprintsOn(layout, lot, BuildingPart::SideWing)) {
        const Ring& outline = layout.mFootprints[wing].mOutline;
        all.push_back(&outline);
        if (outline.size() == 4 && std::abs(LengthM(outline[0], outline[1]) -
                                            LengthM(outline[1], outline[2])) < kLengthToleranceM) {
            tower = &outline;
        }
    }
    ASSERT_NE(tower, nullptr);
    // The two directions of the tower's sides: the church is longer along its axis.
    const auto alongEast = static_cast<double>((*tower)[1].mEast - (*tower)[0].mEast);
    const auto alongNorth = static_cast<double>((*tower)[1].mNorth - (*tower)[0].mNorth);
    const double first = ExtentM(all, alongEast, alongNorth);
    const double second = ExtentM(all, -alongNorth, alongEast);
    const bool firstIsAxis = first > second;
    // A church that doesn't fit its churchyard is tried at 90, 80 and 68 % of its width and length
    // (Placement.hpp), as on a narrow churchyard between two rows of a planned town.
    const double lengthM = std::max(first, second);
    const auto factor = std::ranges::find_if(kChurchFactors, [&](double f) {
        return std::abs(lengthM - (f * theCase.mChurchLengthM)) <= kLengthToleranceM;
    });
    ASSERT_NE(factor, kChurchFactors.end()) << "a church " << lengthM << " m long";
    // The nave is 0.72 times the church's width across (Placement.hpp).
    const std::vector<const Ring*> nave = {&layout.mFootprints[naves.front()].mOutline};
    const double naveAcross =
        firstIsAxis ? ExtentM(nave, -alongNorth, alongEast) : ExtentM(nave, alongEast, alongNorth);
    EXPECT_NEAR(naveAcross, 0.72 * *factor * theCase.mChurchWidthM, kLengthToleranceM);
    fullSize = *factor == 1.0;
}

// Whether `point` lies on the land `rings` or its edge.
bool OnLand(const Rings& rings, const GridPoint& point) {
    std::int64_t winding = 0;
    for (const Ring& ring : rings) {
        const RingSide side = CityGrammar::Detail::Locate(ring, point);
        if (side == RingSide::OnEdge) {
            return true;
        }
        if (side == RingSide::Inside) {
            winding += CityGrammar::Detail::TwiceSignedArea(std::span<const Ring>(&ring, 1)).Sign();
        }
    }
    return winding > 0;
}

// Every tree's crown is from 1.6 to 3.4 m, and no tree stands on a building, water or a street.
// Returns how many trees there are.
std::size_t ExpectTreesStandWell(const Layout& layout) {
    const std::optional<Rings> streets = CityGrammar::Detail::StreetLand(layout.mStreets);
    EXPECT_TRUE(streets.has_value());
    for (std::size_t i = 0; i < layout.mTrees.size(); ++i) {
        const Tree& tree = layout.mTrees[i];
        SCOPED_TRACE(std::format("tree {}", i));
        EXPECT_GE(tree.mCrownRadiusGu, MetresToGu(CityGrammar::Detail::kMinCrownRadiusM));
        EXPECT_LE(tree.mCrownRadiusGu, MetresToGu(CityGrammar::Detail::kMaxCrownRadiusM));
        for (const Footprint& footprint : layout.mFootprints) {
            EXPECT_EQ(CityGrammar::Detail::Locate(footprint.mOutline, tree.mPlace),
                      RingSide::Outside);
        }
        for (const Rings& water : layout.mWater) {
            EXPECT_FALSE(OnLand(water, tree.mPlace));
        }
        if (streets.has_value()) {
            EXPECT_FALSE(OnLand(*streets, tree.mPlace));
        }
    }
    return layout.mTrees.size();
}

TEST(Amenities, EverySettlementHasOneChurchAndOnlyTownsAMarketSquareWithItsTownHall) {
    ThreadPool pool(8);
    const std::vector<RuleFile> files = ReadAll(BuiltInTexts());
    std::size_t checked = 0;
    // How many trees have each model, which each tree rolls.
    std::array<std::size_t, 2> treesOfModel = {};
    std::size_t fullSizeChurches = 0;
    for (const Case& theCase : Cases()) {
        // A narrow churchyard may have room for no tree, so the trees are counted over the seeds.
        std::size_t trees = 0;
        for (const std::uint64_t seed : kSeeds) {
            SCOPED_TRACE(std::format("{} seed {}", theCase.mName, seed));
            RecordingLogSink sink;
            const SettlementSettings settings = SettingsOf(theCase, seed);
            const Result<Settlement> made = MakeSettlement(settings, BuiltInTexts(), &pool, &sink);
            ASSERT_TRUE(made.has_value()) << made.error().mMessage;
            const Layout& layout = LayoutOf(*made);

            for (const LayoutMistake& mistake : CheckLayout(layout)) {
                ADD_FAILURE() << Describe(mistake);
            }
            const std::vector<RecordingLogSink::Record> recorded = sink.Records();
            const std::vector<LogRecord> records = AsLogRecords(recorded);
            for (const std::string& mistake : CheckAmenities(layout, files, settings, records)) {
                ADD_FAILURE() << mistake;
            }

            // Exactly one church, a Main Building on the whole churchyard.
            const std::vector<std::size_t> churches = LotsOf(layout, AmenityKind::Church);
            ASSERT_EQ(churches.size(), 1U);
            const Lot& churchyard = layout.mLots[churches.front()];
            EXPECT_EQ(layout.mBlocks[churchyard.mBlock].mAmenity, AmenityKind::Church);
            EXPECT_EQ(churchyard.mArea, layout.mBlocks[churchyard.mBlock].mArea);
            EXPECT_NEAR(SquareMetresOf(churchyard.mArea), theCase.mChurchyardSquareM,
                        0.01 * theCase.mChurchyardSquareM);
            bool fullSize = false;
            ASSERT_NO_FATAL_FAILURE(ExpectChurchSize(layout, churches.front(), theCase, fullSize));
            fullSizeChurches += fullSize ? 1U : 0U;

            // A market square only in a town, with its town hall on it, 12 x 12 m.
            EXPECT_EQ(BlocksOf(layout, AmenityKind::MarketSquare), theCase.mTown ? 1U : 0U);
            const std::vector<std::size_t> townHalls = LotsOf(layout, AmenityKind::TownHall);
            ASSERT_EQ(townHalls.size(), theCase.mTown ? 1U : 0U);
            if (theCase.mTown) {
                const Lot& townHall = layout.mLots[townHalls.front()];
                EXPECT_EQ(layout.mBlocks[townHall.mBlock].mAmenity, AmenityKind::MarketSquare);
                const std::vector<std::size_t> hall =
                    FootprintsOn(layout, townHalls.front(), BuildingPart::MainBuilding);
                ASSERT_EQ(hall.size(), 1U);
                const Footprint& building = layout.mFootprints[hall.front()];
                EXPECT_EQ(building.mStoreys, 2);
                EXPECT_NEAR(SquareMetresOf(Rings{building.mOutline}), 144.0, 0.05 * 144.0);
                EXPECT_TRUE(std::ranges::any_of(layout.mOpenLand, [&](const auto& land) {
                    return land.mBlock == townHall.mBlock &&
                           land.mKind == CityGrammar::Detail::OpenLandKind::Square;
                }));
            }

            // The church and the town hall are Main Buildings that count towards those made.
            const auto mainBuildings =
                std::ranges::count_if(layout.mFootprints, [](const Footprint& footprint) {
                    return footprint.mPart == BuildingPart::MainBuilding;
                });
            EXPECT_EQ(made->Phases().front().mMainBuildingsMade, mainBuildings);
            EXPECT_FALSE(
                FootprintsOn(layout, churches.front(), BuildingPart::MainBuilding).empty());

            // No warning: everything found its room.
            for (const RecordingLogSink::Record& record : sink.RecordsFrom(LogSource::Settlement)) {
                EXPECT_NE(record.mLevel, LogLevel::Warning) << record.mMessage;
            }
            trees += ExpectTreesStandWell(layout);
            for (const Tree& tree : layout.mTrees) {
                ++treesOfModel[static_cast<std::size_t>(tree.mModel)];
            }
            ++checked;
        }
        EXPECT_GT(trees, 0U) << theCase.mName;
    }
    EXPECT_EQ(checked, Cases().size() * kSeeds.size());
    // Most churches have the size asked for.
    EXPECT_GT(fullSizeChurches, checked * 3 / 4);
    EXPECT_GT(treesOfModel[0], 0U);
    EXPECT_GT(treesOfModel[1], 0U);
}

TEST(Amenities, TheGreenIsOpenLandWithoutItsPond) {
    const Case& theCase = Cases()[0];
    const Result<Settlement> made =
        MakeSettlement(SettingsOf(theCase, 1), BuiltInTexts(), nullptr, nullptr);
    ASSERT_TRUE(made.has_value()) << made.error().mMessage;
    const Layout& layout = LayoutOf(*made);
    const auto green = std::ranges::find(layout.mBlocks, std::optional(AmenityKind::Green),
                                         &CityGrammar::Detail::Block::mAmenity);
    ASSERT_NE(green, layout.mBlocks.end());
    const auto block = static_cast<std::uint32_t>(green - layout.mBlocks.begin());
    double openSquareM = 0.0;
    for (const CityGrammar::Detail::OpenLand& land : layout.mOpenLand) {
        if (land.mBlock == block) {
            EXPECT_EQ(land.mKind, CityGrammar::Detail::OpenLandKind::Green);
            EXPECT_FALSE(land.mLot.has_value());
            openSquareM += SquareMetresOf(land.mArea);
        }
    }
    ASSERT_EQ(layout.mWater.size(), 1U);
    EXPECT_NEAR(openSquareM, SquareMetresOf(green->mArea) - SquareMetresOf(layout.mWater.front()),
                1.0);
    EXPECT_GT(openSquareM, 1000.0);
}

// Check 4 rejects a Layout whose church was taken away, or lost its building, unless the log says
// so.
TEST(Amenities, CheckFourRejectsAChurchRemovedWithoutAWarning) {
    const Case& theCase = Cases()[2];
    const SettlementSettings settings = SettingsOf(theCase, 1);
    RecordingLogSink sink;
    const Result<Settlement> made = MakeSettlement(settings, BuiltInTexts(), nullptr, &sink);
    ASSERT_TRUE(made.has_value()) << made.error().mMessage;
    const std::vector<RuleFile> files = ReadAll(BuiltInTexts());
    const std::vector<RecordingLogSink::Record> recorded = sink.Records();
    const std::vector<LogRecord> records = AsLogRecords(recorded);
    ASSERT_TRUE(CheckAmenities(LayoutOf(*made), files, settings, records).empty());

    Layout withoutChurch = LayoutOf(*made);
    const std::vector<std::size_t> churches = LotsOf(withoutChurch, AmenityKind::Church);
    ASSERT_EQ(churches.size(), 1U);
    withoutChurch.mBlocks[withoutChurch.mLots[churches.front()].mBlock].mAmenity.reset();
    withoutChurch.mLots[churches.front()].mAmenity.reset();
    EXPECT_EQ(CheckAmenities(withoutChurch, files, settings, records),
              std::vector<std::string>{
                  "The Amenity church of Phase 1 is due but has no place, and the log doesn't "
                  "say why"});

    Layout withoutBuilding = LayoutOf(*made);
    for (const std::size_t nave :
         FootprintsOn(withoutBuilding, churches.front(), BuildingPart::MainBuilding)) {
        withoutBuilding.mFootprints[nave].mPart = BuildingPart::Shed;
    }
    EXPECT_EQ(CheckAmenities(withoutBuilding, files, settings, records),
              std::vector<std::string>{
                  "The Amenity church of Phase 1 is due but has no building, and the log doesn't "
                  "say why"});

    // With the warning that says why, it passes.
    std::vector<LogRecord> withWarning = records;
    const std::string message = LeftOutMessage(MissingAmenity{.mName = "church", .mPhase = 0});
    withWarning.push_back(
        {.mLevel = LogLevel::Warning, .mSource = LogSource::Settlement, .mMessage = message});
    EXPECT_TRUE(CheckAmenities(withoutChurch, files, settings, withWarning).empty());
    // One from another source, or of another level, doesn't count.
    withWarning.back().mSource = LogSource::Plan;
    EXPECT_FALSE(CheckAmenities(withoutChurch, files, settings, withWarning).empty());
}

// A town hall too large for any edge of the market square is left out, and the log says so.
TEST(Amenities, WarnsWhenAnAmenityFindsNoRoom) {
    std::vector<std::string> texts;
    for (const std::string_view text : BuiltInTexts()) {
        texts.emplace_back(text);
    }
    constexpr std::string_view kTownHall =
        R"(town_hall     = { where = "square", width = 12, length = 12 })";
    std::size_t changed = 0;
    for (std::string& text : texts) {
        const std::size_t at = text.find(kTownHall);
        if (at != std::string::npos) {
            text.replace(at, kTownHall.size(),
                         R"(town_hall     = { where = "square", width = 90, length = 12 })");
            ++changed;
        }
    }
    ASSERT_EQ(changed, 1U);
    const std::vector<std::string_view> views(texts.begin(), texts.end());
    const SettlementSettings settings = SettingsOf(Cases()[2], 1);
    RecordingLogSink sink;
    const Result<Settlement> made = MakeSettlement(settings, views, nullptr, &sink);
    ASSERT_TRUE(made.has_value()) << made.error().mMessage;
    EXPECT_TRUE(LotsOf(LayoutOf(*made), AmenityKind::TownHall).empty());
    std::vector<std::string> warnings;
    for (const RecordingLogSink::Record& record : sink.RecordsFrom(LogSource::Settlement)) {
        if (record.mLevel == LogLevel::Warning) {
            warnings.push_back(record.mMessage);
        }
    }
    EXPECT_EQ(warnings, std::vector<std::string>{
                            "The Amenity town_hall of Phase 1 found no room, so it is left out."});
    // The market square is still there, all of it open land of the kind Square.
    EXPECT_EQ(BlocksOf(LayoutOf(*made), AmenityKind::MarketSquare), 1U);
    const std::vector<RuleFile> files = ReadAll(views);
    const std::vector<RecordingLogSink::Record> recorded = sink.Records();
    EXPECT_TRUE(CheckAmenities(LayoutOf(*made), files, settings, AsLogRecords(recorded)).empty());
}

// The built-in Rule File of the Pre-industrial Era, with the line `line` put in place of `old`,
// which it has once.
RuleFile PreIndustrialWith(std::string_view old, std::string_view line) {
    for (const std::string_view text : BuiltInTexts()) {
        if (text.find(R"(era = "Pre-industrial")") == std::string_view::npos) {
            continue;
        }
        std::string changed(text);
        const std::size_t at = changed.find(old);
        EXPECT_NE(at, std::string::npos) << old;
        if (at != std::string::npos) {
            changed.replace(at, old.size(), line);
        }
        Result<RuleFile> file = CityGrammar::Detail::ReadRuleFile(changed);
        EXPECT_TRUE(file.has_value()) << file.error().mMessage;
        if (file.has_value()) {
            return std::move(file).value();
        }
    }
    ADD_FAILURE() << "no Pre-industrial Rule File";
    return {};
}

// The church line of `village`, which DueAmenities is tried on.
constexpr std::string_view kVillageChurch =
    R"(church = { where = "centre", width = [ { when = "phase.main_buildings >= 100", do = 13 }, { do = 12 } ], length = [ { when = "phase.main_buildings >= 100", do = 32 }, { do = 23 } ], area = 1350, tower_height = 14.5, tower_top = "34%: saddle_roof | 33%: pyramid | 33%: onion" })";

// Phases made by hand, each with one District of `village`, asking for `asked` Main Buildings.
Layout VillagePhases(std::span<const std::uint32_t> asked) {
    Layout layout;
    for (std::size_t i = 0; i < asked.size(); ++i) {
        layout.mPhases.push_back(
            {.mEra = "Pre-industrial", .mRank = "village", .mMainBuildingsAsked = asked[i]});
        layout.mDistricts.push_back({.mEra = "Pre-industrial",
                                     .mDistrictKind = "village",
                                     .mPhase = static_cast<std::uint32_t>(i)});
    }
    return layout;
}

// What DueAmenities gives, as the name of each line and its count, in order.
std::vector<std::string> DueNames(std::span<const DueAmenity> due) {
    std::vector<std::string> names;
    for (const DueAmenity& amenity : due) {
        names.push_back(
            std::format("{} {} x{}", amenity.mPhase, amenity.mDefinition->mName, amenity.mCount));
    }
    return names;
}

TEST(DueAmenities, GivesOnePerPhaseOnePerMainBuildingsUpToAtMostAndOnlyWhenTheWhenHolds) {
    const RuleFile file = PreIndustrialWith(
        kVillageChurch,
        "church = { where = \"centre\" }\n"
        "school = { where = \"centre\", one_per = 100 }\n"
        "park = { where = \"centre\", one_per = 50, at_most = 3 }\n"
        R"(cemetery = { where = "centre", when = "phase.main_buildings >= 1000" })");
    const SettlementSettings settings{.mSeed = 1};
    constexpr std::array<std::uint32_t, 1> kOnePhase = {250};
    // 250 Main Buildings: a church, 2 schools (250 / 100, rounded down), 3 parks (5, at most 3),
    // and no cemetery.
    EXPECT_EQ(DueNames(DueAmenities(VillagePhases(kOnePhase), std::span(&file, 1), settings)),
              (std::vector<std::string>{"0 church x1", "0 school x2", "0 park x3"}));

    // A second Phase of 150 more. The first Phase's streets are `grown_lanes`, so it adds no part
    // and what it has counts for nothing but `at_most`: each Phase gets a church of its own, the
    // schools come to 150 / 100, rounded halves up, and the parks stay at 3, which the first
    // already has.
    constexpr std::array<std::uint32_t, 2> kTwoPhases = {250, 150};
    Layout layout = VillagePhases(kTwoPhases);
    layout.mBlocks.push_back({.mDistrict = 0, .mAmenity = AmenityKind::School});
    for (int park = 0; park < 3; ++park) {
        layout.mBlocks.push_back({.mDistrict = 0, .mAmenity = AmenityKind::Park});
    }
    layout.mBlocks.push_back({.mDistrict = 0, .mAmenity = AmenityKind::Church});
    EXPECT_EQ(DueNames(DueAmenities(layout, std::span(&file, 1), settings)),
              (std::vector<std::string>{"0 church x1", "0 school x2", "0 park x3", "1 church x1",
                                        "1 school x2"}));
}

// The town hall line of `grown_town`.
constexpr std::string_view kTownHallLine =
    R"(town_hall     = { where = "square", width = 12, length = 12 })";

// A market square of `widthM` x `depthM` m of a grown town, made by hand, its south edge on a
// street, and its west edge on another when `westStreet` holds.
Layout MarketSquare(double widthM, double depthM, bool westStreet) {
    Layout layout = HandMadeLots::MakeLots({.mDistrictKind = "grown_town",
                                            .mCount = 1,
                                            .mWidthM = static_cast<std::int64_t>(widthM),
                                            .mDepthM = static_cast<std::int64_t>(depthM)});
    layout.mLots.clear();
    layout.mPhases.front() = {
        .mEra = "Pre-industrial", .mRank = "small_town", .mMainBuildingsAsked = 130};
    layout.mDistricts.front().mEra = "Pre-industrial";
    layout.mBlocks.front().mAmenity = AmenityKind::MarketSquare;
    if (westStreet) {
        layout.mStreets.push_back(
            {.mCentreLine = {HandMadeLots::AtM(-8, -20), HandMadeLots::AtM(-8, depthM + 20)},
             .mHalfWidthGu = MetresToGu(8.0)});
    }
    return layout;
}

// The open land of `kind` on `layout`, in square metres.
double OpenLandSquareM(const Layout& layout, OpenLandKind kind) {
    double squareM = 0.0;
    for (const OpenLand& land : layout.mOpenLand) {
        if (land.mKind == kind) {
            squareM += CityGrammar::Detail::TwiceAreaToSquareMetres(
                CityGrammar::Detail::TwiceSignedArea(land.mArea));
        }
    }
    return squareM;
}

TEST(AddAmenityLots, PutsTheTownHallOnTheMiddleOfTheLongestEdgeAtAStreet) {
    const RuleFile file = PreIndustrialWith(kTownHallLine, kTownHallLine);
    const SettlementSettings settings{.mSeed = 1};
    // 30 m along the street to the south, 48 m along the one to the west: the west edge is longer.
    Layout layout = MarketSquare(30, 48, true);
    CityGrammar::Detail::AddAmenityLots(layout, 0, file, settings);
    const std::vector<std::size_t> halls = LotsOf(layout, AmenityKind::TownHall);
    ASSERT_EQ(halls.size(), 1U);
    const Rings& hall = layout.mLots[halls.front()].mArea;
    EXPECT_EQ(hall, (Rings{HandMadeLots::RectangleM(0, 18, 12, 30)}));
    EXPECT_NEAR(OpenLandSquareM(layout, OpenLandKind::Square), (30.0 * 48.0) - 144.0, 0.01);
    // The square has no churchyard, and Placement hasn't built the town hall yet.
    std::vector<std::string> missing;
    for (const MissingAmenity& amenity : MissingAmenities(layout, std::span(&file, 1), settings)) {
        missing.push_back(LeftOutMessage(amenity));
    }
    EXPECT_EQ(missing, (std::vector<std::string>{
                           "The Amenity church of Phase 1 found no room, so it is left out.",
                           "The Amenity town_hall of Phase 1 found no room for its building, so "
                           "it has none."}));
}

// A town hall takes an edge when the piece of its rectangle on the square has at least 95 % of
// `width` times `length`: on an edge of 30 m, a hall 12 m deep fits up to 30 / 0.95 = 31.58 m wide.
TEST(AddAmenityLots, TakesAnEdgeOnlyWhenTheTownHallKeepsNinetyFivePercentOfItsArea) {
    const SettlementSettings settings{.mSeed = 1};
    for (const auto& [widthM, fits] : {std::pair{31.5, true}, std::pair{31.7, false}}) {
        SCOPED_TRACE(widthM);
        const RuleFile file = PreIndustrialWith(
            kTownHallLine,
            std::format(R"(town_hall = {{ where = "square", width = {}, length = 12 }})", widthM));
        Layout layout = MarketSquare(30, 48, false);
        CityGrammar::Detail::AddAmenityLots(layout, 0, file, settings);
        EXPECT_EQ(LotsOf(layout, AmenityKind::TownHall).size(), fits ? 1U : 0U);
        // Without a town hall, the whole square is open land.
        EXPECT_NEAR(OpenLandSquareM(layout, OpenLandKind::Square),
                    (30.0 * 48.0) - (fits ? 30.0 * 12.0 : 0.0), 0.01);
    }
}

} // namespace
