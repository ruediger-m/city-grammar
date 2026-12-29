#include "Lots/Lots.hpp"

#include "Blocks/Blocks.hpp"
#include "Geometry/Clipper.hpp"
#include "Geometry/Grid.hpp"
#include "Geometry/Polygon.hpp"
#include "Geometry/Rings.hpp"
#include "Layout/Layout.hpp"
#include "Layout/LayoutCheck.hpp"
#include "Layout/LayoutHash.hpp"
#include "Layout/Rounding.hpp"
#include "Layout/StreetLand.hpp"
#include "Placement/DistrictPlacement.hpp"
#include "Placement/Placement.hpp"
#include "Plan/DrawLayout.hpp"
#include "Rules/RuleFile.hpp"
#include "fakes/FakeExecutors.hpp"
#include "unit/Blocks/BentNet.hpp"
#include "unit/Placement/HandMadeDistricts.hpp"
#include "unit/Rules/RuleFileChecks.hpp"

#include <CityGrammar/Executor.hpp>
#include <CityGrammar/Plan.hpp>
#include <CityGrammar/Result.hpp>

#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <format>
#include <fstream>
#include <iterator>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

// The Lots step, with the technique `nearest_front` of tests/rules/pre_industrial.toml, on
// Districts and Blocks made by hand.

using CityGrammar::EncodePng;
using CityGrammar::ErrorCode;
using CityGrammar::Executor;
using CityGrammar::PlanImage;
using CityGrammar::RasterisePlan;
using CityGrammar::Result;
using CityGrammar::ThreadPool;
using CityGrammar::Detail::AddBlocks;
using CityGrammar::Detail::AddLots;
using CityGrammar::Detail::AmenityKind;
using CityGrammar::Detail::Boolean;
using CityGrammar::Detail::BooleanAreas;
using CityGrammar::Detail::BooleanOperation;
using CityGrammar::Detail::CheckLayout;
using CityGrammar::Detail::DrawLayout;
using CityGrammar::Detail::Footprint;
using CityGrammar::Detail::GridPoint;
using CityGrammar::Detail::GuToMetres;
using CityGrammar::Detail::HashLayout;
using CityGrammar::Detail::KeptChoice;
using CityGrammar::Detail::kRoundingGu;
using CityGrammar::Detail::Layout;
using CityGrammar::Detail::Locate;
using CityGrammar::Detail::Lot;
using CityGrammar::Detail::MiddleOnLand;
using CityGrammar::Detail::OffsetJoin;
using CityGrammar::Detail::OffsetRings;
using CityGrammar::Detail::OpenLand;
using CityGrammar::Detail::OpenLandKind;
using CityGrammar::Detail::PhaseFacts;
using CityGrammar::Detail::PlaceDistrict;
using CityGrammar::Detail::PlacementSettings;
using CityGrammar::Detail::ReadRuleFile;
using CityGrammar::Detail::Ring;
using CityGrammar::Detail::Rings;
using CityGrammar::Detail::RingSide;
using CityGrammar::Detail::RuleFile;
using CityGrammar::Detail::StreetReach;
using CityGrammar::Detail::TwiceAreaToSquareMetres;
using CityGrammar::Detail::TwiceSignedArea;
using CityGrammar::Testing::RecordingExecutor;
using CityGrammar::Testing::ShuffledExecutor;
using HandMadeDistricts::KindSpec;
using HandMadeDistricts::MakeDistricts;
using HandMadeLots::AtM;
using RuleFileChecks::ReadTestRules;

namespace {

constexpr std::string_view kEra = "Pre-industrial";
constexpr std::uint64_t kSeed = 11;

// The `lots` of the grown town in tests/rules/pre_industrial.toml.
constexpr std::string_view kGrownTownLots =
    "[grown_town.lots]\ntechnique = \"nearest_front\"\nwidth = [ { when = \"use is wide\", do = "
    "14 }, { do = 8.7 } ]\ndepth = 32\nvary = 20\nleftover = \"green\"\n";

// How much a Lot's measured width and depth may differ from the cut, in metres: by rounding to the
// grid, and where its street front cut across a short edge of the Block, which a front drops.
constexpr double kMeasureSlackM = 0.1;

// tests/rules/pre_industrial.toml, with `replace` replaced by `with` once when given.
std::optional<RuleFile> ReadRules(std::string_view replace = {}, std::string_view with = {}) {
    std::string text = ReadTestRules("pre_industrial.toml");
    if (!replace.empty()) {
        const std::size_t at = text.find(replace);
        EXPECT_NE(at, std::string::npos) << replace;
        if (at == std::string::npos) {
            return std::nullopt;
        }
        text.replace(at, replace.size(), with);
    }
    const Result<RuleFile> read = ReadRuleFile(text);
    if (!read.has_value()) {
        ADD_FAILURE() << read.error().mMessage;
        return std::nullopt;
    }
    return read.value();
}

PhaseFacts Facts() {
    return PhaseFacts{.mRank = "small_town", .mRegion = "north", .mMainBuildings = 400.0};
}

// The hand-made Districts, one for each District Kind of the file, with their Blocks and no Lots.
Layout HandMade() {
    const std::array<KindSpec, 3> kinds = {KindSpec{.mDistrictKind = "village",
                                                    .mWidthM = 40,
                                                    .mDepthM = 90,
                                                    .mCount = 4,
                                                    .mWholeWidthM = 120,
                                                    .mWholeDepthM = 80},
                                           KindSpec{.mDistrictKind = "grown_town",
                                                    .mWidthM = 15,
                                                    .mDepthM = 50,
                                                    .mCount = 6,
                                                    .mWholeWidthM = 70,
                                                    .mWholeDepthM = 75},
                                           KindSpec{.mDistrictKind = "planned_town",
                                                    .mWidthM = 12,
                                                    .mDepthM = 40,
                                                    .mCount = 7,
                                                    .mWholeWidthM = 60,
                                                    .mWholeDepthM = 64}};
    Layout layout = MakeDistricts(std::string(kEra), kinds);
    layout.mLots.clear();
    layout.mCentre = AtM(0.0, -300.0);
    return layout;
}

// The bent net of BentNet, its Blocks found, as a District of `kind`.
Layout Bent(std::string_view kind) {
    Layout layout = BentNet::Make(5);
    layout.mPhases[0].mEra = std::string(kEra);
    layout.mDistricts[0].mEra = std::string(kEra);
    layout.mDistricts[0].mDistrictKind = std::string(kind);
    AddBlocks(layout, 0);
    layout.mCentre = AtM(180.0, 180.0);
    return layout;
}

// Cuts every District of `layout` into Lots on `executor`, failing the test on a mistake.
bool CutAll(Layout& layout, const RuleFile& file, Executor* executor = nullptr) {
    for (std::uint32_t district = 0; district < layout.mDistricts.size(); ++district) {
        const Result<void> added = AddLots(layout, district, file, kSeed, Facts(), executor);
        if (!added.has_value()) {
            ADD_FAILURE() << added.error().mMessage;
            return false;
        }
    }
    return true;
}

// The hand-made Layouts the tests check, cut into Lots.
struct CutCase {
    std::string mName;
    Layout mLayout;
};

std::vector<CutCase> CutCases(const RuleFile& file) {
    std::vector<CutCase> cases;
    cases.push_back({.mName = "hand-made Districts", .mLayout = HandMade()});
    for (const std::string_view kind : {"village", "grown_town", "planned_town"}) {
        cases.push_back({.mName = std::format("bent net of {}", kind), .mLayout = Bent(kind)});
    }
    for (CutCase& each : cases) {
        EXPECT_TRUE(CutAll(each.mLayout, file)) << each.mName;
    }
    return cases;
}

// The result of the Choice `name` kept for `lot`, or empty.
std::string KeptWord(const Lot& lot, std::string_view name) {
    for (const KeptChoice& kept : lot.mKeptChoices) {
        if (kept.mChoice == name && std::holds_alternative<std::string>(kept.mResult)) {
            return std::get<std::string>(kept.mResult);
        }
    }
    return {};
}

// The `width` and `depth` of tests/rules/pre_industrial.toml for a Lot of `kind` with `lot`'s
// kept Choices, and its `vary`, as a share.
struct LotValues {
    double mWidthM = 0.0;
    double mDepthM = 0.0;
    double mVary = 0.0;
};

LotValues ValuesOf(std::string_view kind, const Lot& lot) {
    const std::string use = KeptWord(lot, "use");
    if (kind == "village") {
        return use == "farm" ? LotValues{.mWidthM = 32, .mDepthM = 62, .mVary = 0.2}
                             : LotValues{.mWidthM = 16, .mDepthM = 34, .mVary = 0.2};
    }
    if (kind == "grown_town") {
        return {.mWidthM = use == "wide" ? 14 : 8.7, .mDepthM = 32, .mVary = 0.2};
    }
    return {.mWidthM = use == "wide" ? 14 : 7.8, .mDepthM = 32, .mVary = 0.08};
}

// The edges of `ring` whose middle lies on `reach`, each as its two ends.
std::vector<std::pair<GridPoint, GridPoint>> EdgesAtStreet(const Ring& ring, const Rings& reach) {
    std::vector<std::pair<GridPoint, GridPoint>> edges;
    for (std::size_t i = 0; i < ring.size(); ++i) {
        const GridPoint& from = ring[i];
        const GridPoint& to = ring[(i + 1) % ring.size()];
        if (MiddleOnLand(reach, from, to)) {
            edges.emplace_back(from, to);
        }
    }
    return edges;
}

double LengthM(const GridPoint& from, const GridPoint& to) {
    return std::hypot(GuToMetres(to.mEast - from.mEast), GuToMetres(to.mNorth - from.mNorth));
}

// How far `point` lies from the edge from `from` to `to`, in metres: from its nearest point.
double DistanceToEdgeM(const GridPoint& point, const GridPoint& from, const GridPoint& to) {
    const double east = GuToMetres(to.mEast - from.mEast);
    const double north = GuToMetres(to.mNorth - from.mNorth);
    const double pointEast = GuToMetres(point.mEast - from.mEast);
    const double pointNorth = GuToMetres(point.mNorth - from.mNorth);
    const double along = std::clamp(
        ((pointEast * east) + (pointNorth * north)) / ((east * east) + (north * north)), 0.0, 1.0);
    return std::hypot(pointEast - (along * east), pointNorth - (along * north));
}

// Whether nothing of any piece of `area`, the result of a Boolean operation, is left once it is
// shrunk by kRoundingGu, as CheckLayout tells rounding.
bool IsOnlyRounding(const Rings& area) {
    const std::optional<std::vector<Rings>> pieces =
        BooleanAreas(BooleanOperation::Union, area, Rings{});
    EXPECT_TRUE(pieces.has_value());
    return pieces.has_value() && std::ranges::all_of(*pieces, [](const Rings& piece) {
               return CityGrammar::Detail::IsRounding(piece);
           });
}

double AreaSquareM(const Rings& area) {
    return TwiceAreaToSquareMetres(TwiceSignedArea(std::span<const Ring>(area)));
}

double PerimeterM(const Rings& area) {
    double perimeter = 0.0;
    for (const Ring& ring : area) {
        for (std::size_t i = 0; i < ring.size(); ++i) {
            perimeter += LengthM(ring[i], ring[(i + 1) % ring.size()]);
        }
    }
    return perimeter;
}

// The rings of the Lots and of the open land of Block `block`.
Rings LandOfBlock(const Layout& layout, std::uint32_t block) {
    Rings land;
    for (const Lot& lot : layout.mLots) {
        if (lot.mBlock == block) {
            land.insert(land.end(), lot.mArea.begin(), lot.mArea.end());
        }
    }
    for (const OpenLand& open : layout.mOpenLand) {
        if (open.mBlock == block) {
            land.insert(land.end(), open.mArea.begin(), open.mArea.end());
        }
    }
    return land;
}

// Writes `layout` as a Plan to `name` in the tests' output folder.
void WritePlan(const Layout& layout, const std::string& name) {
    const PlanImage image = RasterisePlan(DrawLayout(layout), 1600);
    const Result<std::vector<std::uint8_t>> png = EncodePng(image);
    ASSERT_TRUE(png.has_value());
    std::ofstream out(std::string(CITY_GRAMMAR_TEST_OUTPUT "/") + name, std::ios::binary);
    out.write(reinterpret_cast<const char*>(png->data()),
              static_cast<std::streamsize>(png->size()));
    EXPECT_TRUE(out.good());
}

} // namespace

TEST(Lots, CutsHandMadeDistrictsAndBlocksWithoutAMistake) {
    const std::optional<RuleFile> file = ReadRules();
    ASSERT_TRUE(file.has_value());
    for (const CutCase& each : CutCases(*file)) {
        SCOPED_TRACE(each.mName);
        EXPECT_FALSE(each.mLayout.mLots.empty());
        for (const auto& mistake : CheckLayout(each.mLayout)) {
            ADD_FAILURE() << Describe(mistake);
        }
    }
}

TEST(Lots, LotsDontOverlapAndCoverTheirBlockWithTheGreenLeftover) {
    const std::optional<RuleFile> file = ReadRules();
    ASSERT_TRUE(file.has_value());
    std::size_t blocks = 0;
    for (const CutCase& each : CutCases(*file)) {
        SCOPED_TRACE(each.mName);
        const Layout& layout = each.mLayout;
        // No two pieces of land of a Block overlap by more than rounding.
        std::vector<std::vector<const Rings*>> landOf(layout.mBlocks.size());
        for (const Lot& lot : layout.mLots) {
            landOf[lot.mBlock].push_back(&lot.mArea);
        }
        for (const OpenLand& open : layout.mOpenLand) {
            landOf[open.mBlock].push_back(&open.mArea);
        }
        for (std::uint32_t block = 0; block < layout.mBlocks.size(); ++block) {
            const std::vector<const Rings*>& land = landOf[block];
            double landSquareM = 0.0;
            double edgesM = 0.0;
            for (std::size_t a = 0; a < land.size(); ++a) {
                landSquareM += AreaSquareM(*land[a]);
                edgesM += PerimeterM(*land[a]);
                for (std::size_t b = a + 1; b < land.size(); ++b) {
                    const std::optional<Rings> both =
                        Boolean(BooleanOperation::Intersection, *land[a], *land[b]);
                    ASSERT_TRUE(both.has_value());
                    EXPECT_TRUE(IsOnlyRounding(*both)) << "Block " << block;
                }
            }
            // Together they lie on the Block, and leave no more of it than a band of kRoundingGu
            // along their edges, where rounding parts them.
            const std::optional<Rings> beyond =
                Boolean(BooleanOperation::Difference, LandOfBlock(layout, block),
                        layout.mBlocks[block].mArea);
            ASSERT_TRUE(beyond.has_value());
            EXPECT_TRUE(IsOnlyRounding(*beyond)) << "Block " << block;
            const double blockSquareM = AreaSquareM(layout.mBlocks[block].mArea);
            EXPECT_LE(landSquareM, blockSquareM + (GuToMetres(kRoundingGu) * edgesM))
                << "Block " << block;
            EXPECT_GE(landSquareM, blockSquareM - (GuToMetres(kRoundingGu) * edgesM))
                << "Block " << block;
            ++blocks;
        }
    }
    EXPECT_GT(blocks, 100U);
}

TEST(Lots, KeepsWidthsWithinVaryAndDepthsWithinDepth) {
    const std::optional<RuleFile> file = ReadRules();
    ASSERT_TRUE(file.has_value());
    std::size_t checked = 0;
    for (const CutCase& each : CutCases(*file)) {
        SCOPED_TRACE(each.mName);
        const Layout& layout = each.mLayout;
        const std::optional<Rings> reach = StreetReach(layout);
        ASSERT_TRUE(reach.has_value());
        for (std::size_t i = 0; i < layout.mLots.size(); ++i) {
            const Lot& lot = layout.mLots[i];
            const std::string& kind =
                layout.mDistricts[layout.mBlocks[lot.mBlock].mDistrict].mDistrictKind;
            const LotValues values = ValuesOf(kind, lot);
            double frontM = 0.0;
            for (const auto& [from, to] : EdgesAtStreet(lot.mArea.front(), *reach)) {
                frontM += LengthM(from, to);
            }
            EXPECT_GE(frontM, (values.mWidthM * (1.0 - values.mVary)) - kMeasureSlackM)
                << "Lot " << i;
            EXPECT_LE(frontM, (values.mWidthM * (1.0 + values.mVary)) + kMeasureSlackM)
                << "Lot " << i;
            // Each corner of each ring lies within its depth of one of its Block's edges at a
            // street, of any of the Block's rings.
            std::vector<std::pair<GridPoint, GridPoint>> fronts;
            for (const Ring& ring : layout.mBlocks[lot.mBlock].mArea) {
                std::ranges::copy(EdgesAtStreet(ring, *reach), std::back_inserter(fronts));
            }
            for (const Ring& ring : lot.mArea) {
                for (const GridPoint& point : ring) {
                    double nearestM = 1e9;
                    for (const auto& [from, to] : fronts) {
                        nearestM = std::min(nearestM, DistanceToEdgeM(point, from, to));
                    }
                    EXPECT_LE(nearestM, values.mDepthM + kMeasureSlackM) << "Lot " << i;
                }
            }
            ++checked;
        }
    }
    EXPECT_GT(checked, 200U);
}

TEST(Lots, LeavesTheLandBeyondEveryDepthGreenForTheBlock) {
    const std::optional<RuleFile> file = ReadRules();
    ASSERT_TRUE(file.has_value());
    Layout layout = HandMade();
    const std::size_t openBefore = layout.mOpenLand.size();
    ASSERT_TRUE(CutAll(layout, *file));
    ASSERT_GT(layout.mOpenLand.size(), openBefore);
    for (const OpenLand& open : layout.mOpenLand) {
        EXPECT_EQ(open.mKind, OpenLandKind::Green);
        EXPECT_FALSE(open.mLot.has_value());
        ASSERT_LT(open.mBlock, layout.mBlocks.size());
        const std::optional<Rings> beyond =
            Boolean(BooleanOperation::Difference, open.mArea, layout.mBlocks[open.mBlock].mArea);
        ASSERT_TRUE(beyond.has_value());
        EXPECT_TRUE(IsOnlyRounding(*beyond));
    }
    // The whole Block of the grown town, 70 x 75 m with its streets at the north and west, has its
    // south-east corner, 32 m from both, green.
    const std::uint32_t wholeBlock = 3;
    ASSERT_EQ(layout.mDistricts[layout.mBlocks[wholeBlock].mDistrict].mDistrictKind, "grown_town");
    const Ring& outline = layout.mBlocks[wholeBlock].mArea.front();
    const auto southEast = std::ranges::max_element(
        outline, {}, [](const GridPoint& point) { return point.mEast - point.mNorth; });
    const GridPoint inside{.mEast = southEast->mEast - 1024, .mNorth = southEast->mNorth + 1024};
    EXPECT_TRUE(std::ranges::any_of(layout.mOpenLand, [&](const OpenLand& open) {
        return open.mBlock == wholeBlock && Locate(open.mArea.front(), inside) == RingSide::Inside;
    }));
    EXPECT_TRUE(std::ranges::none_of(layout.mLots, [&](const Lot& lot) {
        return lot.mBlock == wholeBlock && Locate(lot.mArea.front(), inside) != RingSide::Outside;
    }));
}

TEST(Lots, KeepsTheChoicesItRolledAndPlaceDistrictUsesThem) {
    const std::optional<RuleFile> file = ReadRules();
    ASSERT_TRUE(file.has_value());
    Layout layout = HandMade();
    ASSERT_TRUE(CutAll(layout, *file));
    std::size_t farms = 0;
    for (const Lot& lot : layout.mLots) {
        const std::string& kind =
            layout.mDistricts[layout.mBlocks[lot.mBlock].mDistrict].mDistrictKind;
        // `use` is the one Choice that `lots` asks about, in each District Kind.
        ASSERT_EQ(lot.mKeptChoices.size(), 1U);
        const std::string use = KeptWord(lot, "use");
        if (kind == "village") {
            EXPECT_TRUE(use == "farm" || use == "cottage") << use;
            farms += use == "farm" ? 1U : 0U;
        } else {
            EXPECT_TRUE(use == "wide" || use == "narrow") << use;
        }
    }
    EXPECT_GT(farms, 0U);

    // With every kept `use` of the village turned round, Placement builds something else there.
    Layout turned = layout;
    for (Lot& lot : turned.mLots) {
        for (KeptChoice& kept : lot.mKeptChoices) {
            if (std::string* use = std::get_if<std::string>(&kept.mResult)) {
                *use = *use == "farm" ? "cottage" : *use == "cottage" ? "farm" : *use;
            }
        }
    }
    const PlacementSettings settings{
        .mSeed = kSeed,
        .mPhase = 0,
        .mPhaseFacts = {.mRank = "small_town", .mRegion = "north", .mMainBuildings = 400.0},
        .mCentre = layout.mCentre};
    const std::span<const RuleFile> files(&*file, 1);
    ASSERT_TRUE(PlaceDistrict(layout, 0, files, settings, nullptr).has_value());
    ASSERT_TRUE(PlaceDistrict(turned, 0, files, settings, nullptr).has_value());
    EXPECT_FALSE(layout.mFootprints.empty());
    EXPECT_NE(layout.mFootprints, turned.mFootprints);
    for (const auto& mistake : CheckLayout(layout)) {
        ADD_FAILURE() << Describe(mistake);
    }
}

TEST(Lots, LeavesABlockWithAnAmenityUncut) {
    const std::optional<RuleFile> file = ReadRules();
    ASSERT_TRUE(file.has_value());
    Layout layout = Bent("grown_town");
    layout.mBlocks[7].mAmenity = AmenityKind::MarketSquare;
    ASSERT_TRUE(CutAll(layout, *file));
    EXPECT_TRUE(std::ranges::none_of(layout.mLots, [](const Lot& lot) { return lot.mBlock == 7; }));
    EXPECT_TRUE(std::ranges::none_of(layout.mOpenLand,
                                     [](const OpenLand& open) { return open.mBlock == 7; }));
    EXPECT_TRUE(std::ranges::any_of(layout.mLots, [](const Lot& lot) { return lot.mBlock == 8; }));
}

TEST(Lots, GivesTheSameLayoutWithOneAndEightThreadsAndAnyOrder) {
    const std::optional<RuleFile> file = ReadRules();
    ASSERT_TRUE(file.has_value());
    ThreadPool one(1);
    ThreadPool eight(8);
    ShuffledExecutor shuffled(3);
    RecordingExecutor recording(eight);
    for (const std::string_view kind : {"village", "grown_town"}) {
        SCOPED_TRACE(kind);
        Layout expected = Bent(kind);
        ASSERT_TRUE(CutAll(expected, *file, &one));
        for (Executor* executor :
             std::array<Executor*, 4>{nullptr, &eight, &shuffled, &recording}) {
            Layout layout = Bent(kind);
            ASSERT_TRUE(CutAll(layout, *file, executor));
            EXPECT_EQ(layout, expected);
            EXPECT_EQ(HashLayout(layout), HashLayout(expected));
        }
    }
    // One task per Block, and none from inside a task.
    for (const RecordingExecutor::Batch& batch : recording.Batches()) {
        EXPECT_EQ(batch.mTaskCount, 36U);
        EXPECT_TRUE(batch.mEveryTaskRanOnce);
        EXPECT_FALSE(batch.mFromInsideATask);
    }
    EXPECT_EQ(recording.Batches().size(), 2U);
}

TEST(Lots, AddsToTheLayoutWithoutChangingWhatIsThere) {
    const std::optional<RuleFile> file = ReadRules();
    ASSERT_TRUE(file.has_value());
    Layout layout = HandMade();
    ASSERT_TRUE(CutAll(layout, *file));
    const Layout before = layout;
    // Cutting the village again adds its Lots once more, behind the others.
    ASSERT_TRUE(AddLots(layout, 0, *file, kSeed, Facts(), nullptr).has_value());
    EXPECT_TRUE(CheckOlderPhasesKept(before, layout).empty());
    EXPECT_GT(layout.mLots.size(), before.mLots.size());
}

TEST(Lots, ReturnsAMistakeForLeftoverJoinAndCut) {
    for (const std::string_view word : {"join", "cut"}) {
        SCOPED_TRACE(word);
        const std::optional<RuleFile> file =
            ReadRules(kGrownTownLots,
                      std::format("[grown_town.lots]\ntechnique = \"nearest_front\"\nwidth = 9\n"
                                  "depth = 32\nleftover = \"{}\"",
                                  word));
        ASSERT_TRUE(file.has_value());
        Layout layout = Bent("grown_town");
        const Layout before = layout;
        const Result<void> added = AddLots(layout, 0, *file, kSeed, Facts(), nullptr);
        ASSERT_FALSE(added.has_value());
        EXPECT_EQ(added.error().mCode, ErrorCode::OutOfRange);
        EXPECT_NE(added.error().mMessage.find(std::format("\"{}\"", word)), std::string::npos)
            << added.error().mMessage;
        EXPECT_EQ(layout, before);
    }
}

TEST(Lots, ReturnsAMistakeForAnotherTechniqueOrNoLots) {
    const std::array<std::pair<std::optional<RuleFile>, std::string_view>, 2> cases = {{
        {ReadRules("[grown_town.lots]\ntechnique = \"nearest_front\"",
                   "[grown_town.lots]\ntechnique = \"strips\""),
         "the technique strips"},
        {ReadRules(kGrownTownLots, ""), "it has no lots"},
    }};
    for (const auto& [file, words] : cases) {
        SCOPED_TRACE(words);
        ASSERT_TRUE(file.has_value());
        Layout layout = Bent("grown_town");
        const Result<void> added = AddLots(layout, 0, *file, kSeed, Facts(), nullptr);
        ASSERT_FALSE(added.has_value());
        EXPECT_EQ(added.error().mCode, ErrorCode::OutOfRange);
        EXPECT_NE(added.error().mMessage.find(words), std::string::npos) << added.error().mMessage;
        EXPECT_TRUE(layout.mLots.empty());
    }
}

TEST(Lots, ReturnsAMistakeForLotsThatLackOrMisstateAValue) {
    // The `lots` of the grown town with `values` in place of all but the line of its table.
    const auto lotsWith = [](std::string_view values) {
        return std::format("[grown_town.lots]\n{}\n", values);
    };
    const std::array<std::pair<std::string, std::string_view>, 11> cases = {{
        {lotsWith("width = 9\ndepth = 32\nleftover = \"green\""), "name no technique"},
        {lotsWith("technique = [ { when = \"street.main\", do = \"nearest_front\" }, { do = "
                  "\"nearest_front\" } ]\nwidth = 9\ndepth = 32\nleftover = \"green\""),
         "name no technique"},
        {lotsWith("technique = \"nearest_front\"\nwidth = 9\ndepth = 32"),
         "don't say what happens to the leftover"},
        {lotsWith("technique = \"nearest_front\"\ndepth = 32\nleftover = \"green\""),
         "have no width"},
        {lotsWith("technique = \"nearest_front\"\nwidth = 9\nleftover = \"green\""),
         "have no depth"},
        {lotsWith("technique = \"nearest_front\"\nwidth = 0\ndepth = 32\nleftover = \"green\""),
         "The width of the lots"},
        {lotsWith("technique = \"nearest_front\"\nwidth = 9\ndepth = -4\nleftover = \"green\""),
         "The depth of the lots"},
        {lotsWith("technique = \"nearest_front\"\nwidth = 9\ndepth = 32\nvary = 100\n"
                  "leftover = \"green\""),
         "gives no percentage from 0 to below 100"},
        {lotsWith("technique = \"nearest_front\"\nwidth = 9\ndepth = 32\nvary = -1\n"
                  "leftover = \"green\""),
         "gives no percentage from 0 to below 100"},
        {lotsWith("technique = \"nearest_front\"\nwidth = [ { when = \"use is wide\", do = 14 } ]\n"
                  "depth = 32\nleftover = \"green\""),
         "gives no length above 0"},
        {lotsWith("technique = \"nearest_front\"\nwidth = 0.01\ndepth = 32\nleftover = \"green\""),
         "makes more than 10000 Lots"},
    }};
    for (const auto& [lots, words] : cases) {
        SCOPED_TRACE(lots);
        const std::optional<RuleFile> file = ReadRules(kGrownTownLots, lots);
        ASSERT_TRUE(file.has_value());
        Layout layout = Bent("grown_town");
        const Layout before = layout;
        const Result<void> added = AddLots(layout, 0, *file, kSeed, Facts(), nullptr);
        ASSERT_FALSE(added.has_value());
        EXPECT_EQ(added.error().mCode, ErrorCode::OutOfRange);
        EXPECT_NE(added.error().mMessage.find(words), std::string::npos) << added.error().mMessage;
        EXPECT_EQ(layout, before);
    }
}

TEST(Lots, ReturnsAMistakeForADistrictOfAnotherEraOrDistrictKind) {
    const std::optional<RuleFile> file = ReadRules();
    ASSERT_TRUE(file.has_value());
    Layout otherEra = Bent("grown_town");
    otherEra.mDistricts[0].mEra = "Contemporary";
    Layout otherKind = Bent("harbour");
    const std::array<std::pair<Layout*, std::string_view>, 2> cases = {{
        {&otherEra, "is of the Era Contemporary, not of the Era Pre-industrial"},
        {&otherKind, "is of the District Kind harbour, which the Rule File"},
    }};
    for (const auto& [layout, words] : cases) {
        SCOPED_TRACE(words);
        const Layout before = *layout;
        const Result<void> added = AddLots(*layout, 0, *file, kSeed, Facts(), nullptr);
        ASSERT_FALSE(added.has_value());
        EXPECT_EQ(added.error().mCode, ErrorCode::OutOfRange);
        EXPECT_NE(added.error().mMessage.find(words), std::string::npos) << added.error().mMessage;
        EXPECT_EQ(*layout, before);
    }
}

TEST(Lots, DrawsAPlanOfHandMadeBlocksCutIntoLots) {
    const std::optional<RuleFile> file = ReadRules();
    ASSERT_TRUE(file.has_value());
    Layout handMade = HandMade();
    Layout bent = Bent("grown_town");
    WritePlan(handMade, "lots-hand-made-before.png");
    WritePlan(bent, "lots-bent-net-before.png");
    ASSERT_TRUE(CutAll(handMade, *file));
    ASSERT_TRUE(CutAll(bent, *file));
    WritePlan(handMade, "lots-hand-made-after.png");
    WritePlan(bent, "lots-bent-net-after.png");
}
