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
#include "unit/Lots/LotChecks.hpp"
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
#include <ranges>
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
using CityGrammar::Detail::Describe;
using CityGrammar::Detail::DrawLayout;
using CityGrammar::Detail::Footprint;
using CityGrammar::Detail::GridPoint;
using CityGrammar::Detail::GuToMetres;
using CityGrammar::Detail::HashLayout;
using CityGrammar::Detail::KeptChoice;
using CityGrammar::Detail::kRoundingGu;
using CityGrammar::Detail::Layout;
using CityGrammar::Detail::LayoutMistake;
using CityGrammar::Detail::Locate;
using CityGrammar::Detail::Lot;
using CityGrammar::Detail::MetresToGu;
using CityGrammar::Detail::MiddleOnLand;
using CityGrammar::Detail::OffsetJoin;
using CityGrammar::Detail::OffsetRings;
using CityGrammar::Detail::OpenLand;
using CityGrammar::Detail::OpenLandKind;
using CityGrammar::Detail::Path;
using CityGrammar::Detail::PhaseFacts;
using CityGrammar::Detail::PlaceDistrict;
using CityGrammar::Detail::PlacementSettings;
using CityGrammar::Detail::ReadRuleFile;
using CityGrammar::Detail::Ring;
using CityGrammar::Detail::Rings;
using CityGrammar::Detail::RingSide;
using CityGrammar::Detail::RuleFile;
using CityGrammar::Detail::Street;
using CityGrammar::Detail::StreetReach;
using CityGrammar::Detail::TwiceAreaToSquareMetres;
using CityGrammar::Detail::TwiceSignedArea;
using CityGrammar::Testing::RecordingExecutor;
using CityGrammar::Testing::ShuffledExecutor;
using HandMadeDistricts::KindSpec;
using HandMadeDistricts::MakeDistricts;
using HandMadeLots::AtM;
using LotChecks::EdgesAtStreet;
using LotChecks::ExpectNoMistake;
using LotChecks::IsOnlyRounding;
using LotChecks::LengthM;
using LotChecks::LotsTileTheirBlocks;
using LotChecks::WritePlan;
using RuleFileChecks::ReadTestRules;

namespace {

constexpr std::string_view kEra = "Pre-industrial";
constexpr std::uint64_t kSeed = 11;

// The `lots` of the grown town in tests/rules/pre_industrial.toml.
constexpr std::string_view kGrownTownLots =
    "[grown_town.lots]\ntechnique = \"nearest_front\"\nwidth = [ { when = \"use is wide\", do = "
    "14 }, { do = 8.7 } ]\ndepth = 32\nvary = 20\ncorner_width = [ { when = \"street.main\", do = "
    "9 "
    "}, { do = 8 } ]\nleftover = \"green\"\n";

// How much a Lot's measured width and depth may differ from the cut, in metres: by rounding to the
// grid, and where its street front cut across a short edge of the Block, which a front drops.
constexpr double kMeasureSlackM = 0.1;

// tests/rules/pre_industrial.toml, with `replace` replaced by `with` once when given, and then
// `alsoReplace` by `alsoWith`.
std::optional<RuleFile> ReadRules(std::string_view replace = {}, std::string_view with = {},
                                  std::string_view alsoReplace = {},
                                  std::string_view alsoWith = {}) {
    std::string text = ReadTestRules("pre_industrial.toml");
    for (const auto& [from, to] : {std::pair{replace, with}, {alsoReplace, alsoWith}}) {
        if (from.empty()) {
            continue;
        }
        const std::size_t at = text.find(from);
        EXPECT_NE(at, std::string::npos) << from;
        if (at == std::string::npos) {
            return std::nullopt;
        }
        text.replace(at, from.size(), to);
    }
    const Result<RuleFile> read = ReadRuleFile(text);
    if (!read.has_value()) {
        ADD_FAILURE() << read.error().mMessage;
        return std::nullopt;
    }
    return read.value();
}

// tests/rules/pre_industrial.toml without its three `corner_width`, so without corner Lots: its
// Lots are cut as they were before there were any.
std::optional<RuleFile> ReadRulesWithoutCornerLots() {
    std::string text = ReadTestRules("pre_industrial.toml");
    std::size_t removed = 0;
    for (std::size_t at = text.find("\ncorner_width"); at != std::string::npos;
         at = text.find("\ncorner_width", at)) {
        text.erase(at + 1, text.find('\n', at + 1) - at);
        ++removed;
    }
    EXPECT_EQ(removed, 3U);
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

// The bent net of BentNet for `net`, its Blocks found, as a District of `kind`.
Layout Bent(std::string_view kind, std::uint64_t net = 5) {
    return BentNet::District(kEra, kind, net);
}

// Half the width of the streets of the hand-made Blocks below, in metres.
constexpr double kHalfWidthM = 4.0;

// A District of `kind` inside `outline`, with `streets` and its Blocks found.
Layout OneDistrict(std::string_view kind, Ring outline, std::vector<Street> streets) {
    Layout layout;
    layout.mPhases.push_back({.mEra = std::string(kEra)});
    layout.mDistricts.push_back({.mOutline = {std::move(outline)},
                                 .mEra = std::string(kEra),
                                 .mDistrictKind = std::string(kind)});
    layout.mStreets = std::move(streets);
    AddBlocks(layout, 0);
    return layout;
}

// A District of the grown town inside `outline`, with `streets` and its Blocks found.
Layout GrownTown(Ring outline, std::vector<Street> streets) {
    return OneDistrict("grown_town", std::move(outline), std::move(streets));
}

// One Block of `kind` inside a street that runs all round `outline`, a Main Street when `main`.
// The Block is `outline` shrunk by kHalfWidthM.
Layout RoundStreet(std::string_view kind, const Ring& outline, bool main = false) {
    Path around = outline;
    around.push_back(outline.front());
    return OneDistrict(kind, outline,
                       {Street{.mCentreLine = std::move(around),
                               .mHalfWidthGu = MetresToGu(kHalfWidthM),
                               .mIsMainStreet = main}});
}

// One Block, `widthM` along a Main Street at its south and `depthM` deep. The street front runs
// from west to east, from AtM(0, kHalfWidthM). With `northToo`, a street that isn't a Main Street
// runs along its north.
Layout OnOneStreet(double widthM, double depthM, bool northToo = false) {
    const double northM = kHalfWidthM + depthM + (northToo ? kHalfWidthM : 0.0);
    std::vector<Street> streets = {Street{.mCentreLine = {AtM(0.0, 0.0), AtM(widthM, 0.0)},
                                          .mHalfWidthGu = MetresToGu(kHalfWidthM),
                                          .mIsMainStreet = true}};
    if (northToo) {
        streets.push_back(Street{.mCentreLine = {AtM(0.0, northM), AtM(widthM, northM)},
                                 .mHalfWidthGu = MetresToGu(kHalfWidthM)});
    }
    return GrownTown({AtM(0.0, 0.0), AtM(widthM, 0.0), AtM(widthM, northM), AtM(0.0, northM)},
                     std::move(streets));
}

// The rules with `values` in the `lots` of the grown town, between its technique and leftover.
std::optional<RuleFile> GrownTownWith(std::string_view values) {
    return ReadRules(kGrownTownLots,
                     std::format("[grown_town.lots]\ntechnique = \"nearest_front\"\n{}\n"
                                 "leftover = \"green\"\n",
                                 values));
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

// How long the edges of `area` at a street are together, in metres.
double FrontM(const Rings& area, const Rings& reach) {
    double frontM = 0.0;
    for (const Ring& ring : area) {
        for (const auto& [from, to] : EdgesAtStreet(ring, reach)) {
            frontM += LengthM(from, to);
        }
    }
    return frontM;
}

// The widths and depths of the Lots of a Block of OnOneStreet, from west to east: those of their
// bounds, since each is a rectangle.
struct SizeM {
    double mWidthM = 0.0;
    double mDepthM = 0.0;
};

std::vector<SizeM> SizesOf(const Layout& layout) {
    std::vector<std::pair<std::int64_t, SizeM>> sizes;
    for (const Lot& lot : layout.mLots) {
        const auto [west, east] =
            std::ranges::minmax(lot.mArea.front() | std::views::transform(&GridPoint::mEast));
        const auto [south, north] =
            std::ranges::minmax(lot.mArea.front() | std::views::transform(&GridPoint::mNorth));
        sizes.emplace_back(
            west, SizeM{.mWidthM = GuToMetres(east - west), .mDepthM = GuToMetres(north - south)});
    }
    std::ranges::sort(sizes, {}, &std::pair<std::int64_t, SizeM>::first);
    std::vector<SizeM> inOrder;
    for (const auto& [west, size] : sizes) {
        inOrder.push_back(size);
    }
    return inOrder;
}

// The length of the longest needle of `ring`, or slit into it, in metres: where it turns back on
// itself by less than about 1 degree, the shorter of the two edges there.
double LongestNeedleM(const Ring& ring) {
    double longestM = 0.0;
    for (std::size_t i = 0; i < ring.size(); ++i) {
        const GridPoint& before = ring[i];
        const GridPoint& tip = ring[(i + 1) % ring.size()];
        const GridPoint& after = ring[(i + 2) % ring.size()];
        const double inM = LengthM(before, tip);
        const double outM = LengthM(tip, after);
        const double dot =
            (GuToMetres(tip.mEast - before.mEast) * GuToMetres(after.mEast - tip.mEast)) +
            (GuToMetres(tip.mNorth - before.mNorth) * GuToMetres(after.mNorth - tip.mNorth));
        if (dot < -0.9999 * inM * outM) {
            longestM = std::max(longestM, std::min(inM, outM));
        }
    }
    return longestM;
}

// The widest Lot of `kind` in tests/rules/pre_industrial.toml, in metres: its widest `width` grown
// by `vary`.
double WidestM(std::string_view kind) {
    if (kind == "village") {
        return 32.0 * 1.2;
    }
    return kind == "grown_town" ? 14.0 * 1.2 : 14.0 * 1.08;
}

// Whether `lot` is a corner Lot: an edge of its outer ring at a street, and one that follows it
// along the same run of edges at a street, each at least 1 m long, turn by more than 45 degrees
// towards the Lot.
bool IsCornerLot(const Lot& lot, const Rings& reach) {
    const Ring& ring = lot.mArea.front();
    const std::size_t count = ring.size();
    const auto atStreet = [&](std::size_t edge) {
        return MiddleOnLand(reach, ring[edge], ring[(edge + 1) % count]);
    };
    const auto direction = [&](std::size_t edge) {
        const GridPoint& from = ring[edge];
        const GridPoint& to = ring[(edge + 1) % count];
        return std::pair{GuToMetres(to.mEast - from.mEast), GuToMetres(to.mNorth - from.mNorth)};
    };
    const auto longEnough = [&](std::size_t edge) {
        return LengthM(ring[edge], ring[(edge + 1) % count]) >= 1.0;
    };
    for (std::size_t first = 0; first < count; ++first) {
        if (!atStreet(first) || !longEnough(first)) {
            continue;
        }
        const auto [aEast, aNorth] = direction(first);
        for (std::size_t step = 1; step < count && atStreet((first + step) % count); ++step) {
            const std::size_t second = (first + step) % count;
            if (!longEnough(second)) {
                continue;
            }
            const auto [bEast, bNorth] = direction(second);
            const double cross = (aEast * bNorth) - (aNorth * bEast);
            const double dot = (aEast * bEast) + (aNorth * bNorth);
            if (cross > 0.0 && cross > dot) {
                return true;
            }
        }
    }
    return false;
}

// The corner Lots of `layout`.
std::vector<const Lot*> CornerLots(const Layout& layout) {
    const std::optional<Rings> reach = StreetReach(layout);
    EXPECT_TRUE(reach.has_value());
    std::vector<const Lot*> corners;
    for (const Lot& lot : layout.mLots) {
        if (reach.has_value() && IsCornerLot(lot, *reach)) {
            corners.push_back(&lot);
        }
    }
    return corners;
}

} // namespace

TEST(Lots, CutsHandMadeDistrictsAndBlocksWithoutAMistake) {
    const std::optional<RuleFile> file = ReadRules();
    ASSERT_TRUE(file.has_value());
    for (const CutCase& each : CutCases(*file)) {
        SCOPED_TRACE(each.mName);
        EXPECT_FALSE(each.mLayout.mLots.empty());
        ExpectNoMistake(each.mLayout);
    }
}

// A Block whose south side bends by 1 m, so that two edges of one street front, and the Lots on
// them, claim land from the same Lot at its east.
TEST(Lots, LeavesNoNeedleBetweenTwoLotsThatTakeLandFromAThird) {
    const std::optional<RuleFile> file = GrownTownWith("width = 10\ndepth = 32");
    ASSERT_TRUE(file.has_value());
    const Ring outline = {AtM(0.0, 0.0), AtM(30.0, -1.0), AtM(60.0, 0.0), AtM(63.0, 60.0),
                          AtM(0.0, 60.0)};
    Path around = outline;
    around.push_back(outline.front());
    Layout layout = GrownTown(outline, {Street{.mCentreLine = std::move(around),
                                               .mHalfWidthGu = MetresToGu(kHalfWidthM)}});
    ASSERT_TRUE(CutAll(layout, *file));
    EXPECT_GT(layout.mLots.size(), 15U);
    for (std::size_t i = 0; i < layout.mLots.size(); ++i) {
        for (const Ring& ring : layout.mLots[i].mArea) {
            EXPECT_LT(LongestNeedleM(ring), kMeasureSlackM) << "Lot " << i;
        }
    }
    // The measure finds a needle of 7 m on a square of 10 m.
    EXPECT_NEAR(LongestNeedleM({AtM(0.0, 0.0), AtM(10.0, 0.0), AtM(10.0, 5.0), AtM(17.0, 5.0),
                                AtM(10.0, 5.004), AtM(10.0, 10.0), AtM(0.0, 10.0)}),
                7.0, 0.01);
}

namespace {

// A Block with a front of 16 m along a street at its south, from AtM(4, 0) to AtM(20, 0), and one
// of 14 m along a Main Street that starts at AtM(22, 1) and runs north-north-east. A short edge
// between them lies at neither street, so the two fronts end there.
Layout FrontRoundTheCorner() {
    // The direction of the Main Street, and the normal out of the Block.
    const double alongEast = 1.0 / std::sqrt(5.0);
    const double alongNorth = 2.0 / std::sqrt(5.0);
    const double outEast = alongNorth;
    const double outNorth = -alongEast;
    const double endEastM = 22.0 + (14.0 * alongEast);
    const double endNorthM = 1.0 + (14.0 * alongNorth);
    const Ring outline = {AtM(4.0, 0.0),   AtM(20.0, 0.0), AtM(22.0, 1.0), AtM(endEastM, endNorthM),
                          AtM(28.0, 44.0), AtM(4.0, 44.0)};
    const double offEastM = kHalfWidthM * outEast;
    const double offNorthM = kHalfWidthM * outNorth;
    // The Main Street runs on for 20 m beyond the Block, and a third street leads from there round
    // to the west end of the south street, far from the Block, so that they make one network.
    const GridPoint beyond =
        AtM(endEastM + offEastM + (20.0 * alongEast), endNorthM + offNorthM + (20.0 * alongNorth));
    const double beyondNorthM = GuToMetres(beyond.mNorth);
    return GrownTown(
        outline, {Street{.mCentreLine = {AtM(4.0, -kHalfWidthM), AtM(20.0, -kHalfWidthM)},
                         .mHalfWidthGu = MetresToGu(kHalfWidthM)},
                  Street{.mCentreLine = {AtM(22.0 + offEastM, 1.0 + offNorthM),
                                         AtM(endEastM + offEastM, endNorthM + offNorthM), beyond},
                         .mHalfWidthGu = MetresToGu(kHalfWidthM),
                         .mIsMainStreet = true},
                  Street{.mCentreLine = {beyond, AtM(70.0, beyondNorthM), AtM(70.0, -50.0),
                                         AtM(-10.0, -50.0), AtM(-10.0, -kHalfWidthM),
                                         AtM(4.0, -kHalfWidthM)},
                         .mHalfWidthGu = MetresToGu(kHalfWidthM)}});
}

// The Lot of `layout` that `point` lies inside, or nullptr.
const Lot* LotAt(const Layout& layout, const GridPoint& point) {
    const auto found = std::ranges::find_if(layout.mLots, [&](const Lot& lot) {
        return Locate(lot.mArea.front(), point) == RingSide::Inside;
    });
    return found == layout.mLots.end() ? nullptr : &*found;
}

} // namespace

// The Lot of the Main Street in FrontRoundTheCorner is 14 m wide and 40 m deep. Its land is
// nearer to its own front than to the south one across the middle of the east Lot of the south
// front, which falls into a front at the street and a larger back. The east Lot keeps its front,
// and the back becomes leftover.
TEST(Lots, KeepsThePartAtTheStreetOfALotThatANeighbourCutsInTwo) {
    const std::optional<RuleFile> file = GrownTownWith(
        "width = [ { when = \"street.main\", do = 14 }, { do = 8 } ]\ndepth = 40\nvary = 5");
    ASSERT_TRUE(file.has_value());
    Layout layout = FrontRoundTheCorner();
    ASSERT_EQ(layout.mBlocks.size(), 1U);
    ASSERT_TRUE(CutAll(layout, *file));
    WritePlan(layout, "lots-cut-in-two.png");
    EXPECT_EQ(layout.mLots.size(), 3U);
    const std::optional<Rings> reach = StreetReach(layout);
    ASSERT_TRUE(reach.has_value());
    // The east Lot of the south front holds its front, not its back.
    const Lot* east = LotAt(layout, AtM(19.0, 1.0));
    ASSERT_NE(east, nullptr);
    EXPECT_EQ(LotAt(layout, AtM(16.0, 34.0)), nullptr);
    EXPECT_GT(FrontM(east->mArea, *reach), 7.0);
    // Between the two lies the land the Main Street's Lot takes.
    const Lot* main = LotAt(layout, AtM(18.0, 12.0));
    ASSERT_NE(main, nullptr);
    EXPECT_NE(main, east);
    // The back is leftover, green.
    EXPECT_TRUE(std::ranges::any_of(layout.mOpenLand, [](const OpenLand& open) {
        return Locate(open.mArea.front(), AtM(16.0, 34.0)) == RingSide::Inside;
    }));
    ExpectNoMistake(layout);
}

// On nets where rounding once left Lots whose rings met themselves: RoundingTest has two of them.
TEST(Lots, CutsManyBentNetsIntoLotsWithSimpleRings) {
    const std::array<std::pair<std::optional<RuleFile>, std::size_t>, 2> files = {{
        {ReadRulesWithoutCornerLots(), 3'000},
        // Each corner Lot takes the land of two or three Lots without them.
        {ReadRules(), 2'500},
    }};
    for (const auto& [file, least] : files) {
        ASSERT_TRUE(file.has_value());
        std::size_t lots = 0;
        for (const auto& [kind, net] :
             std::array<std::pair<std::string_view, std::uint64_t>, 6>{{{"village", 10},
                                                                        {"village", 19},
                                                                        {"village", 33},
                                                                        {"grown_town", 2},
                                                                        {"grown_town", 117},
                                                                        {"planned_town", 127}}}) {
            SCOPED_TRACE(std::format("net {} of {}, at least {} Lots", net, kind, least));
            Layout layout = Bent(kind, net);
            ASSERT_TRUE(CutAll(layout, *file));
            ExpectNoMistake(layout);
            for (const Lot& lot : layout.mLots) {
                for (const Ring& ring : lot.mArea) {
                    EXPECT_LT(LongestNeedleM(ring), 0.5);
                }
            }
            lots += layout.mLots.size();
        }
        EXPECT_GT(lots, least);
    }
}

TEST(Lots, LotsDontOverlapAndCoverTheirBlockWithTheGreenLeftover) {
    for (const bool cornerLots : {false, true}) {
        SCOPED_TRACE(cornerLots ? "with corner Lots" : "without corner Lots");
        const std::optional<RuleFile> file =
            cornerLots ? ReadRules() : ReadRulesWithoutCornerLots();
        ASSERT_TRUE(file.has_value());
        std::size_t blocks = 0;
        for (const CutCase& each : CutCases(*file)) {
            SCOPED_TRACE(each.mName);
            const Layout& layout = each.mLayout;
            blocks += LotsTileTheirBlocks(layout);
            const std::optional<Rings> reach = StreetReach(layout);
            ASSERT_TRUE(reach.has_value());
            for (const OpenLand& open : layout.mOpenLand) {
                const std::string& kind =
                    layout.mDistricts[layout.mBlocks[open.mBlock].mDistrict].mDistrictKind;
                // Without corner Lots, every street front here is long enough for its Lots to
                // fill it, so no green lies along a street. With them, a rest of a side between
                // them can be too short for that, and what no width fills is shorter than a Lot.
                EXPECT_LE(FrontM(open.mArea, *reach), cornerLots ? WidestM(kind) : kMeasureSlackM)
                    << "Block " << open.mBlock;
            }
        }
        EXPECT_GT(blocks, 100U);
    }
}

TEST(Lots, KeepsWidthsWithinVaryAndDepthsWithinDepth) {
    for (const bool cornerLots : {false, true}) {
        SCOPED_TRACE(cornerLots ? "with corner Lots" : "without corner Lots");
        const std::optional<RuleFile> file =
            cornerLots ? ReadRules() : ReadRulesWithoutCornerLots();
        ASSERT_TRUE(file.has_value());
        std::size_t checked = 0;
        std::size_t corners = 0;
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
                // A corner Lot takes `corner_width` along each street instead, as the tests of
                // corner Lots below check.
                if (cornerLots && IsCornerLot(lot, *reach)) {
                    ++corners;
                } else {
                    double frontM = 0.0;
                    for (const auto& [from, to] : EdgesAtStreet(lot.mArea.front(), *reach)) {
                        frontM += LengthM(from, to);
                    }
                    EXPECT_GE(frontM, (values.mWidthM * (1.0 - values.mVary)) - kMeasureSlackM)
                        << "Lot " << i;
                    EXPECT_LE(frontM, (values.mWidthM * (1.0 + values.mVary)) + kMeasureSlackM)
                        << "Lot " << i;
                }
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
        EXPECT_EQ(corners > 100U, cornerLots) << corners;
    }
}

// `vary` is strict: 32 m wide Lots that vary by 20 % are 25.6 m to 38.4 m wide. One fills a front
// of up to 38.4 m, and two fill one from 51.2 m. In between, and below 25.6 m, `leftover` takes the
// land along the rest of the front.
TEST(Lots, LeavesTheFrontThatNoWidthWithinVaryFillsToTheLeftover) {
    const std::optional<RuleFile> file = GrownTownWith("width = 32\ndepth = 32\nvary = 20");
    ASSERT_TRUE(file.has_value());
    struct FrontCase {
        double mFrontM = 0.0;
        std::vector<double> mWidthsM = {};
        double mGreenM = 0.0;
    };
    const std::array<FrontCase, 6> cases = {
        {{.mFrontM = 25.5, .mGreenM = 25.5},
         {.mFrontM = 25.7, .mWidthsM = {25.7}},
         {.mFrontM = 38.3, .mWidthsM = {38.3}},
         {.mFrontM = 38.5, .mWidthsM = {38.4}, .mGreenM = 0.1},
         {.mFrontM = 45.0, .mWidthsM = {38.4}, .mGreenM = 6.6},
         {.mFrontM = 51.0, .mWidthsM = {38.4}, .mGreenM = 12.6}}};
    for (const FrontCase& each : cases) {
        SCOPED_TRACE(each.mFrontM);
        Layout layout = OnOneStreet(each.mFrontM, 32.0);
        ASSERT_TRUE(CutAll(layout, *file));
        const std::vector<SizeM> sizes = SizesOf(layout);
        ASSERT_EQ(sizes.size(), each.mWidthsM.size());
        for (std::size_t i = 0; i < sizes.size(); ++i) {
            EXPECT_NEAR(sizes[i].mWidthM, each.mWidthsM[i], 0.01);
        }
        const std::optional<Rings> reach = StreetReach(layout);
        ASSERT_TRUE(reach.has_value());
        double greenM = 0.0;
        for (const OpenLand& open : layout.mOpenLand) {
            greenM += FrontM(open.mArea, *reach);
        }
        EXPECT_NEAR(greenM, each.mGreenM, 0.01);
    }
    Layout two = OnOneStreet(51.3, 32.0);
    ASSERT_TRUE(CutAll(two, *file));
    EXPECT_EQ(two.mLots.size(), 2U);
    EXPECT_TRUE(two.mOpenLand.empty());
}

TEST(Lots, RollsAWidthOfItsOwnForEachLotAndReachesItsDepth) {
    const std::optional<RuleFile> file = GrownTownWith("width = 10\ndepth = 32\nvary = 20");
    ASSERT_TRUE(file.has_value());
    Layout layout = OnOneStreet(200.0, 50.0);
    ASSERT_TRUE(CutAll(layout, *file));
    const std::vector<SizeM> sizes = SizesOf(layout);
    ASSERT_GE(sizes.size(), 17U);
    double lowestM = sizes.front().mWidthM;
    double highestM = lowestM;
    for (std::size_t i = 0; i < sizes.size(); ++i) {
        EXPECT_NEAR(sizes[i].mDepthM, 32.0, 0.01) << "Lot " << i;
        lowestM = std::min(lowestM, sizes[i].mWidthM);
        highestM = std::max(highestM, sizes[i].mWidthM);
    }
    // They use most of the range from 8 m to 12 m.
    EXPECT_GE(lowestM, 7.99);
    EXPECT_LE(highestM, 12.01);
    EXPECT_GT(highestM - lowestM, 2.0);
}

// Lots of 10 m whose facts are taken 32 m from the Centre or nearer, and of 20 m beyond. The Centre
// is where the front starts, so the facts of the first four Lots are taken at 4, 14, 24 and 34 m.
TEST(Lots, TakesTheFactsOfALotFourMetresAfterItsStart) {
    const std::optional<RuleFile> file = GrownTownWith(
        "width = [ { when = \"centre.distance <= 32\", do = 10 }, { do = 20 } ]\ndepth = 32");
    ASSERT_TRUE(file.has_value());
    Layout layout = OnOneStreet(110.0, 40.0);
    // Away from (0, 0), so that a distance from there would show.
    for (Ring& ring : layout.mBlocks[0].mArea) {
        for (GridPoint& point : ring) {
            point.mEast += MetresToGu(500.0);
        }
    }
    for (GridPoint& point : layout.mStreets[0].mCentreLine) {
        point.mEast += MetresToGu(500.0);
    }
    layout.mCentre = AtM(500.0, kHalfWidthM);
    ASSERT_TRUE(CutAll(layout, *file));
    const std::vector<SizeM> sizes = SizesOf(layout);
    const std::array<double, 7> expectedM = {10.0, 10.0, 10.0, 20.0, 20.0, 20.0, 20.0};
    ASSERT_EQ(sizes.size(), expectedM.size());
    for (std::size_t i = 0; i < sizes.size(); ++i) {
        EXPECT_NEAR(sizes[i].mWidthM, expectedM[i], 0.01) << "Lot " << i;
    }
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
    ExpectNoMistake(layout);
}

// Two streets, only the south one a Main Street, where every Lot is wide, and narrow at the north.
// Two Lots of 20 m fill the 43.9 m of the south front, stretched, so the third one that was rolled
// there is left out. Its number goes to the first Lot at the north, which rolls afresh.
TEST(Lots, RollsAgainForTheLotThatGetsTheNumberOfOneLeftOut) {
    const std::optional<RuleFile> file = ReadRules(
        "use        = { per = \"lot\", from = [ { when = \"street.main\", do = \"24%: wide | 76%: "
        "narrow\" }, { do = \"10%: wide | 90%: narrow\" } ] }",
        "use        = { per = \"lot\", from = [ { when = \"street.main\", do = \"100%: wide | 0%: "
        "narrow\" }, { do = \"0%: wide | 100%: narrow\" } ] }",
        kGrownTownLots,
        "[grown_town.lots]\ntechnique = \"nearest_front\"\nwidth = [ { when = \"use is wide\", do "
        "= 20 }, { do = 20 } ]\ndepth = 32\nvary = 10\nleftover = \"green\"\n");
    ASSERT_TRUE(file.has_value());
    Layout layout = OnOneStreet(43.9, 80.0, true);
    ASSERT_TRUE(CutAll(layout, *file));
    ASSERT_EQ(layout.mLots.size(), 4U);
    for (const Lot& lot : layout.mLots) {
        const bool atSouth =
            std::ranges::min(lot.mArea.front(), {}, &GridPoint::mNorth).mNorth < MetresToGu(20.0);
        EXPECT_EQ(KeptWord(lot, "use"), atSouth ? "wide" : "narrow");
    }
}

// Every Lot is a Pair by itself, so Placement gets the result of a Choice per Pair as well.
TEST(Lots, KeepsTheChoicesPerPairThatItRolled) {
    const std::optional<RuleFile> file =
        ReadRules("use        = { per = \"lot\", from = [ { when = \"street.main\"",
                  "use        = { per = \"pair\", from = [ { when = \"street.main\"");
    ASSERT_TRUE(file.has_value());
    Layout layout = Bent("grown_town");
    ASSERT_TRUE(CutAll(layout, *file));
    std::size_t wide = 0;
    for (const Lot& lot : layout.mLots) {
        const std::string use = KeptWord(lot, "use");
        ASSERT_TRUE(use == "wide" || use == "narrow") << use;
        wide += use == "wide" ? 1U : 0U;
    }
    EXPECT_GT(wide, 0U);
    EXPECT_LT(wide, layout.mLots.size());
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

TEST(Lots, ReturnsAMistakeForLeftoverCut) {
    for (const std::string_view word : {"cut"}) {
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
                   "[grown_town.lots]\ntechnique = \"radial\""),
         "the technique radial"},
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
    const std::array<std::pair<std::string, std::string_view>, 14> cases = {{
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
        {lotsWith("technique = \"nearest_front\"\nwidth = 9\ndepth = 32\ncorner_width = 0\n"
                  "leftover = \"green\""),
         "The corner_width of the lots of the District Kind grown_town gives no length above 0"},
        {lotsWith("technique = \"nearest_front\"\nwidth = 9\ndepth = 32\ncorner_width = [ { when "
                  "= \"use is wide\", do = 9 }, { do = 8 } ]\nleftover = \"green\""),
         "names the Choice use, which is rolled for each building, Lot or Pair"},
        {lotsWith("technique = \"nearest_front\"\nwidth = 9\ndepth = 32\ncorner_width = [ { chance "
                  "= 50, do = 9 }, { do = 8 } ]\nleftover = \"green\""),
         "has a chance"},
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

namespace {

// The street edges of `lot` along the line north = `northM`, or east = `eastM`, together, in
// metres.
double FrontAlongM(const Lot& lot, const Rings& reach, std::optional<double> northM,
                   std::optional<double> eastM) {
    double frontM = 0.0;
    for (const auto& [from, to] : EdgesAtStreet(lot.mArea.front(), reach)) {
        const bool along = northM.has_value()
                               ? std::abs(GuToMetres(from.mNorth) - *northM) < kMeasureSlackM &&
                                     std::abs(GuToMetres(to.mNorth) - *northM) < kMeasureSlackM
                               : std::abs(GuToMetres(from.mEast) - *eastM) < kMeasureSlackM &&
                                     std::abs(GuToMetres(to.mEast) - *eastM) < kMeasureSlackM;
        frontM += along ? LengthM(from, to) : 0.0;
    }
    return frontM;
}

} // namespace

// A Block 160 m square, with a street all round, gets a corner Lot at each corner that takes the
// `corner_width` of the table along both streets: 20 m or 15 m in the village, 9 m or 8 m in the
// town, on a Main Street or not.
TEST(Lots, GivesASquareBlockFourCornerLotsOfTheirWidthAlongBothStreets) {
    const std::optional<RuleFile> file = ReadRules();
    ASSERT_TRUE(file.has_value());
    constexpr double kSideM = 160.0;
    const Ring outline = {AtM(0.0, 0.0), AtM(kSideM + (2.0 * kHalfWidthM), 0.0),
                          AtM(kSideM + (2.0 * kHalfWidthM), kSideM + (2.0 * kHalfWidthM)),
                          AtM(0.0, kSideM + (2.0 * kHalfWidthM))};
    struct WidthCase {
        std::string_view mKind;
        bool mMain = false;
        double mWidthM = 0.0;
    };
    for (const WidthCase& each : std::array<WidthCase, 4>{{{"village", false, 15.0},
                                                           {"village", true, 20.0},
                                                           {"grown_town", false, 8.0},
                                                           {"grown_town", true, 9.0}}}) {
        SCOPED_TRACE(std::format("{}, Main Street {}", each.mKind, each.mMain));
        Layout layout = RoundStreet(each.mKind, outline, each.mMain);
        ASSERT_EQ(layout.mBlocks.size(), 1U);
        ASSERT_TRUE(CutAll(layout, *file));
        const std::optional<Rings> reach = StreetReach(layout);
        ASSERT_TRUE(reach.has_value());
        const std::vector<const Lot*> corners = CornerLots(layout);
        ASSERT_EQ(corners.size(), 4U);
        for (const Lot* lot : corners) {
            // Along one of the streets at the south and the north, and one at the west and the
            // east.
            const double southOrNorthM =
                std::max(FrontAlongM(*lot, *reach, kHalfWidthM, std::nullopt),
                         FrontAlongM(*lot, *reach, kHalfWidthM + kSideM, std::nullopt));
            const double westOrEastM =
                std::max(FrontAlongM(*lot, *reach, std::nullopt, kHalfWidthM),
                         FrontAlongM(*lot, *reach, std::nullopt, kHalfWidthM + kSideM));
            EXPECT_NEAR(southOrNorthM, each.mWidthM, kMeasureSlackM);
            EXPECT_NEAR(westOrEastM, each.mWidthM, kMeasureSlackM);
        }
        ExpectNoMistake(layout);
    }
}

// With its corners cut off by 3 m along each street, the Block still has four corners, each with
// one corner Lot. A Block shaped as an L has one at each of its five outward corners, and none at
// its inward one.
TEST(Lots, CountsACutOffCornerAsOneAndAnInwardOneAsNone) {
    const std::optional<RuleFile> file = ReadRules();
    ASSERT_TRUE(file.has_value());
    // The street's middle line is cut off by more, since the Block's edges lie kHalfWidthM inside
    // it: by 3 m + kHalfWidthM * (2 - sqrt(2)).
    const double cutM = 3.0 + (kHalfWidthM * (2.0 - std::sqrt(2.0)));
    constexpr double kOuterM = 168.0;
    const Ring cutOff = {AtM(cutM, 0.0),
                         AtM(kOuterM - cutM, 0.0),
                         AtM(kOuterM, cutM),
                         AtM(kOuterM, kOuterM - cutM),
                         AtM(kOuterM - cutM, kOuterM),
                         AtM(cutM, kOuterM),
                         AtM(0.0, kOuterM - cutM),
                         AtM(0.0, cutM)};
    const Ring shapedAsL = {AtM(0.0, 0.0),   AtM(168.0, 0.0),  AtM(168.0, 88.0),
                            AtM(88.0, 88.0), AtM(88.0, 168.0), AtM(0.0, 168.0)};
    for (const std::string_view kind : {"village", "grown_town"}) {
        SCOPED_TRACE(kind);
        Layout cut = RoundStreet(kind, cutOff);
        ASSERT_EQ(cut.mBlocks.size(), 1U);
        // The Block's ring has the cut-off corners, 3 m along each street.
        const Ring& block = cut.mBlocks[0].mArea.front();
        ASSERT_EQ(block.size(), 8U);
        for (std::size_t i = 0; i < block.size(); ++i) {
            const double lengthM = LengthM(block[i], block[(i + 1) % block.size()]);
            EXPECT_TRUE(std::abs(lengthM - (3.0 * std::sqrt(2.0))) < kMeasureSlackM ||
                        lengthM > 100.0)
                << lengthM;
        }
        ASSERT_TRUE(CutAll(cut, *file));
        EXPECT_EQ(CornerLots(cut).size(), 4U);

        Layout bent = RoundStreet(kind, shapedAsL);
        ASSERT_EQ(bent.mBlocks.size(), 1U);
        ASSERT_TRUE(CutAll(bent, *file));
        const std::vector<const Lot*> corners = CornerLots(bent);
        EXPECT_EQ(corners.size(), 5U);
        // The inward corner of the Block, and a point just inside it.
        const GridPoint inward = AtM(88.0 + kHalfWidthM, 88.0 + kHalfWidthM);
        const GridPoint inside = AtM(88.0, 88.0);
        for (const Lot* lot : corners) {
            EXPECT_EQ(Locate(lot->mArea.front(), inward), RingSide::Outside);
            EXPECT_EQ(Locate(lot->mArea.front(), inside), RingSide::Outside);
        }
        ExpectNoMistake(bent);
    }
}

namespace {

// Lots 10 m wide that never vary, and corner Lots of 20 m, so that a Lot whose street front is
// longer than 25 m is a corner Lot.
constexpr std::string_view kTenAndTwenty = "width = 10\ndepth = 32\nvary = 0\ncorner_width = 20";

// The Lots of `layout` whose street front is longer than 25 m.
std::size_t LongFronts(const Layout& layout) {
    const std::optional<Rings> reach = StreetReach(layout);
    EXPECT_TRUE(reach.has_value());
    return reach.has_value()
               ? static_cast<std::size_t>(std::ranges::count_if(
                     layout.mLots,
                     [&](const Lot& lot) { return FrontM(lot.mArea, *reach) > 25.0; }))
               : 0U;
}

} // namespace

// A Block whose south front turns at its south-east corner by a little less or a little more than
// 45 degrees: a slope of 0.96 or 1.04. Its other three corners turn by far more.
TEST(Lots, MakesACornerWhereTheFrontTurnsByMoreThanFortyFiveDegrees) {
    const std::optional<RuleFile> file = GrownTownWith(kTenAndTwenty);
    ASSERT_TRUE(file.has_value());
    for (const auto& [slope, corners] :
         std::array<std::pair<double, std::size_t>, 2>{{{0.96, 3U}, {1.04, 4U}}}) {
        SCOPED_TRACE(slope);
        const double alongM = 60.0 / std::sqrt(1.0 + (slope * slope));
        const GridPoint turn = AtM(80.0 + alongM, slope * alongM);
        const Ring outline = {AtM(0.0, 0.0), AtM(80.0, 0.0), turn,
                              AtM(0.0, GuToMetres(turn.mNorth) + 40.0)};
        Layout layout = RoundStreet("grown_town", outline);
        ASSERT_EQ(layout.mBlocks.size(), 1U);
        ASSERT_TRUE(CutAll(layout, *file));
        EXPECT_EQ(LongFronts(layout), corners);
    }
}

// A Block whose south front turns by 30 degrees twice, with a stretch of 8.8 m or 9.2 m between,
// which makes 60 degrees within 9 m or not. Its other three corners turn by far more.
TEST(Lots, MakesACornerWhereTheFrontTurnsWithinNineMetres) {
    const std::optional<RuleFile> file = GrownTownWith(kTenAndTwenty);
    ASSERT_TRUE(file.has_value());
    // The edges of the Block are shorter by kHalfWidthM * tan(15 degrees) at both ends, which is
    // kHalfWidthM * (2 - sqrt(3)).
    const double shorterM = 2.0 * kHalfWidthM * (2.0 - std::sqrt(3.0));
    for (const auto& [betweenM, corners] :
         std::array<std::pair<double, std::size_t>, 2>{{{8.8, 4U}, {9.2, 3U}}}) {
        SCOPED_TRACE(betweenM);
        const double middleM = betweenM + shorterM;
        const GridPoint first = AtM(80.0 + (middleM * std::sqrt(3.0) / 2.0), middleM / 2.0);
        const GridPoint second =
            AtM(GuToMetres(first.mEast) + 30.0, GuToMetres(first.mNorth) + (30.0 * std::sqrt(3.0)));
        const Ring outline = {AtM(0.0, 0.0), AtM(80.0, 0.0), first, second,
                              AtM(0.0, GuToMetres(second.mNorth))};
        Layout layout = RoundStreet("grown_town", outline);
        ASSERT_EQ(layout.mBlocks.size(), 1U);
        // The Block has the stretch between the two turns.
        const Ring& block = layout.mBlocks[0].mArea.front();
        EXPECT_EQ(std::ranges::count_if(std::views::iota(std::size_t{0}, block.size()),
                                        [&](std::size_t i) {
                                            return std::abs(LengthM(block[i],
                                                                    block[(i + 1) % block.size()]) -
                                                            betweenM) < 0.01;
                                        }),
                  1);
        ASSERT_TRUE(CutAll(layout, *file));
        EXPECT_EQ(LongFronts(layout), corners);
    }
}

// Corner Lots of 20 m, and Lots of 8 m to 12 m between them. On a Block 47 m wide, the south side
// has 7 m left between its corner Lots, where no Lot fits, so the corner Lot at its start, in the
// west, takes it. On one 51 m wide, 11 m are left, where one Lot fits.
TEST(Lots, GivesASideWithRoomForNoLotToTheCornerLotAtItsStart) {
    const std::optional<RuleFile> file =
        GrownTownWith("width = 10\ndepth = 32\nvary = 20\ncorner_width = 20");
    ASSERT_TRUE(file.has_value());
    struct SideCase {
        double mWidthM = 0.0;
        // Along the south, from west to east.
        std::vector<double> mFrontsM = {};
    };
    for (const SideCase& each :
         std::array<SideCase, 2>{{{.mWidthM = 47.0, .mFrontsM = {27.0, 20.0}},
                                  {.mWidthM = 51.0, .mFrontsM = {20.0, 11.0, 20.0}}}}) {
        SCOPED_TRACE(each.mWidthM);
        const double outerM = each.mWidthM + (2.0 * kHalfWidthM);
        Layout layout = RoundStreet(
            "grown_town", {AtM(0.0, 0.0), AtM(outerM, 0.0), AtM(outerM, 108.0), AtM(0.0, 108.0)});
        ASSERT_TRUE(CutAll(layout, *file));
        const std::optional<Rings> reach = StreetReach(layout);
        ASSERT_TRUE(reach.has_value());
        std::vector<std::pair<std::int64_t, double>> south;
        for (const Lot& lot : layout.mLots) {
            const double frontM = FrontAlongM(lot, *reach, kHalfWidthM, std::nullopt);
            if (frontM > 0.0) {
                south.emplace_back(std::ranges::min(lot.mArea.front(), {}, &GridPoint::mEast).mEast,
                                   frontM);
            }
        }
        std::ranges::sort(south);
        ASSERT_EQ(south.size(), each.mFrontsM.size());
        for (std::size_t i = 0; i < south.size(); ++i) {
            EXPECT_NEAR(south[i].second, each.mFrontsM[i], kMeasureSlackM) << i;
        }
        EXPECT_EQ(CornerLots(layout).size(), 4U);
    }
}

// The Choices of a corner Lot are rolled with the facts of its side on a Main Street. Every Lot on
// the Main Street at the south is wide, and every other one narrow.
TEST(Lots, RollsTheChoicesOfACornerLotOnItsMainStreet) {
    const std::optional<RuleFile> file = ReadRules(
        "use        = { per = \"lot\", from = [ { when = \"street.main\", do = \"24%: wide | 76%: "
        "narrow\" }, { do = \"10%: wide | 90%: narrow\" } ] }",
        "use        = { per = \"lot\", from = [ { when = \"street.main\", do = \"100%: wide | 0%: "
        "narrow\" }, { do = \"0%: wide | 100%: narrow\" } ] }");
    ASSERT_TRUE(file.has_value());
    const auto street = [](GridPoint from, GridPoint to, bool main) {
        return Street{.mCentreLine = {from, to},
                      .mHalfWidthGu = MetresToGu(kHalfWidthM),
                      .mIsMainStreet = main};
    };
    Layout layout = GrownTown({AtM(0.0, 0.0), AtM(100.0, 0.0), AtM(100.0, 100.0), AtM(0.0, 100.0)},
                              {street(AtM(0.0, 0.0), AtM(100.0, 0.0), true),
                               street(AtM(100.0, 0.0), AtM(100.0, 100.0), false),
                               street(AtM(100.0, 100.0), AtM(0.0, 100.0), false),
                               street(AtM(0.0, 100.0), AtM(0.0, 0.0), false)});
    ASSERT_EQ(layout.mBlocks.size(), 1U);
    ASSERT_TRUE(CutAll(layout, *file));
    const std::vector<const Lot*> corners = CornerLots(layout);
    ASSERT_EQ(corners.size(), 4U);
    for (const Lot* lot : corners) {
        const bool atSouth =
            std::ranges::min(lot->mArea.front(), {}, &GridPoint::mNorth).mNorth < MetresToGu(5.0);
        EXPECT_EQ(KeptWord(*lot, "use"), atSouth ? "wide" : "narrow");
    }
}

// Corner Lots of 20 m, and Lots of 8 m to 12 m. A Block with streets at its south and east only
// has one corner, and its south side runs from the end of the front to that corner. When it is
// 14 m long, the corner Lot takes half of it, and the 7 m left before it, where no Lot fits, too.
// When it is 18 m long, the 9 m left get a Lot.
TEST(Lots, GivesTheRestBeforeTheEndOfAFrontToTheCornerLotWhenNoLotFits) {
    const std::optional<RuleFile> file =
        GrownTownWith("width = 10\ndepth = 32\nvary = 20\ncorner_width = 20");
    ASSERT_TRUE(file.has_value());
    struct SideCase {
        double mSouthM = 0.0;
        // Along the south, from west to east.
        std::vector<double> mFrontsM = {};
    };
    for (const SideCase& each : std::array<SideCase, 2>{
             {{.mSouthM = 14.0, .mFrontsM = {14.0}}, {.mSouthM = 18.0, .mFrontsM = {9.0, 9.0}}}}) {
        SCOPED_TRACE(each.mSouthM);
        const double outerM = each.mSouthM + kHalfWidthM;
        Layout layout =
            GrownTown({AtM(0.0, 0.0), AtM(outerM, 0.0), AtM(outerM, 108.0), AtM(0.0, 108.0)},
                      {Street{.mCentreLine = {AtM(0.0, 0.0), AtM(outerM, 0.0), AtM(outerM, 108.0)},
                              .mHalfWidthGu = MetresToGu(kHalfWidthM)}});
        ASSERT_EQ(layout.mBlocks.size(), 1U);
        ASSERT_TRUE(CutAll(layout, *file));
        const std::optional<Rings> reach = StreetReach(layout);
        ASSERT_TRUE(reach.has_value());
        std::vector<std::pair<std::int64_t, double>> south;
        for (const Lot& lot : layout.mLots) {
            const double frontM = FrontAlongM(lot, *reach, kHalfWidthM, std::nullopt);
            if (frontM > 0.0) {
                south.emplace_back(std::ranges::min(lot.mArea.front(), {}, &GridPoint::mEast).mEast,
                                   frontM);
            }
        }
        std::ranges::sort(south);
        ASSERT_EQ(south.size(), each.mFrontsM.size());
        for (std::size_t i = 0; i < south.size(); ++i) {
            EXPECT_NEAR(south[i].second, each.mFrontsM[i], kMeasureSlackM) << i;
        }
        EXPECT_EQ(CornerLots(layout).size(), 1U);
        ExpectNoMistake(layout);
    }
}

namespace {

// Half the width of the street at the south of WideButSouth, in metres; the other three are
// kWideHalfM.
constexpr double kWideHalfM = 6.0;

// One Block of the grown town, 100 m square between the middle lines of its streets: a street 8 m
// wide at its south, and streets 12 m wide at its east, north and west, none of them a Main
// Street. The front runs round it counter-clockwise, so that the south side comes before the
// south-east corner and the west side before the south-west one.
Layout WideButSouth() {
    const auto street = [](GridPoint from, GridPoint to, double halfM) {
        return Street{.mCentreLine = {from, to}, .mHalfWidthGu = MetresToGu(halfM)};
    };
    return GrownTown({AtM(0.0, 0.0), AtM(100.0, 0.0), AtM(100.0, 100.0), AtM(0.0, 100.0)},
                     {street(AtM(0.0, 0.0), AtM(100.0, 0.0), kHalfWidthM),
                      street(AtM(100.0, 0.0), AtM(100.0, 100.0), kWideHalfM),
                      street(AtM(100.0, 100.0), AtM(0.0, 100.0), kWideHalfM),
                      street(AtM(0.0, 100.0), AtM(0.0, 0.0), kWideHalfM)});
}

// Whether `lot` reaches within 5 m of the east of WideButSouth, and of its south.
bool AtSouthEast(const Lot& lot) {
    const Ring& ring = lot.mArea.front();
    return std::ranges::max(ring, {}, &GridPoint::mEast).mEast > MetresToGu(95.0 - kWideHalfM) &&
           std::ranges::min(ring, {}, &GridPoint::mNorth).mNorth < MetresToGu(5.0 + kHalfWidthM);
}

} // namespace

// `corner_width` is worked out for each side of a corner with the facts of that side: 12 m along
// the narrow street at the south, 20 m along the wide ones.
TEST(Lots, WorksOutTheCornerWidthOfEachSideWithItsOwnFacts) {
    const std::optional<RuleFile> file =
        GrownTownWith("width = 10\ndepth = 32\nvary = 20\n"
                      "corner_width = [ { when = \"street.width > 10\", do = 20 }, { do = 12 } ]");
    ASSERT_TRUE(file.has_value());
    Layout layout = WideButSouth();
    ASSERT_EQ(layout.mBlocks.size(), 1U);
    ASSERT_TRUE(CutAll(layout, *file));
    const std::optional<Rings> reach = StreetReach(layout);
    ASSERT_TRUE(reach.has_value());
    const std::vector<const Lot*> corners = CornerLots(layout);
    ASSERT_EQ(corners.size(), 4U);
    for (const Lot* lot : corners) {
        const double southM = FrontAlongM(*lot, *reach, kHalfWidthM, std::nullopt);
        const double northM = FrontAlongM(*lot, *reach, 100.0 - kWideHalfM, std::nullopt);
        const double westM = FrontAlongM(*lot, *reach, std::nullopt, kWideHalfM);
        const double eastM = FrontAlongM(*lot, *reach, std::nullopt, 100.0 - kWideHalfM);
        EXPECT_NEAR(southM > 0.0 ? southM : northM, southM > 0.0 ? 12.0 : 20.0, kMeasureSlackM);
        EXPECT_NEAR(std::max(westM, eastM), 20.0, kMeasureSlackM);
    }
}

// Without a Main Street, the Choices of a corner Lot are rolled with the facts of the side before
// the corner. Every Lot at a wide street is wide, and every other one narrow, so only the corner
// Lot at the south-east, after the narrow south side, is narrow.
TEST(Lots, RollsTheChoicesOfACornerLotOnTheSideBeforeItWithoutAMainStreet) {
    const std::optional<RuleFile> file = ReadRules(
        "use        = { per = \"lot\", from = [ { when = \"street.main\", do = \"24%: wide | 76%: "
        "narrow\" }, { do = \"10%: wide | 90%: narrow\" } ] }",
        "use        = { per = \"lot\", from = [ { when = \"street.width > 10\", do = \"100%: wide "
        "| 0%: narrow\" }, { do = \"0%: wide | 100%: narrow\" } ] }");
    ASSERT_TRUE(file.has_value());
    Layout layout = WideButSouth();
    ASSERT_EQ(layout.mBlocks.size(), 1U);
    ASSERT_TRUE(CutAll(layout, *file));
    const std::vector<const Lot*> corners = CornerLots(layout);
    ASSERT_EQ(corners.size(), 4U);
    std::size_t narrow = 0;
    for (const Lot* lot : corners) {
        EXPECT_EQ(KeptWord(*lot, "use"), AtSouthEast(*lot) ? "narrow" : "wide");
        narrow += KeptWord(*lot, "use") == "narrow" ? 1U : 0U;
    }
    EXPECT_EQ(narrow, 1U);
}

// Without `corner_width`, the Lots of net 5 are those from before corner Lots, for each District
// Kind.
TEST(Lots, CutsAsBeforeWithoutCornerWidth) {
    const std::optional<RuleFile> file = ReadRulesWithoutCornerLots();
    ASSERT_TRUE(file.has_value());
    for (const auto& [kind, hash] : std::array<std::pair<std::string_view, std::uint64_t>, 3>{
             {{"village", 0x6bdb30fb13862199},
              {"grown_town", 0xc93168122be15ee8},
              {"planned_town", 0x5f8834d640e02828}}}) {
        SCOPED_TRACE(kind);
        Layout layout = Bent(kind, 5);
        ASSERT_TRUE(CutAll(layout, *file));
        EXPECT_EQ(HashLayout(layout), hash) << std::format("{:#018x}", HashLayout(layout));
    }
}

// With corner Lots, every District Kind cuts nets 1 to 10 into Lots that CheckLayout finds no
// mistake in, whose rings are simple, which don't overlap, and which cover their Blocks with the
// leftover.
TEST(Lots, CutsNetsOneToTenWithCornerLotsWithoutAMistake) {
    const std::optional<RuleFile> file = ReadRules();
    ASSERT_TRUE(file.has_value());
    std::size_t corners = 0;
    std::size_t blocks = 0;
    for (std::uint64_t net = 1; net <= 10; ++net) {
        for (const std::string_view kind : {"village", "grown_town", "planned_town"}) {
            SCOPED_TRACE(std::format("net {} of {}", net, kind));
            Layout layout = Bent(kind, net);
            ASSERT_TRUE(CutAll(layout, *file));
            ExpectNoMistake(layout);
            blocks += LotsTileTheirBlocks(layout);
            corners += CornerLots(layout).size();
        }
    }
    EXPECT_EQ(blocks, 30U * 36U);
    EXPECT_GT(corners, 30U * 36U * 3U);
}

// On nets 5, 6 and 7, at most 35 % of the Lots of the village get no Footprint from PlaceDistrict.
// Without corner Lots, about 75 % did.
TEST(Lots, LeavesFewLotsOfTheVillageWithoutABuilding) {
    const std::optional<RuleFile> file = ReadRules();
    ASSERT_TRUE(file.has_value());
    std::size_t lots = 0;
    std::size_t empty = 0;
    for (const std::uint64_t net : {5U, 6U, 7U}) {
        Layout layout = Bent("village", net);
        ASSERT_TRUE(CutAll(layout, *file));
        const PlacementSettings settings{
            .mSeed = kSeed, .mPhase = 0, .mPhaseFacts = Facts(), .mCentre = layout.mCentre};
        ASSERT_TRUE(
            PlaceDistrict(layout, 0, std::span<const RuleFile>(&*file, 1), settings, nullptr)
                .has_value());
        std::vector<bool> built(layout.mLots.size(), false);
        for (const Footprint& footprint : layout.mFootprints) {
            built[footprint.mLot] = true;
        }
        lots += built.size();
        empty += static_cast<std::size_t>(std::ranges::count(built, false));
    }
    EXPECT_GT(lots, 600U);
    EXPECT_LE(static_cast<double>(empty), 0.35 * static_cast<double>(lots))
        << empty << " of " << lots;
}

// The Lots of `nearest_front`, with corner Lots, are those from before `strips` and `whole_block`.
TEST(Lots, CutsAsBeforeStripsAndWholeBlockWereBuilt) {
    const std::optional<RuleFile> file = ReadRules();
    ASSERT_TRUE(file.has_value());
    const std::array<std::array<std::uint64_t, 3>, 3> hashes = {{
        {0x372fe864066b19ef, 0x5489972e2f707e1a, 0x617972f4b0cc2b91},
        {0x74b37002bcc33aa6, 0xe3a60775b865e058, 0xab51a102ea38b57c},
        {0xcdcb0b76819878a8, 0x930c17fdae89887b, 0x9ca41a5c4af690af},
    }};
    const std::array<std::uint64_t, 3> nets = {3, 5, 8};
    const std::array<std::string_view, 3> kinds = {"village", "grown_town", "planned_town"};
    for (std::size_t net = 0; net < nets.size(); ++net) {
        for (std::size_t kind = 0; kind < kinds.size(); ++kind) {
            SCOPED_TRACE(std::format("net {} of {}", nets[net], kinds[kind]));
            Layout layout = Bent(kinds[kind], nets[net]);
            ASSERT_TRUE(CutAll(layout, *file));
            EXPECT_EQ(HashLayout(layout), hashes[net][kind])
                << std::format("{:#018x}", HashLayout(layout));
        }
    }
    Layout handMade = HandMade();
    ASSERT_TRUE(CutAll(handMade, *file));
    EXPECT_EQ(HashLayout(handMade), 0x734535698ed4e3b0U)
        << std::format("{:#018x}", HashLayout(handMade));
}

// #234: where the land of a Lot round the corner cut a Lot in two, it kept its back, away from the
// street. On bent nets 1 to 100, each with the seed 11 + net, no Lot of the village edge (`strips`
// by draws), of the Gründerzeit (`strips`) or of the shipped Pre-industrial file
// (`nearest_front`) lies away from the streets.
TEST(Lots, LeavesNoLotAwayFromTheStreetsOnBentNetsOneToAHundred) {
    struct Kind {
        std::string_view mEra;
        std::string_view mDistrictKind;
        double mMainBuildings = 0.0;
    };
    ThreadPool pool(8);
    std::size_t lots = 0;
    for (const Kind& kind : std::array<Kind, 7>{{{"Contemporary", "village_edge", 200.0},
                                                 {"Gründerzeit", "tenements", 400.0},
                                                 {"Gründerzeit", "rows", 400.0},
                                                 {"Gründerzeit", "villas", 400.0},
                                                 {"Pre-industrial", "village", 400.0},
                                                 {"Pre-industrial", "grown_town", 400.0},
                                                 {"Pre-industrial", "planned_town", 400.0}}}) {
        const std::optional<RuleFile> file = RuleFileChecks::ReadBuiltInOfEra(kind.mEra);
        ASSERT_TRUE(file.has_value());
        const PhaseFacts facts{
            .mRank = "small_town", .mRegion = "north", .mMainBuildings = kind.mMainBuildings};
        for (std::uint64_t net = 1; net <= 100; ++net) {
            SCOPED_TRACE(std::format("net {} of {}", net, kind.mDistrictKind));
            Layout layout = BentNet::District(kind.mEra, kind.mDistrictKind, net);
            const Result<void> added = AddLots(layout, 0, *file, 11 + net, facts, &pool);
            ASSERT_TRUE(added.has_value()) << added.error().mMessage;
            for (const LayoutMistake& mistake : CheckLayout(layout)) {
                EXPECT_NE(mistake.mKind, LayoutMistake::Kind::LotAwayFromStreets)
                    << Describe(mistake);
            }
            lots += layout.mLots.size();
        }
    }
    EXPECT_GT(lots, 7U * 100U * 20U);
}
