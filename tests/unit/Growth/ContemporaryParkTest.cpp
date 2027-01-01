#include "Geometry/Grid.hpp"
#include "Geometry/Polygon.hpp"
#include "Layout/BlockSides.hpp"
#include "Layout/Layout.hpp"
#include "Layout/LayoutCheck.hpp"
#include "Layout/LayoutHash.hpp"
#include "Layout/StreetLand.hpp"
#include "Placement/Amenities.hpp"
#include "Placement/AxisTrees.hpp"
#include "Placement/TreePlanter.hpp"
#include "Rules/RuleFile.hpp"
#include "Settlement/SettlementAccess.hpp"
#include "fakes/FakeExecutors.hpp"
#include "fakes/RecordingLogSink.hpp"

#include <CityGrammar/Executor.hpp>
#include <CityGrammar/Result.hpp>
#include <CityGrammar/RuleFiles.hpp>
#include <CityGrammar/Settlement.hpp>
#include <CityGrammar/SettlementSettings.hpp>

#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <format>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

// The park of a Contemporary Phase, made by MakeSettlement (#369): a grown town of 130 of the
// Rank small town with 400 of `apartments`, with 400 of `inner_city` or with 900 Contemporary Main
// Buildings of the kinds the rules choose, and a Settlement that starts with 600 of `apartments`,
// each for 20 seeds, in parts that ctest runs side by side.

using CityGrammar::PhaseSettings;
using CityGrammar::Result;
using CityGrammar::Settlement;
using CityGrammar::SettlementSettings;
using CityGrammar::Detail::AmenityKind;
using CityGrammar::Detail::Block;
using CityGrammar::Detail::Footprint;
using CityGrammar::Detail::GridPoint;
using CityGrammar::Detail::Layout;
using CityGrammar::Detail::Ring;
using CityGrammar::Detail::Rings;
using CityGrammar::Detail::RuleFile;
using CityGrammar::Detail::SidesOfBlock;
using CityGrammar::Detail::Street;
using CityGrammar::Testing::RecordingLogSink;

namespace {

// How many seeds each part makes.
constexpr std::uint64_t kSeedsOfEachPart = 5;

std::vector<std::string_view> BuiltInTexts() {
    std::vector<std::string_view> texts;
    for (const CityGrammar::BuiltInRuleFile& file : CityGrammar::BuiltInRuleFiles()) {
        texts.push_back(file.mText);
    }
    return texts;
}

std::vector<RuleFile> FilesOf(const std::vector<std::string_view>& texts) {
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

// A Settlement of the ticket: a grown town of 130 then a Contemporary Phase, or a Contemporary
// first Phase alone.
struct Example {
    std::string_view mName;
    // Whether it starts with the grown town.
    bool mGrownTown = true;
    std::int64_t mMainBuildings = 0;
    // Empty for the kinds that the rules choose.
    std::string_view mKind;
};

constexpr std::array<Example, 4> kExamples = {{
    {.mName = "apartments", .mGrownTown = true, .mMainBuildings = 400, .mKind = "apartments"},
    {.mName = "inner_city", .mGrownTown = true, .mMainBuildings = 400, .mKind = "inner_city"},
    {.mName = "900", .mGrownTown = true, .mMainBuildings = 900, .mKind = ""},
    {.mName = "starts", .mGrownTown = false, .mMainBuildings = 600, .mKind = "apartments"},
}};

// The settings of `example` for `seed`, with its last Phase when `withLast` is set.
SettlementSettings SettingsOf(const Example& example, std::uint64_t seed, bool withLast = true) {
    SettlementSettings settings{.mSeed = seed};
    if (example.mGrownTown) {
        settings.mPhases.push_back(PhaseSettings{.mEra = "Pre-industrial",
                                                 .mMainBuildings = 130,
                                                 .mDistrictKind = "grown_town",
                                                 .mRank = CityGrammar::Rank::SmallTown});
    }
    if (withLast) {
        PhaseSettings phase{.mEra = "Contemporary", .mMainBuildings = example.mMainBuildings};
        if (!example.mKind.empty()) {
            phase.mDistrictKind = std::string(example.mKind);
        }
        if (!example.mGrownTown) {
            phase.mRank = CityGrammar::Rank::SmallTown;
        }
        settings.mPhases.push_back(std::move(phase));
    }
    return settings;
}

// Whether District `district` of `layout` belongs to Phase `phase`.
bool InPhase(const Layout& layout, std::uint32_t district, std::size_t phase) {
    return district < layout.mDistricts.size() && layout.mDistricts[district].mPhase == phase;
}

// The Blocks of the parks of Phase `phase` of `layout`.
std::vector<std::uint32_t> ParksOf(const Layout& layout, std::size_t phase) {
    std::vector<std::uint32_t> parks;
    for (std::uint32_t i = 0; i < layout.mBlocks.size(); ++i) {
        const Block& block = layout.mBlocks[i];
        if (block.mAmenity == AmenityKind::Park && !block.mPartOf.has_value() &&
            InPhase(layout, block.mDistrict, phase)) {
            parks.push_back(i);
        }
    }
    return parks;
}

// Whether `street` runs within its half width and a metre of the area `area`.
bool StreetAt(const Street& street, const Rings& area) {
    const std::int64_t reachGu = street.mHalfWidthGu + CityGrammar::Detail::MetresToGu(1.0);
    for (const Ring& ring : area) {
        for (std::size_t i = 0; i < ring.size(); ++i) {
            for (std::size_t j = 0; j + 1 < street.mCentreLine.size(); ++j) {
                if (CityGrammar::Detail::SegmentsNearer(ring[i], ring[(i + 1) % ring.size()],
                                                        street.mCentreLine[j],
                                                        street.mCentreLine[j + 1], reachGu)) {
                    return true;
                }
            }
        }
    }
    return false;
}

// What the checks of a part counted.
struct Counts {
    std::size_t mWithPark = 0;
    std::size_t mWithoutPark = 0;
    std::size_t mAxes = 0;
    std::size_t mAxisTrees = 0;
    std::size_t mBlocksAtPark = 0;
    std::size_t mShortPieces = 0;
    std::int64_t mAsked = 0;
    std::int64_t mMade = 0;
};

// Each green axis of the last Phase of `layout` ends on the street along its park, and its trees
// stand at its places and on no other street.
void CheckAxes(const Layout& layout, std::span<const std::uint32_t> parks, Counts& counts) {
    for (std::size_t s = 0; s < layout.mStreets.size(); ++s) {
        const Street& axis = layout.mStreets[s];
        if (!axis.mIsGreenAxis) {
            continue;
        }
        ++counts.mAxes;
        SCOPED_TRACE(std::format("green axis {}", s));
        // One of its ends is a point of another street, at the park.
        bool ends = false;
        for (std::size_t o = 0; o < layout.mStreets.size(); ++o) {
            const Street& other = layout.mStreets[o];
            if (o == s) {
                continue;
            }
            const bool holds = std::ranges::find(other.mCentreLine, axis.mCentreLine.front()) !=
                                   other.mCentreLine.end() ||
                               std::ranges::find(other.mCentreLine, axis.mCentreLine.back()) !=
                                   other.mCentreLine.end();
            for (const std::uint32_t park : parks) {
                ends = ends || (holds && StreetAt(other, layout.mBlocks[park].mArea));
            }
        }
        EXPECT_TRUE(ends) << "the green axis ends on the street along the park";
        // Its trees.
        std::vector<Street> others = layout.mStreets;
        others.erase(others.begin() + static_cast<std::ptrdiff_t>(s));
        const std::optional<Rings> otherLand = CityGrammar::Detail::StreetLand(others);
        ASSERT_TRUE(otherLand.has_value());
        const std::vector<GridPoint> places = CityGrammar::Detail::AxisTreePlaces(axis.mCentreLine);
        for (const CityGrammar::Detail::Tree& tree : layout.mTrees) {
            if (std::ranges::find(places, tree.mPlace) == places.end()) {
                continue;
            }
            ++counts.mAxisTrees;
            EXPECT_FALSE(CityGrammar::Detail::InsideLand(*otherLand, tree.mPlace))
                << "a tree of the axis on another street";
            bool inside = false;
            for (const CityGrammar::Detail::District& district : layout.mDistricts) {
                inside = inside || CityGrammar::Detail::InsideLand(district.mOutline, tree.mPlace);
            }
            EXPECT_TRUE(inside) << "a tree of the axis outside the Districts";
        }
    }
}

// In `apartments`, no two buildings of a Block at a park touch; in `inner_city`, the buildings of
// ShortPiece are counted. That ShortPiece builds the side at the park of every Block can't be
// checked here: the buildings of a whole Block keep 6 m from each other, which leaves out those of
// ShortPiece near the corners, on a short side often all of them, and the piece of a ring owns its
// first corner, where a building of it may lie off the side. ParkFactsTest shows it on a Block made
// by hand.
void CheckBlocksAtPark(const Layout& layout, std::size_t phase, Counts& counts) {
    const std::optional<std::vector<SidesOfBlock>> sides =
        CityGrammar::Detail::FindBlockSides(layout);
    ASSERT_TRUE(sides.has_value());
    for (std::uint32_t b = 0; b < layout.mBlocks.size(); ++b) {
        const Block& block = layout.mBlocks[b];
        if (!(*sides)[b].mAtPark || block.mAmenity.has_value() ||
            !InPhase(layout, block.mDistrict, phase)) {
            continue;
        }
        const std::string& kind = layout.mDistricts[block.mDistrict].mDistrictKind;
        std::vector<const Footprint*> footprints;
        bool amenity = false;
        for (const Footprint& footprint : layout.mFootprints) {
            if (layout.mLots[footprint.mLot].mBlock == b) {
                footprints.push_back(&footprint);
                amenity = amenity || layout.mLots[footprint.mLot].mAmenity.has_value();
            }
        }
        if (amenity || footprints.empty()) {
            continue;
        }
        ++counts.mBlocksAtPark;
        SCOPED_TRACE(std::format("Block {} of {} at a park", b, kind));
        if (kind == "apartments") {
            for (std::size_t i = 0; i < footprints.size(); ++i) {
                for (std::size_t j = i + 1; j < footprints.size(); ++j) {
                    if (footprints[i]->mMainBuilding == footprints[j]->mMainBuilding) {
                        continue;
                    }
                    EXPECT_FALSE(CityGrammar::Detail::RingsNearer(
                        footprints[i]->mOutline, footprints[j]->mOutline,
                        CityGrammar::Detail::kRoundingGu + 1))
                        << "two buildings touch";
                }
            }
        } else if (kind == "inner_city") {
            std::size_t shortPieces = 0;
            for (const Footprint* footprint : footprints) {
                shortPieces += footprint->mPlacedBy.mName == "ShortPiece" ? 1U : 0U;
            }
            counts.mShortPieces += shortPieces;
        }
    }
}

// Makes the Settlements of `example` for the seeds of part `part` and checks each.
void CheckPart(const Example& example, std::uint64_t part) {
    const std::vector<std::string_view> texts = BuiltInTexts();
    const std::vector<RuleFile> files = FilesOf(texts);
    CityGrammar::ThreadPool pool;
    Counts counts;
    const std::uint64_t firstSeed = 1 + (part * kSeedsOfEachPart);
    for (std::uint64_t seed = firstSeed; seed < firstSeed + kSeedsOfEachPart; ++seed) {
        SCOPED_TRACE(std::format("{}, seed {}", example.mName, seed));
        std::optional<Layout> before;
        if (example.mGrownTown) {
            const Result<Settlement> first = CityGrammar::MakeSettlement(
                SettingsOf(example, seed, false), texts, &pool, nullptr);
            ASSERT_TRUE(first.has_value()) << first.error().mMessage;
            before = CityGrammar::Detail::LayoutOf(first.value());
        }
        const SettlementSettings settings = SettingsOf(example, seed);
        RecordingLogSink sink;
        const Result<Settlement> settlement =
            CityGrammar::MakeSettlement(settings, texts, &pool, &sink);
        ASSERT_TRUE(settlement.has_value()) << settlement.error().mMessage;
        const Layout& layout = CityGrammar::Detail::LayoutOf(settlement.value());
        for (const CityGrammar::Detail::LayoutMistake& mistake :
             CityGrammar::Detail::CheckLayout(layout)) {
            ADD_FAILURE() << CityGrammar::Detail::Describe(mistake);
        }
        if (before.has_value()) {
            for (const CityGrammar::Detail::LayoutMistake& mistake :
                 CityGrammar::Detail::CheckOlderPhasesKept(*before, layout)) {
                ADD_FAILURE() << CityGrammar::Detail::Describe(mistake);
            }
        }
        const std::vector<RecordingLogSink::Record> records = sink.Records();
        for (const RecordingLogSink::Record& record : records) {
            EXPECT_NE(record.mLevel, CityGrammar::LogLevel::Error) << record.mMessage;
        }
        // Every Amenity that is due has its place, or the log says why not.
        for (const std::string& mistake : CityGrammar::Detail::CheckAmenities(
                 layout, files, settings, CityGrammar::Testing::AsLogRecords(records))) {
            ADD_FAILURE() << mistake;
        }
        const std::size_t last = layout.mPhases.size() - 1;
        const std::vector<std::uint32_t> parks = ParksOf(layout, last);
        bool due = false;
        for (const auto& amenity : CityGrammar::Detail::DueAmenities(layout, files, settings)) {
            due = due || (amenity.mPhase == last && amenity.mDefinition->mName == "park");
        }
        bool missing = false;
        for (const auto& amenity : CityGrammar::Detail::MissingAmenities(layout, files, settings)) {
            missing = missing || (amenity.mPhase == last && amenity.mName == "park");
        }
        EXPECT_TRUE(due) << "the Phase is due a park";
        // Exactly one park, or none and CheckAmenities found the word in the log.
        EXPECT_TRUE(parks.size() == 1 || (parks.empty() && missing)) << parks.size() << " parks";
        (parks.size() == 1 ? counts.mWithPark : counts.mWithoutPark) += 1;
        CheckAxes(layout, parks, counts);
        CheckBlocksAtPark(layout, last, counts);
        counts.mAsked += layout.mPhases[last].mMainBuildingsAsked;
        counts.mMade += layout.mPhases[last].mMainBuildingsMade;
    }
    std::printf("%s, seeds %llu to %llu: %zu with a park, %zu without, %zu green axes with %zu "
                "trees, %zu Blocks at a park, %zu buildings of ShortPiece, %lld of %lld Main "
                "Buildings made\n",
                std::string(example.mName).c_str(), static_cast<unsigned long long>(firstSeed),
                static_cast<unsigned long long>(firstSeed + kSeedsOfEachPart - 1), counts.mWithPark,
                counts.mWithoutPark, counts.mAxes, counts.mAxisTrees, counts.mBlocksAtPark,
                counts.mShortPieces, static_cast<long long>(counts.mMade),
                static_cast<long long>(counts.mAsked));
    EXPECT_EQ(counts.mWithPark + counts.mWithoutPark, kSeedsOfEachPart);
    // Most find a place, so the checks of the park ran.
    EXPECT_GT(counts.mWithPark, 0U);
    EXPECT_GT(counts.mBlocksAtPark, 0U);
    if (example.mKind == "inner_city") {
        EXPECT_GT(counts.mShortPieces, 0U);
    }
    // Every green axis has trees.
    EXPECT_GE(counts.mAxisTrees, counts.mAxes);
}

} // namespace

TEST(ContemporaryPark, ApartmentsOntoAGrownTownKeepTheChecksForSeeds1To5) {
    CheckPart(kExamples[0], 0);
}
TEST(ContemporaryPark, ApartmentsOntoAGrownTownKeepTheChecksForSeeds6To10) {
    CheckPart(kExamples[0], 1);
}
TEST(ContemporaryPark, ApartmentsOntoAGrownTownKeepTheChecksForSeeds11To15) {
    CheckPart(kExamples[0], 2);
}
TEST(ContemporaryPark, ApartmentsOntoAGrownTownKeepTheChecksForSeeds16To20) {
    CheckPart(kExamples[0], 3);
}
TEST(ContemporaryPark, InnerCityOntoAGrownTownKeepsTheChecksForSeeds1To5) {
    CheckPart(kExamples[1], 0);
}
TEST(ContemporaryPark, InnerCityOntoAGrownTownKeepsTheChecksForSeeds6To10) {
    CheckPart(kExamples[1], 1);
}
TEST(ContemporaryPark, InnerCityOntoAGrownTownKeepsTheChecksForSeeds11To15) {
    CheckPart(kExamples[1], 2);
}
TEST(ContemporaryPark, InnerCityOntoAGrownTownKeepsTheChecksForSeeds16To20) {
    CheckPart(kExamples[1], 3);
}
TEST(ContemporaryPark, NineHundredOntoAGrownTownKeepTheChecksForSeeds1To5) {
    CheckPart(kExamples[2], 0);
}
TEST(ContemporaryPark, NineHundredOntoAGrownTownKeepTheChecksForSeeds6To10) {
    CheckPart(kExamples[2], 1);
}
TEST(ContemporaryPark, NineHundredOntoAGrownTownKeepTheChecksForSeeds11To15) {
    CheckPart(kExamples[2], 2);
}
TEST(ContemporaryPark, NineHundredOntoAGrownTownKeepTheChecksForSeeds16To20) {
    CheckPart(kExamples[2], 3);
}
TEST(ContemporaryPark, ASettlementThatStartsWithApartmentsKeepsTheChecksForSeeds1To5) {
    CheckPart(kExamples[3], 0);
}
TEST(ContemporaryPark, ASettlementThatStartsWithApartmentsKeepsTheChecksForSeeds6To10) {
    CheckPart(kExamples[3], 1);
}
TEST(ContemporaryPark, ASettlementThatStartsWithApartmentsKeepsTheChecksForSeeds11To15) {
    CheckPart(kExamples[3], 2);
}
TEST(ContemporaryPark, ASettlementThatStartsWithApartmentsKeepsTheChecksForSeeds16To20) {
    CheckPart(kExamples[3], 3);
}

// A Phase of 99 Main Buildings gets no park, is due none and the log says nothing of one; one of
// 100 is due one.
TEST(ContemporaryPark, APhaseOf99GetsNoParkAndLogsNothingAndOneOf100IsDueOne) {
    const std::vector<std::string_view> texts = BuiltInTexts();
    const std::vector<RuleFile> files = FilesOf(texts);
    CityGrammar::ThreadPool pool;
    for (const std::int64_t mainBuildings : {99, 100}) {
        SCOPED_TRACE(mainBuildings);
        Example example = kExamples[0];
        example.mMainBuildings = mainBuildings;
        const SettlementSettings settings = SettingsOf(example, 1);
        RecordingLogSink sink;
        const Result<Settlement> settlement =
            CityGrammar::MakeSettlement(settings, texts, &pool, &sink);
        ASSERT_TRUE(settlement.has_value()) << settlement.error().mMessage;
        const Layout& layout = CityGrammar::Detail::LayoutOf(settlement.value());
        bool due = false;
        for (const auto& amenity : CityGrammar::Detail::DueAmenities(layout, files, settings)) {
            due = due || (amenity.mPhase == 1 && amenity.mDefinition->mName == "park");
        }
        bool logged = false;
        for (const RecordingLogSink::Record& record : sink.Records()) {
            logged = logged || record.mMessage.find("park") != std::string::npos;
        }
        if (mainBuildings == 99) {
            EXPECT_FALSE(due);
            EXPECT_TRUE(ParksOf(layout, 1).empty());
            EXPECT_FALSE(logged);
            EXPECT_FALSE(std::ranges::any_of(layout.mStreets,
                                             [](const Street& s) { return s.mIsGreenAxis; }));
        } else {
            EXPECT_TRUE(due);
            EXPECT_TRUE(ParksOf(layout, 1).size() == 1 || logged);
        }
    }
}

// The Settlements of seed 1 come out the same with one thread, with several and with the tasks in
// any order.
TEST(ContemporaryPark, IsTheSameWithOneThreadOrSeveral) {
    const std::vector<std::string_view> texts = BuiltInTexts();
    CityGrammar::ThreadPool one(1);
    CityGrammar::ThreadPool several(8);
    CityGrammar::Testing::ShuffledExecutor shuffled;
    for (const Example& example : kExamples) {
        SCOPED_TRACE(example.mName);
        const SettlementSettings settings = SettingsOf(example, 1);
        std::vector<Layout> layouts;
        for (CityGrammar::Executor* executor :
             std::array<CityGrammar::Executor*, 3>{&one, &several, &shuffled}) {
            const Result<Settlement> settlement =
                CityGrammar::MakeSettlement(settings, texts, executor, nullptr);
            ASSERT_TRUE(settlement.has_value()) << settlement.error().mMessage;
            layouts.push_back(CityGrammar::Detail::LayoutOf(settlement.value()));
        }
        for (const std::string& line :
             CityGrammar::Detail::LayoutDifferences(layouts[0], layouts[1])) {
            ADD_FAILURE() << line;
        }
        for (const std::string& line :
             CityGrammar::Detail::LayoutDifferences(layouts[0], layouts[2])) {
            ADD_FAILURE() << line;
        }
    }
}
