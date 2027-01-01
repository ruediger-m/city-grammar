#include "Basics/Hash.hpp"
#include "Blocks/Blocks.hpp"
#include "Geometry/Clipper.hpp"
#include "Geometry/Grid.hpp"
#include "Geometry/Polygon.hpp"
#include "Layout/Layout.hpp"
#include "Layout/LayoutHash.hpp"
#include "Layout/StreetLand.hpp"
#include "Lots/Lots.hpp"
#include "Placement/DistrictPlacement.hpp"
#include "Placement/Placement.hpp"
#include "Rules/RuleFile.hpp"
#include "unit/Blocks/BentNet.hpp"
#include "unit/Lots/LotChecks.hpp"
#include "unit/Rules/RuleFileChecks.hpp"

#include <CityGrammar/Executor.hpp>
#include <CityGrammar/Result.hpp>
#include <CityGrammar/RuleFiles.hpp>

#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <format>
#include <iostream>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

// The Lots step with the techniques `strips`, of the shipped rules/gruenderzeit.toml, and
// `whole_block`, of the shipped rules/contemporary.toml.

using CityGrammar::ErrorCode;
using CityGrammar::Result;
using CityGrammar::ThreadPool;
using CityGrammar::Detail::AddBlocks;
using CityGrammar::Detail::AddLots;
using CityGrammar::Detail::AmenityKind;
using CityGrammar::Detail::Boolean;
using CityGrammar::Detail::BooleanOperation;
using CityGrammar::Detail::BuildingPart;
using CityGrammar::Detail::Footprint;
using CityGrammar::Detail::GridPoint;
using CityGrammar::Detail::GuToMetres;
using CityGrammar::Detail::HashLayout;
using CityGrammar::Detail::HashPrefix;
using CityGrammar::Detail::IsShortSide;
using CityGrammar::Detail::Layout;
using CityGrammar::Detail::Lot;
using CityGrammar::Detail::MetresToGu;
using CityGrammar::Detail::Path;
using CityGrammar::Detail::PhaseFacts;
using CityGrammar::Detail::PlaceDistrict;
using CityGrammar::Detail::PlacementSettings;
using CityGrammar::Detail::ReadRuleFile;
using CityGrammar::Detail::Ring;
using CityGrammar::Detail::Rings;
using CityGrammar::Detail::RollRuns;
using CityGrammar::Detail::RuleFile;
using CityGrammar::Detail::SliderDefinition;
using CityGrammar::Detail::StreamId;
using CityGrammar::Detail::Street;
using CityGrammar::Detail::StreetReach;
using CityGrammar::Detail::StripRun;
using LotChecks::EdgesAtStreet;
using LotChecks::ExpectNoMistake;
using LotChecks::LengthM;
using LotChecks::LotsTileTheirBlocks;
using LotChecks::WritePlan;
using RuleFileChecks::ReadBuiltInOfEra;

namespace {

constexpr std::string_view kGruenderzeit = "Gründerzeit";
constexpr std::string_view kContemporary = "Contemporary";
constexpr std::uint64_t kSeed = 11;

// Half the width of the streets of the Blocks made by hand, in metres.
constexpr double kHalfWidthM = 8.0;

// How much a measured length may differ from the cut, in metres, by rounding to the grid.
constexpr double kSlackM = 0.05;

GridPoint AtM(double eastM, double northM) {
    return {.mEast = MetresToGu(eastM), .mNorth = MetresToGu(northM)};
}

PhaseFacts Facts() {
    return PhaseFacts{.mRank = "big_city", .mRegion = "north", .mMainBuildings = 2000.0};
}

// The shipped rules/gruenderzeit.toml with `replace` replaced by `with`, when given.
std::optional<RuleFile> Gruenderzeit(std::string_view replace = {}, std::string_view with = {}) {
    const CityGrammar::BuiltInRuleFile* builtIn = RuleFileChecks::BuiltInOfEra(kGruenderzeit);
    std::string text = builtIn == nullptr ? std::string{} : std::string(builtIn->mText);
    if (!replace.empty()) {
        RuleFileChecks::ReplaceOnce(text, replace, with);
    }
    const Result<RuleFile> read = ReadRuleFile(text);
    if (!read.has_value()) {
        ADD_FAILURE() << read.error().mMessage;
        return std::nullopt;
    }
    return read.value();
}

// The `lots` of the tenements in the shipped file.
constexpr std::string_view kTenementLots =
    "[tenements.lots]\ntechnique = \"strips\"\nwidth = \"tenement_width\"   # a Slider\n"
    "corner_width = \"1.15 * tenement_width\"\nvary = 14   # percent\nrun = 4\ndepth = 60\n"
    "short_side_depth = 30\nleftover = \"green\"\n";

// The shipped file with `lots` as the `lots` of the tenements.
std::optional<RuleFile> TenementsWith(std::string_view lots) {
    return Gruenderzeit(kTenementLots, std::format("[tenements.lots]\n{}\n", lots));
}

// A District of `kind` of `era` inside `outline`, with `streets` and its Blocks found.
Layout OneDistrict(std::string_view era, std::string_view kind, Ring outline,
                   std::vector<Street> streets) {
    Layout layout;
    layout.mPhases.push_back({.mEra = std::string(era)});
    layout.mDistricts.push_back({.mOutline = {std::move(outline)},
                                 .mEra = std::string(era),
                                 .mDistrictKind = std::string(kind)});
    layout.mStreets = std::move(streets);
    AddBlocks(layout, 0);
    layout.mCentre = AtM(-300.0, -300.0);
    return layout;
}

// One Block of `kind` of the Gründerzeit, `widthM` from west to east and `depthM` from south to
// north, from AtM(kHalfWidthM, kHalfWidthM), with a street all round. With `cutM`, its corners are
// cut off by that much along each street.
Layout RectangleBlock(std::string_view kind, double widthM, double depthM, double cutM = 0.0) {
    const double eastM = widthM + (2.0 * kHalfWidthM);
    const double northM = depthM + (2.0 * kHalfWidthM);
    Ring outline;
    if (cutM > 0.0) {
        // The street's middle line is cut off by more, since the Block's edges lie kHalfWidthM
        // inside it.
        const double outerM = cutM + (kHalfWidthM * (2.0 - std::sqrt(2.0)));
        outline = {AtM(outerM, 0.0),
                   AtM(eastM - outerM, 0.0),
                   AtM(eastM, outerM),
                   AtM(eastM, northM - outerM),
                   AtM(eastM - outerM, northM),
                   AtM(outerM, northM),
                   AtM(0.0, northM - outerM),
                   AtM(0.0, outerM)};
    } else {
        outline = {AtM(0.0, 0.0), AtM(eastM, 0.0), AtM(eastM, northM), AtM(0.0, northM)};
    }
    Path around = outline;
    around.push_back(outline.front());
    return OneDistrict(
        kGruenderzeit, kind, outline,
        {Street{.mCentreLine = std::move(around), .mHalfWidthGu = MetresToGu(kHalfWidthM)}});
}

// The bent net of BentNet for `net`, its Blocks found, as a District of `kind` of `era`.
Layout Bent(std::string_view era, std::string_view kind, std::uint64_t net = 5) {
    return BentNet::District(era, kind, net);
}

// Cuts District 0 of `layout` into Lots, failing the test on a mistake.
bool Cut(Layout& layout, const RuleFile& file, CityGrammar::Executor* executor = nullptr,
         std::uint64_t seed = kSeed) {
    const Result<void> added = AddLots(layout, 0, file, seed, Facts(), executor);
    if (!added.has_value()) {
        ADD_FAILURE() << added.error().mMessage;
        return false;
    }
    return true;
}

// The four sides of a RectangleBlock.
enum class Side : std::uint8_t { South, East, North, West };

// How long the street edges of `lot` along `side` of a RectangleBlock of `widthM` x `depthM` are
// together, in metres.
double FrontOnM(const Lot& lot, const Rings& reach, Side side, double widthM, double depthM) {
    double frontM = 0.0;
    for (const auto& [from, to] : EdgesAtStreet(lot.mArea.front(), reach)) {
        const auto near = [](std::int64_t gu, double metres) {
            return std::abs(GuToMetres(gu) - metres) < kSlackM;
        };
        bool along = false;
        switch (side) {
        case Side::South:
            along = near(from.mNorth, kHalfWidthM) && near(to.mNorth, kHalfWidthM);
            break;
        case Side::North:
            along =
                near(from.mNorth, kHalfWidthM + depthM) && near(to.mNorth, kHalfWidthM + depthM);
            break;
        case Side::West:
            along = near(from.mEast, kHalfWidthM) && near(to.mEast, kHalfWidthM);
            break;
        case Side::East:
            along = near(from.mEast, kHalfWidthM + widthM) && near(to.mEast, kHalfWidthM + widthM);
            break;
        }
        frontM += along ? LengthM(from, to) : 0.0;
    }
    return frontM;
}

// The Lots of a RectangleBlock, by where they lie: at a corner, with a front on two sides, or
// along one side only.
struct OnSides {
    std::vector<const Lot*> mCorners = {};
    std::array<std::vector<const Lot*>, 4> mAlong = {};
};

OnSides SortBySide(const Layout& layout, double widthM, double depthM) {
    const std::optional<Rings> reach = StreetReach(layout);
    EXPECT_TRUE(reach.has_value());
    OnSides sorted;
    if (!reach.has_value()) {
        return sorted;
    }
    for (const Lot& lot : layout.mLots) {
        std::vector<std::size_t> fronts;
        for (std::size_t side = 0; side < 4; ++side) {
            if (FrontOnM(lot, *reach, static_cast<Side>(side), widthM, depthM) > 1.0) {
                fronts.push_back(side);
            }
        }
        if (fronts.size() == 2) {
            sorted.mCorners.push_back(&lot);
        } else if (fronts.size() == 1) {
            sorted.mAlong[fronts.front()].push_back(&lot);
        } else {
            ADD_FAILURE() << "a Lot with a front on " << fronts.size() << " sides";
        }
    }
    return sorted;
}

// The `strips` of the three District Kinds, with their Blocks and the Lots each gets.
struct KindCase {
    std::string_view mKind;
    double mWidthM = 0.0;
    double mDepthM = 0.0;
    std::size_t mLong = 0;
    std::size_t mShort = 0;
    std::size_t mAll = 0;
    double mCornerWidthM = 0.0;
};

constexpr std::array<KindCase, 3> kKindCases = {{
    {"tenements", 140.0, 84.0, 5, 2, 18, 1.15 * 18.0},
    {"rows", 165.0, 80.0, 17, 7, 52, 1.6 * 8.0},
    {"villas", 200.0, 90.0, 7, 2, 22, 1.3 * 20.0},
}};

// How far `lot` reaches from the line north = `northM` or east = `eastM`, in metres.
double ReachM(const Lot& lot, std::optional<double> northM, std::optional<double> eastM) {
    double farthestM = 0.0;
    for (const GridPoint& point : lot.mArea.front()) {
        farthestM =
            std::max(farthestM, northM.has_value() ? std::abs(GuToMetres(point.mNorth) - *northM)
                                                   : std::abs(GuToMetres(point.mEast) - *eastM));
    }
    return farthestM;
}

} // namespace

TEST(Strips, GivesRectangularBlocksTheLotsOfTheTable) {
    const std::optional<RuleFile> file = Gruenderzeit();
    ASSERT_TRUE(file.has_value());
    for (const KindCase& each : kKindCases) {
        SCOPED_TRACE(each.mKind);
        Layout layout = RectangleBlock(each.mKind, each.mWidthM, each.mDepthM);
        ASSERT_EQ(layout.mBlocks.size(), 1U);
        ASSERT_TRUE(Cut(layout, *file));
        ExpectNoMistake(layout);
        EXPECT_EQ(layout.mLots.size(), each.mAll);
        const OnSides sorted = SortBySide(layout, each.mWidthM, each.mDepthM);
        EXPECT_EQ(sorted.mCorners.size(), 4U);
        EXPECT_EQ(sorted.mAlong[static_cast<std::size_t>(Side::South)].size(), each.mLong);
        EXPECT_EQ(sorted.mAlong[static_cast<std::size_t>(Side::North)].size(), each.mLong);
        EXPECT_EQ(sorted.mAlong[static_cast<std::size_t>(Side::West)].size(), each.mShort);
        EXPECT_EQ(sorted.mAlong[static_cast<std::size_t>(Side::East)].size(), each.mShort);
        // The corner Lots take `corner_width` along both streets.
        const std::optional<Rings> reach = StreetReach(layout);
        ASSERT_TRUE(reach.has_value());
        for (const Lot* lot : sorted.mCorners) {
            double sumM = 0.0;
            for (std::size_t side = 0; side < 4; ++side) {
                sumM += FrontOnM(*lot, *reach, static_cast<Side>(side), each.mWidthM, each.mDepthM);
            }
            EXPECT_NEAR(sumM, 2.0 * each.mCornerWidthM, 2.0 * kSlackM);
            EXPECT_FALSE(lot->mPartner.has_value());
        }
        // The Lots of a side are Pairs, and an odd last one is one by itself.
        const auto partnered = std::ranges::count_if(
            layout.mLots, [](const Lot& lot) { return lot.mPartner.has_value(); });
        EXPECT_EQ(static_cast<std::size_t>(partnered),
                  (2 * (each.mLong - (each.mLong % 2))) + (2 * (each.mShort - (each.mShort % 2))));
        EXPECT_GT(LotsTileTheirBlocks(layout), 0U);
    }
}

TEST(Strips, GivesBlocksWithCornersCutOffFourCornerLotsToo) {
    const std::optional<RuleFile> file = Gruenderzeit();
    ASSERT_TRUE(file.has_value());
    for (const KindCase& each : kKindCases) {
        SCOPED_TRACE(each.mKind);
        Layout layout = RectangleBlock(each.mKind, each.mWidthM, each.mDepthM, 3.0);
        ASSERT_EQ(layout.mBlocks.size(), 1U);
        ASSERT_EQ(layout.mBlocks[0].mArea.front().size(), 8U);
        ASSERT_TRUE(Cut(layout, *file));
        ExpectNoMistake(layout);
        const OnSides sorted = SortBySide(layout, each.mWidthM, each.mDepthM);
        EXPECT_EQ(sorted.mCorners.size(), 4U);
        for (const Lot* lot : sorted.mCorners) {
            EXPECT_FALSE(lot->mPartner.has_value());
        }
        EXPECT_GT(LotsTileTheirBlocks(layout), 0U);
    }
}

// The runs of 1 000 Lots, for many sides: all but the last run of a side have 1 to 4 Lots, each
// length about a quarter of the time, and each factor lies within `vary`.
TEST(Strips, RollsRunsOfOneToFourLotsEachLengthAboutEquallyOften) {
    std::array<std::size_t, 5> lengths = {};
    std::size_t runs = 0;
    for (std::uint32_t side = 0; side < 40; ++side) {
        const HashPrefix prefix(kSeed, StreamId::LotRun, 0U, 3U, side);
        const std::vector<StripRun> rolled = RollRuns(prefix, 1000, 4, 14.0);
        std::size_t lots = 0;
        for (std::size_t i = 0; i < rolled.size(); ++i) {
            lots += rolled[i].mLots;
            ASSERT_GE(rolled[i].mLots, 1U);
            ASSERT_LE(rolled[i].mLots, 4U);
            EXPECT_GE(rolled[i].mFactor, 0.86);
            EXPECT_LE(rolled[i].mFactor, 1.14);
            if (i + 1 < rolled.size()) {
                ++lengths[rolled[i].mLots];
                ++runs;
            }
        }
        EXPECT_EQ(lots, 1000U);
        // Another side rolls other runs.
        EXPECT_NE(rolled,
                  RollRuns(HashPrefix(kSeed, StreamId::LotRun, 0U, 3U, side + 100), 1000, 4, 14.0));
    }
    ASSERT_GT(runs, 10'000U);
    for (std::size_t length = 1; length <= 4; ++length) {
        const double share = static_cast<double>(lengths[length]) / static_cast<double>(runs);
        EXPECT_NEAR(share, 0.25, 0.02) << length;
    }
    // Without `run`, every run is one Lot, and without `vary`, every factor 1.
    for (const StripRun& run :
         RollRuns(HashPrefix(kSeed, StreamId::LotRun, 0U, 0U, 0U), 50, 1, 0.0)) {
        EXPECT_EQ(run.mLots, 1U);
        EXPECT_EQ(run.mFactor, 1.0);
    }
}

// Over many seeds, the widths of the Lots along the south of a Block of rows fill it between the
// corner Lots, and no two differ by more than (100 + vary) / (100 - vary), but for the grid. Runs
// of Lots of the same width show.
TEST(Strips, KeepsTheWidthsOfASideWithinVaryAndFillsIt) {
    const std::optional<RuleFile> file = Gruenderzeit();
    ASSERT_TRUE(file.has_value());
    const KindCase& rows = kKindCases[1];
    constexpr double kLimit = 114.0 / 86.0;
    std::size_t runsOfMore = 0;
    std::size_t differ = 0;
    for (std::uint64_t seed = 0; seed < 30; ++seed) {
        SCOPED_TRACE(seed);
        Layout layout = RectangleBlock(rows.mKind, rows.mWidthM, rows.mDepthM);
        ASSERT_TRUE(Cut(layout, *file, nullptr, seed));
        const std::optional<Rings> reach = StreetReach(layout);
        ASSERT_TRUE(reach.has_value());
        const OnSides sorted = SortBySide(layout, rows.mWidthM, rows.mDepthM);
        std::vector<std::pair<std::int64_t, double>> south;
        for (const Lot* lot : sorted.mAlong[static_cast<std::size_t>(Side::South)]) {
            south.emplace_back(std::ranges::min(lot->mArea.front(), {}, &GridPoint::mEast).mEast,
                               FrontOnM(*lot, *reach, Side::South, rows.mWidthM, rows.mDepthM));
        }
        ASSERT_EQ(south.size(), rows.mLong);
        std::ranges::sort(south);
        double sumM = 0.0;
        double lowestM = south.front().second;
        double highestM = lowestM;
        for (std::size_t i = 0; i < south.size(); ++i) {
            sumM += south[i].second;
            lowestM = std::min(lowestM, south[i].second);
            highestM = std::max(highestM, south[i].second);
            if (i > 0) {
                const bool same = std::abs(south[i].second - south[i - 1].second) < 0.005;
                runsOfMore += same ? 1U : 0U;
                differ += same ? 0U : 1U;
            }
        }
        EXPECT_NEAR(sumM, rows.mWidthM - (2.0 * rows.mCornerWidthM), kSlackM);
        EXPECT_LE(highestM, (lowestM * kLimit) + 0.005);
    }
    // Neighbours of the same run, and of different runs.
    EXPECT_GT(runsOfMore, 100U);
    EXPECT_GT(differ, 100U);
}

// A Block of rows with a street at its south only has one side, without corners, of 40 m or 48 m:
// 5 Lots, of which the first and second, and the third and fourth, are Pairs, and the fifth one
// by itself, or 6 Lots in three Pairs.
TEST(Strips, PairsTheLotsOfASideWithAnEvenAndAnOddNumberOfThem) {
    const std::optional<RuleFile> file = Gruenderzeit();
    ASSERT_TRUE(file.has_value());
    for (const auto& [widthM, count] :
         std::array<std::pair<double, std::size_t>, 2>{{{40.0, 5U}, {48.0, 6U}}}) {
        SCOPED_TRACE(widthM);
        Layout layout =
            OneDistrict(kGruenderzeit, "rows",
                        {AtM(0.0, 0.0), AtM(widthM, 0.0), AtM(widthM, 60.0), AtM(0.0, 60.0)},
                        {Street{.mCentreLine = {AtM(0.0, 0.0), AtM(widthM, 0.0)},
                                .mHalfWidthGu = MetresToGu(kHalfWidthM)}});
        ASSERT_EQ(layout.mBlocks.size(), 1U);
        ASSERT_TRUE(Cut(layout, *file));
        ExpectNoMistake(layout);
        ASSERT_EQ(layout.mLots.size(), count);
        // From west to east, in the order of the Layout.
        for (std::size_t i = 1; i < count; ++i) {
            EXPECT_LT(
                std::ranges::min(layout.mLots[i - 1].mArea.front(), {}, &GridPoint::mEast).mEast,
                std::ranges::min(layout.mLots[i].mArea.front(), {}, &GridPoint::mEast).mEast);
        }
        for (std::uint32_t i = 0; i < count; ++i) {
            const std::optional<std::uint32_t> expected = i % 2 == 1      ? std::optional(i - 1)
                                                          : i + 1 < count ? std::optional(i + 1)
                                                                          : std::nullopt;
            EXPECT_EQ(layout.mLots[i].mPartner, expected) << i;
        }
    }
}

// A side is short when it turns away from the longest side by more than about 53°: by the
// direction (3, 4) against (1, 0) it doesn't, exactly at the limit, and a grid unit either way
// decides.
TEST(Strips, PinsTheLimitForAShortSideOnBothSides) {
    const GridPoint east{.mEast = 1, .mNorth = 0};
    EXPECT_FALSE(IsShortSide(east, {.mEast = 3, .mNorth = 4}));
    EXPECT_TRUE(IsShortSide(east, {.mEast = 3000, .mNorth = 4001}));
    EXPECT_FALSE(IsShortSide(east, {.mEast = 3001, .mNorth = 4000}));
    // Either way round, and against a side that runs the other way.
    EXPECT_TRUE(IsShortSide({.mEast = -7, .mNorth = 0}, {.mEast = -3000, .mNorth = -4001}));
    EXPECT_FALSE(IsShortSide({.mEast = -7, .mNorth = 0}, {.mEast = 3001, .mNorth = -4000}));
    EXPECT_FALSE(IsShortSide(east, {.mEast = -5, .mNorth = 0}));
    EXPECT_TRUE(IsShortSide(east, {.mEast = 0, .mNorth = 9}));
    // At the ends of the grid, without overflow.
    constexpr std::int64_t kFar = std::int64_t{1} << 31;
    EXPECT_TRUE(IsShortSide({.mEast = kFar, .mNorth = -kFar + 1}, {.mEast = kFar, .mNorth = kFar}));
    EXPECT_FALSE(IsShortSide({.mEast = kFar, .mNorth = kFar}, {.mEast = kFar, .mNorth = kFar - 1}));
    // A zero direction is never short.
    EXPECT_FALSE(IsShortSide(east, {}));
    EXPECT_FALSE(IsShortSide({}, east));
}

// The Lots on the short sides of a Block of tenements, at its west and east, end after 30 m, and
// those on the long ones reach the middle of the Block, 42 m. Without `short_side_depth`, the Lots
// of the short sides reach further, and take land from those of the long sides near the corners.
TEST(Strips, EndsTheLotsOfAShortSideAfterShortSideDepth) {
    const KindCase& tenements = kKindCases[0];
    for (const bool shortDepth : {true, false}) {
        SCOPED_TRACE(shortDepth);
        const std::optional<RuleFile> file =
            shortDepth ? Gruenderzeit()
                       : TenementsWith("technique = \"strips\"\nwidth = \"tenement_width\"\n"
                                       "corner_width = \"1.15 * tenement_width\"\nvary = 14\n"
                                       "run = 4\ndepth = 60\nleftover = \"green\"");
        ASSERT_TRUE(file.has_value());
        Layout layout = RectangleBlock(tenements.mKind, tenements.mWidthM, tenements.mDepthM);
        ASSERT_TRUE(Cut(layout, *file));
        const OnSides sorted = SortBySide(layout, tenements.mWidthM, tenements.mDepthM);
        double shortM = 0.0;
        for (const Lot* lot : sorted.mAlong[static_cast<std::size_t>(Side::West)]) {
            shortM = std::max(shortM, ReachM(*lot, std::nullopt, kHalfWidthM));
        }
        for (const Lot* lot : sorted.mAlong[static_cast<std::size_t>(Side::East)]) {
            shortM = std::max(shortM, ReachM(*lot, std::nullopt, kHalfWidthM + tenements.mWidthM));
        }
        if (shortDepth) {
            for (const Lot* lot : sorted.mAlong[static_cast<std::size_t>(Side::South)]) {
                EXPECT_NEAR(ReachM(*lot, kHalfWidthM, std::nullopt), 42.0, kSlackM);
            }
            EXPECT_NEAR(shortM, 30.0, kSlackM);
        } else {
            EXPECT_GT(shortM, 35.0);
        }
    }
}

// A Block of tenements whose south-west corner has a jog of 1 m, as streets that meet a little
// apart leave one. Each corner Lot ends where the sides at its two ends cross, so it reaches no
// further from either street than its street front on the other one, and not along the middle
// between its neighbours down to `depth`.
TEST(Strips, EndsACornerLotWhereItsTwoSidesCross) {
    const std::optional<RuleFile> file = Gruenderzeit();
    ASSERT_TRUE(file.has_value());
    const KindCase& tenements = kKindCases[0];
    const double eastM = tenements.mWidthM + (2.0 * kHalfWidthM);
    const double northM = tenements.mDepthM + (2.0 * kHalfWidthM);
    const Ring outline = {AtM(1.0, 0.0),    AtM(eastM, 0.0), AtM(eastM, northM),
                          AtM(0.0, northM), AtM(0.0, 1.0),   AtM(1.0, 1.0)};
    Path around = outline;
    around.push_back(outline.front());
    Layout layout = OneDistrict(
        kGruenderzeit, "tenements", outline,
        {Street{.mCentreLine = std::move(around), .mHalfWidthGu = MetresToGu(kHalfWidthM)}});
    ASSERT_EQ(layout.mBlocks.size(), 1U);
    ASSERT_TRUE(Cut(layout, *file));
    ExpectNoMistake(layout);
    const OnSides sorted = SortBySide(layout, tenements.mWidthM, tenements.mDepthM);
    ASSERT_EQ(sorted.mCorners.size(), 4U);
    for (const Lot* lot : sorted.mCorners) {
        const double southM = ReachM(*lot, kHalfWidthM, std::nullopt);
        const double northToM = ReachM(*lot, kHalfWidthM + tenements.mDepthM, std::nullopt);
        const double westM = ReachM(*lot, std::nullopt, kHalfWidthM);
        const double eastToM = ReachM(*lot, std::nullopt, kHalfWidthM + tenements.mWidthM);
        EXPECT_NEAR(std::min(southM, northToM), tenements.mCornerWidthM, kSlackM);
        EXPECT_NEAR(std::min(westM, eastToM), tenements.mCornerWidthM, kSlackM);
    }
    EXPECT_EQ(LotsTileTheirBlocks(layout), 1U);
}

// A Block of tenements with a street at its south only gets Lots along it, 100 m / 18 m of them,
// and nowhere else: a front without corners is one side, without corner Lots.
TEST(Strips, CutsABlockWithAStreetOnOneSideOnlyThere) {
    const std::optional<RuleFile> file = Gruenderzeit();
    ASSERT_TRUE(file.has_value());
    Layout layout = OneDistrict(kGruenderzeit, "tenements",
                                {AtM(0.0, 0.0), AtM(100.0, 0.0), AtM(100.0, 90.0), AtM(0.0, 90.0)},
                                {Street{.mCentreLine = {AtM(-20.0, 0.0), AtM(120.0, 0.0)},
                                        .mHalfWidthGu = MetresToGu(kHalfWidthM)}});
    ASSERT_EQ(layout.mBlocks.size(), 1U);
    ASSERT_TRUE(Cut(layout, *file));
    ExpectNoMistake(layout);
    EXPECT_EQ(layout.mLots.size(), 6U);
    const std::optional<Rings> reach = StreetReach(layout);
    ASSERT_TRUE(reach.has_value());
    for (const Lot& lot : layout.mLots) {
        const auto edges = EdgesAtStreet(lot.mArea.front(), *reach);
        EXPECT_FALSE(edges.empty());
        for (const auto& [from, to] : edges) {
            EXPECT_NEAR(GuToMetres(from.mNorth), kHalfWidthM, kSlackM);
            EXPECT_NEAR(GuToMetres(to.mNorth), kHalfWidthM, kSlackM);
        }
        // They end after `depth`.
        EXPECT_NEAR(ReachM(lot, kHalfWidthM, std::nullopt), 60.0, kSlackM);
    }
    EXPECT_FALSE(layout.mOpenLand.empty());
    EXPECT_EQ(LotsTileTheirBlocks(layout), 1U);
}

// An older road runs north along the west of the Block, with a wider street beside it that ends
// where the Block does, 0.7 m short at the road. There the road sticks out beside the end of the
// street, so the Block has a side of 0.7 m along the road. It got a Lot of its own before, under
// 1 m wide, which CheckLayout finds too short to reach a street. The Lot next to it takes its land.
TEST(Strips, GivesASideShorterThanAMetreNoLotOfItsOwn) {
    const std::optional<RuleFile> file = Gruenderzeit();
    ASSERT_TRUE(file.has_value());
    const double endM = 100.0;
    const double stickOutM = 0.7;
    const double roadHalfM = 5.0;
    Layout layout =
        OneDistrict(kGruenderzeit, "tenements",
                    {AtM(0.0, 0.0), AtM(90.0, 0.0), AtM(90.0, endM), AtM(0.0, endM + stickOutM)},
                    {Street{.mCentreLine = {AtM(0.0, -30.0), AtM(0.0, 0.0), AtM(0.0, 200.0)},
                            .mHalfWidthGu = MetresToGu(roadHalfM)},
                     Street{.mCentreLine = {AtM(0.0, 0.0), AtM(1.0, 1.0), AtM(1.0, endM)},
                            .mHalfWidthGu = MetresToGu(11.0)},
                     Street{.mCentreLine = {AtM(0.0, 0.0), AtM(120.0, 0.0)},
                            .mHalfWidthGu = MetresToGu(kHalfWidthM)}});
    ASSERT_EQ(layout.mBlocks.size(), 1U);
    // The side: an edge of the Block of about stickOutM along the road.
    const Ring& block = layout.mBlocks[0].mArea.front();
    bool hasSide = false;
    for (std::size_t i = 0; i < block.size(); ++i) {
        const GridPoint& from = block[i];
        const GridPoint& to = block[(i + 1) % block.size()];
        hasSide = hasSide || (from.mEast == MetresToGu(roadHalfM) && to.mEast == from.mEast &&
                              LengthM(from, to) < 1.0);
    }
    ASSERT_TRUE(hasSide);
    ASSERT_TRUE(Cut(layout, *file));
    ExpectNoMistake(layout);
    EXPECT_GT(layout.mLots.size(), 5U);
    EXPECT_EQ(LotsTileTheirBlocks(layout), 1U);
    // A Lot holds the land beside that side.
    EXPECT_TRUE(std::ranges::any_of(layout.mLots, [&](const Lot& lot) {
        return std::ranges::any_of(lot.mArea.front(), [&](const GridPoint& point) {
            return point.mEast == MetresToGu(roadHalfM) && point.mNorth > MetresToGu(endM);
        });
    }));
}

// A new width of one side never changes another side: a south street wider than the others gives
// its side Lots of 12 m, and the other sides keep their Lots, front for front.
TEST(Strips, ChangesNoOtherSideWithTheWidthOfOne) {
    const std::optional<RuleFile> same = Gruenderzeit();
    const std::optional<RuleFile> southNarrower = TenementsWith(
        "technique = \"strips\"\n"
        "width = [ { when = \"street.width > 17\", do = 12 }, { do = \"tenement_width\" } ]\n"
        "corner_width = \"1.15 * tenement_width\"\nvary = 14\nrun = 4\ndepth = 60\n"
        "short_side_depth = 30\nleftover = \"green\"");
    ASSERT_TRUE(same.has_value());
    ASSERT_TRUE(southNarrower.has_value());
    // The Block of RectangleBlock(140, 84), but its south street is 18 m wide, the others 16 m.
    const double widthM = 140.0;
    const double depthM = 84.0;
    const double eastM = widthM + (2.0 * kHalfWidthM);
    const double northM = depthM + (2.0 * kHalfWidthM);
    const double southM = kHalfWidthM - 9.0;
    const auto street = [](GridPoint from, GridPoint to, double halfWidthM) {
        return Street{.mCentreLine = {from, to}, .mHalfWidthGu = MetresToGu(halfWidthM)};
    };
    const Layout uncut =
        OneDistrict(kGruenderzeit, "tenements",
                    {AtM(0.0, southM), AtM(eastM, southM), AtM(eastM, northM), AtM(0.0, northM)},
                    {street(AtM(0.0, southM), AtM(eastM, southM), 9.0),
                     street(AtM(eastM, southM), AtM(eastM, northM), kHalfWidthM),
                     street(AtM(eastM, northM), AtM(0.0, northM), kHalfWidthM),
                     street(AtM(0.0, northM), AtM(0.0, southM), kHalfWidthM)});
    ASSERT_EQ(uncut.mBlocks.size(), 1U);
    std::array<Layout, 2> cut = {uncut, uncut};
    ASSERT_TRUE(Cut(cut[0], *same));
    ASSERT_TRUE(Cut(cut[1], *southNarrower));
    ExpectNoMistake(cut[1]);
    const std::optional<Rings> reach = StreetReach(uncut);
    ASSERT_TRUE(reach.has_value());
    std::array<OnSides, 2> sorted = {SortBySide(cut[0], widthM, depthM),
                                     SortBySide(cut[1], widthM, depthM)};
    EXPECT_EQ(sorted[0].mCorners.size(), 4U);
    EXPECT_EQ(sorted[1].mCorners.size(), 4U);
    const auto south = static_cast<std::size_t>(Side::South);
    EXPECT_EQ(sorted[0].mAlong[south].size(), 5U);
    EXPECT_EQ(sorted[1].mAlong[south].size(), 8U);
    for (const Side side : {Side::East, Side::North, Side::West}) {
        SCOPED_TRACE(static_cast<int>(side));
        const auto fronts = [&](const OnSides& lots) {
            std::vector<double> frontsM;
            for (const Lot* lot : lots.mAlong[static_cast<std::size_t>(side)]) {
                frontsM.push_back(FrontOnM(*lot, *reach, side, widthM, depthM));
            }
            std::ranges::sort(frontsM);
            return frontsM;
        };
        const std::vector<double> before = fronts(sorted[0]);
        const std::vector<double> after = fronts(sorted[1]);
        EXPECT_FALSE(before.empty());
        ASSERT_EQ(before.size(), after.size());
        for (std::size_t i = 0; i < before.size(); ++i) {
            EXPECT_NEAR(before[i], after[i], kSlackM);
        }
    }
}

// On nets 1 to 10, every District Kind of the Gründerzeit gets Lots that CheckLayout finds no
// mistake in, whose rings are simple, which don't overlap, and which cover their Blocks with the
// leftover; also with the Slider of its width at both ends.
TEST(Strips, CutsNetsOneToTenWithoutAMistakeAlsoWithEachSliderAtBothEnds) {
    const std::optional<RuleFile> shipped = Gruenderzeit();
    ASSERT_TRUE(shipped.has_value());
    std::size_t blocks = 0;
    std::size_t lots = 0;
    for (const auto& [kind, slider] : std::array<std::pair<std::string_view, std::string_view>, 3>{
             {{"tenements", "tenement_width"}, {"rows", "row_width"}, {"villas", "villa_width"}}}) {
        const auto found = std::ranges::find(shipped->mSliders, slider, &SliderDefinition::mName);
        ASSERT_NE(found, shipped->mSliders.end()) << slider;
        for (const std::optional<double> value :
             {std::optional<double>{}, std::optional(found->mMin), std::optional(found->mMax)}) {
            RuleFile file = *shipped;
            if (value.has_value()) {
                std::ranges::find(file.mSliders, slider, &SliderDefinition::mName)->mValue = *value;
            }
            for (std::uint64_t net = 1; net <= 10; ++net) {
                SCOPED_TRACE(std::format("net {} of {}, {} = {}", net, kind, slider,
                                         value.value_or(found->mValue)));
                Layout layout = Bent(kGruenderzeit, kind, net);
                ASSERT_TRUE(Cut(layout, file));
                ExpectNoMistake(layout);
                blocks += LotsTileTheirBlocks(layout);
                lots += layout.mLots.size();
            }
        }
    }
    EXPECT_EQ(blocks, 3U * 3U * 10U * 36U);
    EXPECT_GT(lots, blocks * 4U);
}

// A Block of rows whose west side leans by 4.6 m. The land that is left to the third Lot at its
// south, behind the Lots of the west side, hangs on the rest of it by a single point of the grid.
// It is no part of the Lot, whose ring would touch itself there, and stays green.
TEST(Strips, LeavesOutLandThatHangsOnALotByOnePoint) {
    const std::optional<RuleFile> file = Gruenderzeit();
    ASSERT_TRUE(file.has_value());
    const Ring outline = {AtM(0.0, 0.0), AtM(182.0, 0.0), AtM(182.0, 96.0), AtM(-4.6, 96.0)};
    Path around = outline;
    around.push_back(outline.front());
    Layout layout = OneDistrict(
        kGruenderzeit, "rows", outline,
        {Street{.mCentreLine = std::move(around), .mHalfWidthGu = MetresToGu(kHalfWidthM)}});
    ASSERT_EQ(layout.mBlocks.size(), 1U);
    ASSERT_TRUE(Cut(layout, *file));
    ExpectNoMistake(layout);
    EXPECT_EQ(layout.mLots.size(), 54U);
    EXPECT_EQ(LotsTileTheirBlocks(layout), 1U);
}

// Pins the Layouts of three nets, so that each system the tests run on has to give the same ones
// (ADR 0001). A change to the technique changes them.
TEST(Strips, GivesTheSameLayoutOnEverySystem) {
    const std::optional<RuleFile> file = Gruenderzeit();
    ASSERT_TRUE(file.has_value());
    const std::array<std::array<std::uint64_t, 3>, 3> hashes = {{
        {0xe6dbbb61ea66e339, 0x4eace2c361277aff, 0xf79c78913e9760a2},
        {0x3a6751cafa3c791e, 0x032c909ab22ee9d9, 0xb0499e3c73b9fdf4},
        {0xc11caf09948f432c, 0x1397f62355e58423, 0x91f662de8aaaa5eb},
    }};
    const std::array<std::uint64_t, 3> nets = {3, 5, 8};
    for (std::size_t net = 0; net < nets.size(); ++net) {
        for (std::size_t kind = 0; kind < kKindCases.size(); ++kind) {
            SCOPED_TRACE(std::format("net {} of {}", nets[net], kKindCases[kind].mKind));
            Layout layout = Bent(kGruenderzeit, kKindCases[kind].mKind, nets[net]);
            ASSERT_TRUE(Cut(layout, *file));
            EXPECT_EQ(HashLayout(layout), hashes[net][kind])
                << std::format("{:#018x}", HashLayout(layout));
        }
    }
}

TEST(Strips, GivesTheSameLayoutWithOneAndEightThreads) {
    const std::optional<RuleFile> file = Gruenderzeit();
    ASSERT_TRUE(file.has_value());
    ThreadPool one(1);
    ThreadPool eight(8);
    for (const std::string_view kind : {"tenements", "rows", "villas"}) {
        SCOPED_TRACE(kind);
        Layout expected = Bent(kGruenderzeit, kind);
        ASSERT_TRUE(Cut(expected, *file, &one));
        Layout layout = Bent(kGruenderzeit, kind);
        ASSERT_TRUE(Cut(layout, *file, &eight));
        EXPECT_EQ(layout, expected);
        EXPECT_EQ(HashLayout(layout), HashLayout(expected));
        EXPECT_FALSE(layout.mLots.empty());
    }
}

TEST(Strips, ReturnsAMistakeForValuesThatCantBeUsed) {
    const std::array<std::pair<std::string, std::string_view>, 8> cases = {{
        {"technique = \"strips\"\ndepth = 60\nleftover = \"green\"", "have no width"},
        {"technique = \"strips\"\nwidth = 18\nleftover = \"green\"", "have no depth"},
        {"technique = \"strips\"\nwidth = 18\ndepth = 60",
         "don't say what happens to the leftover"},
        {"technique = \"strips\"\nwidth = [ { when = \"floors is 4\", do = 18 }, { do = 20 } ]\n"
         "depth = 60\nleftover = \"green\"",
         "The width of the lots of the District Kind tenements names the Choice floors"},
        {"technique = \"strips\"\nwidth = [ { chance = 50, do = 18 }, { do = 20 } ]\n"
         "depth = 60\nleftover = \"green\"",
         "The width of the lots of the District Kind tenements has a chance"},
        {"technique = \"strips\"\nwidth = 18\ndepth = 60\nrun = 2.5\nleftover = \"green\"",
         "The run of the lots of the District Kind tenements gives no whole number"},
        {"technique = \"strips\"\nwidth = 18\ndepth = 60\nvary = 100\nleftover = \"green\"",
         "gives no percentage from 0 to below 100"},
        {"technique = \"strips\"\nwidth = 18\ndepth = 60\nshort_side_depth = -1\n"
         "leftover = \"green\"",
         "The short_side_depth of the lots of the District Kind tenements gives no length from 0"},
    }};
    for (const auto& [lots, words] : cases) {
        SCOPED_TRACE(lots);
        const std::optional<RuleFile> file = TenementsWith(lots);
        ASSERT_TRUE(file.has_value());
        Layout layout = Bent(kGruenderzeit, "tenements");
        const Layout before = layout;
        const Result<void> added = AddLots(layout, 0, *file, kSeed, Facts(), nullptr);
        ASSERT_FALSE(added.has_value());
        EXPECT_EQ(added.error().mCode, ErrorCode::OutOfRange);
        EXPECT_NE(added.error().mMessage.find(words), std::string::npos) << added.error().mMessage;
        EXPECT_EQ(layout, before);
    }
}

// Without `corner_width`, `vary` and `run`, a Block of tenements gets no corner Lots, and all
// Lots of a side are equally wide.
TEST(Strips, CutsWithoutCornerLotsAndEquallyWideWithoutTheValuesThatMayBeMissing) {
    const std::optional<RuleFile> file =
        TenementsWith("technique = \"strips\"\nwidth = 18\ndepth = 60\nleftover = \"green\"");
    ASSERT_TRUE(file.has_value());
    const KindCase& tenements = kKindCases[0];
    Layout layout = RectangleBlock(tenements.mKind, tenements.mWidthM, tenements.mDepthM);
    ASSERT_TRUE(Cut(layout, *file));
    ExpectNoMistake(layout);
    const OnSides sorted = SortBySide(layout, tenements.mWidthM, tenements.mDepthM);
    EXPECT_TRUE(sorted.mCorners.empty());
    const std::optional<Rings> reach = StreetReach(layout);
    ASSERT_TRUE(reach.has_value());
    // 140 m / 18 m makes 8 Lots of 17.5 m, and 84 m / 18 m 5 of 16.8 m.
    for (const auto& [side, count, widthM] :
         {std::tuple{Side::South, 8U, 17.5}, std::tuple{Side::West, 5U, 16.8}}) {
        const std::vector<const Lot*>& along = sorted.mAlong[static_cast<std::size_t>(side)];
        EXPECT_EQ(along.size(), count);
        for (const Lot* lot : along) {
            EXPECT_NEAR(FrontOnM(*lot, *reach, side, tenements.mWidthM, tenements.mDepthM), widthM,
                        kSlackM);
        }
    }
}

// ---- whole_block

namespace {

std::optional<RuleFile> Contemporary() {
    return ReadBuiltInOfEra(kContemporary);
}

// The bent net of apartments, with an Amenity on Block 7 and a hole in Block 3.
Layout Apartments() {
    Layout layout = Bent(kContemporary, "apartments");
    layout.mBlocks[7].mAmenity = AmenityKind::School;
    const Ring& outer = layout.mBlocks[3].mArea.front();
    const auto [west, east] = std::ranges::minmax(outer, {}, &GridPoint::mEast);
    const auto [south, north] = std::ranges::minmax(outer, {}, &GridPoint::mNorth);
    const std::int64_t middleEast = (west.mEast + east.mEast) / 2;
    const std::int64_t middleNorth = (south.mNorth + north.mNorth) / 2;
    const std::int64_t halfGu = MetresToGu(5.0);
    const Ring hole = {{.mEast = middleEast - halfGu, .mNorth = middleNorth - halfGu},
                       {.mEast = middleEast + halfGu, .mNorth = middleNorth - halfGu},
                       {.mEast = middleEast + halfGu, .mNorth = middleNorth + halfGu},
                       {.mEast = middleEast - halfGu, .mNorth = middleNorth + halfGu}};
    const std::optional<Rings> holed =
        Boolean(BooleanOperation::Difference, layout.mBlocks[3].mArea, std::span(&hole, 1));
    EXPECT_TRUE(holed.has_value());
    if (holed.has_value()) {
        layout.mBlocks[3].mArea = *holed;
    }
    return layout;
}

PlacementSettings Settings(const Layout& layout) {
    return PlacementSettings{
        .mSeed = kSeed, .mPhase = 0, .mPhaseFacts = Facts(), .mCentre = layout.mCentre};
}

} // namespace

TEST(WholeBlock, GivesEachBlockWithoutAnAmenityOneLotEqualToIt) {
    const std::optional<RuleFile> file = Contemporary();
    ASSERT_TRUE(file.has_value());
    for (const std::string_view kind : {"apartments", "inner_city"}) {
        SCOPED_TRACE(kind);
        Layout layout = Apartments();
        layout.mDistricts[0].mDistrictKind = std::string(kind);
        ASSERT_EQ(layout.mBlocks[3].mArea.size(), 2U);
        const std::size_t openBefore = layout.mOpenLand.size();
        ASSERT_TRUE(Cut(layout, *file));
        ExpectNoMistake(layout);
        ASSERT_EQ(layout.mLots.size(), layout.mBlocks.size() - 1);
        for (const Lot& lot : layout.mLots) {
            EXPECT_NE(lot.mBlock, 7U);
            EXPECT_EQ(lot.mArea, layout.mBlocks[lot.mBlock].mArea);
            EXPECT_FALSE(lot.mPartner.has_value());
            EXPECT_TRUE(lot.mKeptChoices.empty());
        }
        EXPECT_EQ(layout.mOpenLand.size(), openBefore);
    }
}

// PlaceDistrict places on the Lots of `whole_block` what it places on the same Lots made by hand.
TEST(WholeBlock, LetsPlaceDistrictPlaceWhatItPlacesOnSuchLotsMadeByHand) {
    const std::optional<RuleFile> file = Contemporary();
    ASSERT_TRUE(file.has_value());
    for (const std::string_view kind : {"apartments", "inner_city"}) {
        SCOPED_TRACE(kind);
        Layout cut = Apartments();
        cut.mDistricts[0].mDistrictKind = std::string(kind);
        Layout byHand = cut;
        ASSERT_TRUE(Cut(cut, *file));
        for (std::uint32_t block = 0; block < byHand.mBlocks.size(); ++block) {
            if (!byHand.mBlocks[block].mAmenity.has_value()) {
                byHand.mLots.push_back(Lot{.mBlock = block, .mArea = byHand.mBlocks[block].mArea});
            }
        }
        const std::span<const RuleFile> files(&*file, 1);
        ASSERT_TRUE(PlaceDistrict(cut, 0, files, Settings(cut), nullptr).has_value());
        ASSERT_TRUE(PlaceDistrict(byHand, 0, files, Settings(byHand), nullptr).has_value());
        EXPECT_GT(cut.mFootprints.size(), 30U);
        EXPECT_EQ(cut, byHand);
        ExpectNoMistake(cut);
    }
}

// ---- Plans

namespace {

// What PlaceDistrict built on the Lots of a District.
struct Built {
    std::size_t mLots = 0;
    std::size_t mLotsWithout = 0;
    std::size_t mMainBuildings = 0;
    std::size_t mBlocks = 0;
    std::size_t mBlocksBuiltOn = 0;
};

Built Count(const Layout& layout) {
    Built built{.mLots = layout.mLots.size(), .mBlocks = layout.mBlocks.size()};
    std::vector<std::size_t> mainOfLot(layout.mLots.size(), 0);
    for (const Footprint& footprint : layout.mFootprints) {
        if (footprint.mPart == BuildingPart::MainBuilding) {
            ++mainOfLot[footprint.mLot];
            ++built.mMainBuildings;
        }
    }
    std::vector<bool> builtOn(layout.mBlocks.size(), false);
    for (std::size_t lot = 0; lot < layout.mLots.size(); ++lot) {
        built.mLotsWithout += mainOfLot[lot] == 0 ? 1U : 0U;
        if (mainOfLot[lot] > 0) {
            builtOn[layout.mLots[lot].mBlock] = true;
        }
    }
    built.mBlocksBuiltOn = static_cast<std::size_t>(std::ranges::count(builtOn, true));
    return built;
}

} // namespace

// Net 5 for the five District Kinds, before and after AddLots and PlaceDistrict, with what was
// built.
TEST(Strips, DrawsPlansOfOneNetWithLotsAndBuildingsForFiveDistrictKinds) {
    const std::optional<RuleFile> gruenderzeit = Gruenderzeit();
    const std::optional<RuleFile> contemporary = Contemporary();
    ASSERT_TRUE(gruenderzeit.has_value());
    ASSERT_TRUE(contemporary.has_value());
    for (const auto& [era, kind] : std::array<std::pair<std::string_view, std::string_view>, 5>{
             {{kGruenderzeit, "tenements"},
              {kGruenderzeit, "rows"},
              {kGruenderzeit, "villas"},
              {kContemporary, "apartments"},
              {kContemporary, "inner_city"}}}) {
        SCOPED_TRACE(kind);
        const RuleFile& file = era == kGruenderzeit ? *gruenderzeit : *contemporary;
        Layout layout = Bent(era, kind);
        WritePlan(layout, std::format("lots-{}-before.png", kind));
        ASSERT_TRUE(Cut(layout, file));
        ASSERT_TRUE(
            PlaceDistrict(layout, 0, std::span(&file, 1), Settings(layout), nullptr).has_value());
        ExpectNoMistake(layout);
        WritePlan(layout, std::format("lots-{}-after.png", kind));
        const Built built = Count(layout);
        std::cout << std::format(
            "{}: {} Lots, {} without a Main Building; {} Main Buildings on {} Blocks, {:.1f} a "
            "Block; {} of {} Blocks built on\n",
            kind, built.mLots, built.mLotsWithout, built.mMainBuildings, built.mBlocks,
            static_cast<double>(built.mMainBuildings) / static_cast<double>(built.mBlocks),
            built.mBlocksBuiltOn, built.mBlocks);
        EXPECT_GT(built.mMainBuildings, 0U);
    }
}
