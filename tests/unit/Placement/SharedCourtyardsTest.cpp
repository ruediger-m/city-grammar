#include "Placement/SharedCourtyards.hpp"

#include "Geometry/Clipper.hpp"
#include "Geometry/Grid.hpp"
#include "Geometry/Int128.hpp"
#include "Geometry/Polygon.hpp"
#include "HandMadeLots.hpp"
#include "Layout/Layout.hpp"
#include "Layout/LayoutCheck.hpp"
#include "Layout/LotFrame.hpp"
#include "Layout/StreetLand.hpp"
#include "Placement/DistrictPlacement.hpp"
#include "Placement/Placement.hpp"
#include "Plan/DrawLayout.hpp"
#include "Rules/RuleFile.hpp"
#include "SharedCourtyardBlocks.hpp"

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
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <tuple>
#include <utility>
#include <vector>

using CityGrammar::EncodePng;
using CityGrammar::Executor;
using CityGrammar::PlanImage;
using CityGrammar::RasterisePlan;
using CityGrammar::Result;
using CityGrammar::Rgba8;
using CityGrammar::ThreadPool;
using CityGrammar::Detail::AddSharedCourtyard;
using CityGrammar::Detail::Boolean;
using CityGrammar::Detail::BooleanAreas;
using CityGrammar::Detail::BooleanOperation;
using CityGrammar::Detail::Centroid;
using CityGrammar::Detail::CheckLayout;
using CityGrammar::Detail::CutsWholeBlocks;
using CityGrammar::Detail::DistanceM;
using CityGrammar::Detail::DistrictKind;
using CityGrammar::Detail::DrawLayout;
using CityGrammar::Detail::Footpath;
using CityGrammar::Detail::Footprint;
using CityGrammar::Detail::GridPoint;
using CityGrammar::Detail::GuToMetres;
using CityGrammar::Detail::Int128;
using CityGrammar::Detail::Layout;
using CityGrammar::Detail::Locate;
using CityGrammar::Detail::LotFrame;
using CityGrammar::Detail::LotPlacement;
using CityGrammar::Detail::MetresToGu;
using CityGrammar::Detail::OpenLand;
using CityGrammar::Detail::OpenLandKind;
using CityGrammar::Detail::PlaceDistrict;
using CityGrammar::Detail::PlacementSettings;
using CityGrammar::Detail::PlaygroundAt;
using CityGrammar::Detail::PointNearerSegment;
using CityGrammar::Detail::ReadRuleFile;
using CityGrammar::Detail::Ring;
using CityGrammar::Detail::Rings;
using CityGrammar::Detail::RingSide;
using CityGrammar::Detail::RingsNearer;
using CityGrammar::Detail::RuleFile;
using CityGrammar::Detail::SegmentsNearer;
using CityGrammar::Detail::SharedCourtyardFrame;
using CityGrammar::Detail::SharedCourtyardSite;
using CityGrammar::Detail::SignedSquareMetres;
using CityGrammar::Detail::SquaredLength;
using CityGrammar::Detail::StreetEdges;
using CityGrammar::Detail::StreetReach;
using CityGrammar::Detail::Tree;
using CityGrammar::Detail::TwiceSignedArea;
using HandMadeLots::AtM;
using HandMadeLots::RectangleM;
using SharedCourtyardBlocks::ApartmentsPattern;
using SharedCourtyardBlocks::BlockSpec;
using SharedCourtyardBlocks::ChangedRules;
using SharedCourtyardBlocks::InnerCityPattern;
using SharedCourtyardBlocks::MakeBlock;

namespace {

// The numbers of the ticket, written out here rather than taken from
// Placement/SharedCourtyards.hpp, so that a wrong one there shows.
constexpr double kPlaygroundFromBuildingM = 3.0;
constexpr double kPlaygroundFromEdgeM = 8.0;
constexpr double kPlaygroundGridM = 4.0;
constexpr double kFootpathWidthM = 2.4;
constexpr double kFootpathFromCornerM = 6.0;
constexpr double kFootpathFromBuildingM = 2.5;
constexpr double kFootpathApartM = 32.0;
constexpr std::size_t kMostFootpaths = 4;
constexpr double kTreeFromEdgeM = 2.0;
constexpr double kTreeFromBuildingM = 4.0;
constexpr double kTreeFromPlaygroundM = 2.0;
constexpr double kTreeFromFootpathM = 2.6;
constexpr double kTreeFromTreeM = 6.0;
constexpr double kSharedCourtyardCrownMinM = 2.2;
constexpr double kSharedCourtyardCrownMaxM = 3.4;

PlacementSettings Settings(std::uint64_t seed) {
    return PlacementSettings{
        .mSeed = seed,
        .mPhase = 0,
        .mPhaseFacts = {.mRank = "big_city", .mRegion = "north", .mMainBuildings = 4000.0},
        .mCentre = AtM(0.0, 0.0),
        .mBlockSides = {}};
}

// The Rule File of `text`, failing the test on a mistake.
std::optional<RuleFile> Read(const std::string& text) {
    const Result<RuleFile> read = ReadRuleFile(text);
    if (!read.has_value()) {
        ADD_FAILURE() << read.error().mMessage;
        return std::nullopt;
    }
    return read.value();
}

// The Layout of `spec` placed with `file` and `seed` on `executor`, or std::nullopt when that
// fails, which adds a failure to the test.
std::optional<Layout> Placed(const BlockSpec& spec, const RuleFile& file, std::uint64_t seed,
                             Executor* executor = nullptr) {
    Layout layout = MakeBlock(spec);
    const Result<void> placed =
        PlaceDistrict(layout, 0, std::span(&file, 1), Settings(seed), executor);
    if (!placed.has_value()) {
        ADD_FAILURE() << placed.error().mMessage;
        return std::nullopt;
    }
    return layout;
}

// `images` side by side, their tops level, with a white gap between them.
PlanImage SideBySide(std::span<const PlanImage> images) {
    constexpr std::size_t kGapPx = 16;
    std::size_t width = 0;
    std::size_t height = 0;
    for (const PlanImage& image : images) {
        width += static_cast<std::size_t>(image.mWidth) + (width > 0 ? kGapPx : 0);
        height = std::max(height, static_cast<std::size_t>(image.mHeight));
    }
    PlanImage joined{.mWidth = static_cast<std::int32_t>(width),
                     .mHeight = static_cast<std::int32_t>(height),
                     .mPixels = std::vector<Rgba8>(
                         width * height, Rgba8{.mRed = 255, .mGreen = 255, .mBlue = 255})};
    std::size_t left = 0;
    for (const PlanImage& image : images) {
        const auto imageWidth = static_cast<std::size_t>(image.mWidth);
        for (std::size_t row = 0; row < static_cast<std::size_t>(image.mHeight); ++row) {
            for (std::size_t column = 0; column < imageWidth; ++column) {
                joined.mPixels[(row * width) + left + column] =
                    image.mPixels[(row * imageWidth) + column];
            }
        }
        left += imageWidth + kGapPx;
    }
    return joined;
}

} // namespace

TEST(SharedCourtyards, DrawsAPlanOfEachPatternOfTheApartmentsAndTheInnerCity) {
    struct Kind {
        std::string_view mName;
        double mWidthM;
        double mDepthM;
        std::array<std::string_view, 3> mPatterns;
    };
    const std::array<Kind, 2> kinds = {{{.mName = "apartments",
                                         .mWidthM = 140.0,
                                         .mDepthM = 100.0,
                                         .mPatterns = {"open_edge", "freestanding", "rows"}},
                                        {.mName = "inner_city",
                                         .mWidthM = 98.0,
                                         .mDepthM = 66.0,
                                         .mPatterns = {"closed", "one_side_open", "two_angles"}}}};
    std::size_t written = 0;
    for (const Kind& kind : kinds) {
        std::vector<PlanImage> images;
        for (const std::string_view pattern : kind.mPatterns) {
            SCOPED_TRACE(pattern);
            const auto [from, to] =
                kind.mName == "apartments" ? ApartmentsPattern(pattern) : InnerCityPattern(pattern);
            const std::array<std::pair<std::string_view, std::string_view>, 1> changes = {
                {{from, to}}};
            const std::optional<RuleFile> file = Read(ChangedRules(changes));
            ASSERT_TRUE(file.has_value());
            const std::optional<Layout> layout =
                Placed(BlockSpec{.mDistrictKind = std::string(kind.mName),
                                 .mWidthM = kind.mWidthM,
                                 .mDepthM = kind.mDepthM,
                                 .mLeanM = 12.0},
                       *file, 3);
            ASSERT_TRUE(layout.has_value());
            EXPECT_TRUE(CheckLayout(*layout).empty());
            images.push_back(RasterisePlan(DrawLayout(*layout), 700));
        }
        const Result<std::vector<std::uint8_t>> png = EncodePng(SideBySide(images));
        ASSERT_TRUE(png.has_value());
        std::ofstream out(std::string(CITY_GRAMMAR_TEST_OUTPUT "/shared-courtyards-") +
                              std::string(kind.mName) + ".png",
                          std::ios::binary);
        out.write(reinterpret_cast<const char*>(png->data()),
                  static_cast<std::streamsize>(png->size()));
        EXPECT_TRUE(out.good());
        ++written;
    }
    EXPECT_EQ(written, 2U);
}

namespace {

// The text that makes the District Kinds of contemporary.toml cut their Blocks by a technique
// other than `whole_block`, so that their shared courtyards stay as they were before.
constexpr std::string_view kWholeBlock = "lots = { technique = \"whole_block\" }";
constexpr std::string_view kNoWholeBlock = "lots = { technique = \"none\" }";

// contemporary.toml as it is, and with no shared courtyards: the same buildings and open land,
// without the playground, the footpaths and the trees.
struct Files {
    RuleFile mWith;
    RuleFile mWithout;
};

std::optional<Files> ReadFiles() {
    const std::optional<RuleFile> with = Read(ChangedRules());
    // Both District Kinds that cut whole Blocks.
    const std::array<std::pair<std::string_view, std::string_view>, 2> off = {
        {{kWholeBlock, kNoWholeBlock}, {kWholeBlock, kNoWholeBlock}}};
    const std::optional<RuleFile> without = Read(ChangedRules(off));
    if (!with.has_value() || !without.has_value()) {
        return std::nullopt;
    }
    return Files{.mWith = *with, .mWithout = *without};
}

// The Blocks of the tests: of each District Kind that cuts whole Blocks, of three sizes, each with
// streets all round, with a leaning east side, and with a leaning east side and streets only along
// two sides.
std::vector<BlockSpec> Blocks() {
    std::vector<BlockSpec> blocks;
    for (const std::string_view kind : {"apartments", "inner_city"}) {
        for (const auto& [widthM, depthM] :
             {std::pair{100.0, 76.0}, std::pair{98.0, 66.0}, std::pair{140.0, 100.0}}) {
            for (const auto& [leanM, allRound] :
                 {std::pair{0.0, true}, std::pair{12.0, true}, std::pair{9.0, false}}) {
                blocks.push_back(BlockSpec{.mDistrictKind = std::string(kind),
                                           .mWidthM = widthM,
                                           .mDepthM = depthM,
                                           .mLeanM = leanM,
                                           .mStreetsAllRound = allRound});
            }
        }
    }
    return blocks;
}

constexpr std::uint64_t kSeeds = 50;

// The open land of `layout` of the kind `kind`.
std::vector<const OpenLand*> OfKind(const Layout& layout, OpenLandKind kind) {
    std::vector<const OpenLand*> found;
    for (const OpenLand& land : layout.mOpenLand) {
        if (land.mKind == kind) {
            found.push_back(&land);
        }
    }
    return found;
}

// The rings of all open land of `layout` of the kind `kind`.
Rings RingsOfKind(const Layout& layout, OpenLandKind kind) {
    Rings rings;
    for (const OpenLand* land : OfKind(layout, kind)) {
        rings.insert(rings.end(), land->mArea.begin(), land->mArea.end());
    }
    return rings;
}

// InsideArea, NearerEdges and NearerRegion answer the questions of Placement/SharedCourtyards.cpp
// again, written here rather than taken from there, so that a mistake there shows.

// Whether `point` lies inside the area `area`, an outer ring and its holes, on no edge.
bool InsideArea(const Rings& area, const GridPoint& point) {
    return !area.empty() && Locate(area.front(), point) == RingSide::Inside &&
           std::all_of(area.begin() + 1, area.end(), [&point](const Ring& hole) {
               return Locate(hole, point) == RingSide::Outside;
           });
}

// Whether the segment from `from` to `to` comes nearer than `distanceGu` to any edge of `rings`.
bool NearerEdges(const GridPoint& from, const GridPoint& to, const Rings& rings,
                 std::int64_t distanceGu) {
    for (const Ring& ring : rings) {
        for (std::size_t i = 0; i < ring.size(); ++i) {
            if (SegmentsNearer(from, to, ring[i], ring[(i + 1) % ring.size()], distanceGu)) {
                return true;
            }
        }
    }
    return false;
}

// Whether the segment from `from` to `to` comes nearer than `distanceGu` to the region of `ring`.
bool NearerRegion(const GridPoint& from, const GridPoint& to, const Ring& ring,
                  std::int64_t distanceGu) {
    return Locate(ring, from) != RingSide::Outside || NearerEdges(from, to, {ring}, distanceGu);
}

// Whether the playground `ring` fits in Block 0 of `before`, the Layout without shared courtyards,
// tried exactly and without shortcuts: on its green land, at least kPlaygroundFromEdgeM from the
// edge of the Block and kPlaygroundFromBuildingM from every building.
bool Fits(const Layout& before, const Ring& ring) {
    const Rings& block = before.mBlocks[0].mArea;
    if (!std::ranges::all_of(ring,
                             [&](const GridPoint& corner) { return InsideArea(block, corner); })) {
        return false;
    }
    for (std::size_t i = 0; i < ring.size(); ++i) {
        if (NearerEdges(ring[i], ring[(i + 1) % ring.size()], block,
                        MetresToGu(kPlaygroundFromEdgeM))) {
            return false;
        }
    }
    for (const Footprint& footprint : before.mFootprints) {
        if (RingsNearer(ring, footprint.mOutline, MetresToGu(kPlaygroundFromBuildingM))) {
            return false;
        }
    }
    const std::optional<Rings> common = Boolean(BooleanOperation::Intersection, Rings{ring},
                                                RingsOfKind(before, OpenLandKind::Green));
    EXPECT_TRUE(common.has_value());
    return common.has_value() && TwiceSignedArea(*common) == TwiceSignedArea(Rings{ring});
}

// The sum of the areas of all open land of `layout`, twice, in square grid units.
Int128 TwiceOpenLand(const Layout& layout) {
    Int128 sum;
    for (const OpenLand& land : layout.mOpenLand) {
        sum = sum + TwiceSignedArea(land.mArea);
    }
    return sum;
}

// What CheckSharedCourtyard found, to show that its checks ran.
struct Seen {
    std::size_t mBlocks = 0;
    std::size_t mPlaygrounds = 0;
    std::size_t mFootpaths = 0;
    std::size_t mTrees = 0;
};

// Checks the shared courtyard of Block 0 of `after` against `before`, the same Layout placed
// without shared courtyards, as Placement/SharedCourtyards.hpp says.
void CheckSharedCourtyard(const Layout& before, const Layout& after, Seen& seen) {
    ++seen.mBlocks;
    EXPECT_TRUE(CheckLayout(after).empty());
    // No Footprint changes, nor anything else that was there.
    EXPECT_EQ(after.mFootprints, before.mFootprints);
    EXPECT_EQ(after.mWalls, before.mWalls);
    EXPECT_TRUE(before.mTrees.empty());
    EXPECT_TRUE(before.mFootpaths.empty());
    const Rings& block = after.mBlocks[0].mArea;

    // Open land: the same in all, none overlapping.
    EXPECT_EQ(TwiceOpenLand(after), TwiceOpenLand(before));
    for (std::size_t i = 0; i < after.mOpenLand.size(); ++i) {
        for (std::size_t j = i + 1; j < after.mOpenLand.size(); ++j) {
            const std::optional<Rings> common = Boolean(
                BooleanOperation::Intersection, after.mOpenLand[i].mArea, after.mOpenLand[j].mArea);
            ASSERT_TRUE(common.has_value());
            EXPECT_EQ(TwiceSignedArea(*common), Int128(0)) << i << " " << j;
        }
    }

    // The playground: at most one, of 150 square metres, where it fits.
    const std::vector<const OpenLand*> playgrounds = OfKind(after, OpenLandKind::Playground);
    ASSERT_LE(playgrounds.size(), 1U);
    std::optional<Ring> playground;
    if (!playgrounds.empty()) {
        ++seen.mPlaygrounds;
        ASSERT_EQ(playgrounds[0]->mArea.size(), 1U);
        playground = playgrounds[0]->mArea.front();
        EXPECT_EQ(playground->size(), 4U);
        // Each corner is rounded to the grid, which changes the area by less than its sides,
        // 49 m, times a grid unit.
        EXPECT_NEAR(CityGrammar::Detail::TwiceAreaToSquareMetres(TwiceSignedArea(*playground)),
                    150.0, 0.05);
        EXPECT_TRUE(Fits(before, *playground));
    } else {
        EXPECT_TRUE(after.mFootpaths.empty());
    }

    // The footpaths.
    EXPECT_LE(after.mFootpaths.size(), kMostFootpaths);
    const std::optional<Rings> reach = StreetReach(after);
    ASSERT_TRUE(reach.has_value());
    const std::vector<std::size_t> streets = StreetEdges(block.front(), *reach);
    for (std::size_t i = 0; i < after.mFootpaths.size(); ++i) {
        ++seen.mFootpaths;
        const Footpath& footpath = after.mFootpaths[i];
        EXPECT_EQ(footpath.mHalfWidthGu, MetresToGu(kFootpathWidthM / 2.0));
        ASSERT_EQ(footpath.mCentreLine.size(), 2U);
        const GridPoint& start = footpath.mCentreLine.front();
        const GridPoint& end = footpath.mCentreLine.back();
        // It starts on a side at a street, rounded to the grid, and at least kFootpathFromCornerM
        // from either end of it, but for that rounding.
        const Ring& outline = block.front();
        EXPECT_TRUE(std::ranges::any_of(streets, [&](std::size_t edge) {
            const GridPoint& from = outline[edge];
            const GridPoint& to = outline[(edge + 1) % outline.size()];
            const std::int64_t cornerGu = MetresToGu(kFootpathFromCornerM) - 1;
            return PointNearerSegment(start, from, to, 2) &&
                   !PointNearerSegment(from, start, start, cornerGu) &&
                   !PointNearerSegment(to, start, start, cornerGu);
        })) << i;
        // It ends on the edge of the playground, but for the rounding to the grid, and its line
        // runs towards its middle.
        ASSERT_TRUE(playground.has_value());
        EXPECT_TRUE(NearerEdges(end, end, {*playground}, 2)) << i;
        const std::optional<GridPoint> middle = Centroid(Rings{*playground});
        ASSERT_TRUE(middle.has_value());
        const double alongEast = GuToMetres(end.mEast - start.mEast);
        const double alongNorth = GuToMetres(end.mNorth - start.mNorth);
        const double crossM = ((alongEast * GuToMetres(middle->mNorth - start.mNorth)) -
                               (alongNorth * GuToMetres(middle->mEast - start.mEast))) /
                              std::sqrt((alongEast * alongEast) + (alongNorth * alongNorth));
        EXPECT_LT(std::abs(crossM), 0.01) << i;
        // Its centre line keeps from every building.
        for (const Footprint& footprint : after.mFootprints) {
            EXPECT_FALSE(
                NearerRegion(start, end, footprint.mOutline, MetresToGu(kFootpathFromBuildingM)))
                << i;
        }
        // Its start keeps from those of the others.
        const std::int64_t apartGu = MetresToGu(kFootpathApartM);
        for (std::size_t j = 0; j < i; ++j) {
            EXPECT_GE(SquaredLength(start, after.mFootpaths[j].mCentreLine.front()),
                      static_cast<std::uint64_t>(apartGu * apartGu))
                << i << " " << j;
        }
    }

    // The trees.
    const std::vector<const OpenLand*> green = OfKind(after, OpenLandKind::Green);
    for (std::size_t i = 0; i < after.mTrees.size(); ++i) {
        ++seen.mTrees;
        const Tree& tree = after.mTrees[i];
        const GridPoint& place = tree.mPlace;
        EXPECT_GE(tree.mCrownRadiusGu, MetresToGu(kSharedCourtyardCrownMinM)) << i;
        EXPECT_LE(tree.mCrownRadiusGu, MetresToGu(kSharedCourtyardCrownMaxM)) << i;
        EXPECT_TRUE(std::ranges::any_of(green, [&](const OpenLand* land) {
            return InsideArea(land->mArea, place);
        })) << i;
        EXPECT_FALSE(NearerEdges(place, place, block, MetresToGu(kTreeFromEdgeM))) << i;
        for (const Footprint& footprint : after.mFootprints) {
            EXPECT_FALSE(
                NearerRegion(place, place, footprint.mOutline, MetresToGu(kTreeFromBuildingM)))
                << i;
        }
        if (playground.has_value()) {
            EXPECT_FALSE(NearerRegion(place, place, *playground, MetresToGu(kTreeFromPlaygroundM)))
                << i;
        }
        for (const Footpath& footpath : after.mFootpaths) {
            EXPECT_FALSE(PointNearerSegment(place, footpath.mCentreLine.front(),
                                            footpath.mCentreLine.back(),
                                            MetresToGu(kTreeFromFootpathM)))
                << i;
        }
        const std::int64_t treeGu = MetresToGu(kTreeFromTreeM);
        for (std::size_t j = 0; j < i; ++j) {
            EXPECT_GE(SquaredLength(place, after.mTrees[j].mPlace),
                      static_cast<std::uint64_t>(treeGu * treeGu))
                << i << " " << j;
        }
    }
}

} // namespace

TEST(SharedCourtyards, KeepsEveryDistanceOnBlocksOfBothDistrictKindsAndThreeSizes) {
    const std::optional<Files> files = ReadFiles();
    ASSERT_TRUE(files.has_value());
    Seen seen;
    for (const BlockSpec& spec : Blocks()) {
        for (std::uint64_t seed = 0; seed < kSeeds; ++seed) {
            SCOPED_TRACE(std::format("{} {} x {}, lean {}, seed {}", spec.mDistrictKind,
                                     spec.mWidthM, spec.mDepthM, spec.mLeanM, seed));
            const std::optional<Layout> before = Placed(spec, files->mWithout, seed);
            const std::optional<Layout> after = Placed(spec, files->mWith, seed);
            ASSERT_TRUE(before.has_value() && after.has_value());
            ASSERT_NO_FATAL_FAILURE(CheckSharedCourtyard(*before, *after, seen));
        }
    }
    EXPECT_EQ(seen.mBlocks, Blocks().size() * kSeeds);
    // Most Blocks have a playground, and footpaths and trees are many.
    EXPECT_GT(seen.mPlaygrounds, seen.mBlocks / 2);
    EXPECT_GT(seen.mFootpaths, seen.mPlaygrounds);
    EXPECT_GT(seen.mTrees, 10 * seen.mBlocks);
}

TEST(SharedCourtyards, PutsAPlaygroundOnEveryBlockOf100By76MetresWhereOneFitsOnTheGrid) {
    const std::optional<Files> files = ReadFiles();
    ASSERT_TRUE(files.has_value());
    std::size_t fitting = 0;
    std::size_t tried = 0;
    for (const BlockSpec& spec : Blocks()) {
        if (spec.mWidthM != 100.0) {
            continue;
        }
        for (std::uint64_t seed = 0; seed < kSeeds; ++seed) {
            SCOPED_TRACE(
                std::format("{}, lean {}, seed {}", spec.mDistrictKind, spec.mLeanM, seed));
            const std::optional<Layout> before = Placed(spec, files->mWithout, seed);
            const std::optional<Layout> after = Placed(spec, files->mWith, seed);
            ASSERT_TRUE(before.has_value() && after.has_value());
            ++tried;
            // Every place of the grid over the whole frame and beyond, both ways round, in the
            // order Placement/SharedCourtyards.hpp gives: nearest the centroid first.
            const Rings& block = before->mBlocks[0].mArea;
            const LotFrame frame = SharedCourtyardFrame(block.front());
            const std::optional<GridPoint> centroid = Centroid(block);
            ASSERT_TRUE(centroid.has_value());
            std::vector<std::tuple<std::uint64_t, int, std::int64_t, std::int64_t>> places;
            const auto index = [](double metres) {
                return static_cast<std::int64_t>(std::floor(metres / kPlaygroundGridM));
            };
            for (std::int64_t back = index(frame.mFrontM) - 1; back <= index(frame.mBackM) + 1;
                 ++back) {
                for (std::int64_t across = index(frame.mLeftM) - 1;
                     across <= index(frame.mRightM) + 1; ++across) {
                    const GridPoint middle =
                        frame.ToGrid(kPlaygroundGridM * static_cast<double>(across),
                                     kPlaygroundGridM * static_cast<double>(back));
                    for (const int way : {0, 1}) {
                        places.emplace_back(SquaredLength(middle, *centroid), way, back, across);
                    }
                }
            }
            std::ranges::sort(places);
            std::optional<Ring> first;
            for (const auto& [squaredGu, way, back, across] : places) {
                Ring ring = PlaygroundAt(frame, across, back, way == 0);
                if (Fits(*before, ring)) {
                    first = std::move(ring);
                    break;
                }
            }
            const std::vector<const OpenLand*> playgrounds =
                OfKind(*after, OpenLandKind::Playground);
            if (!first.has_value()) {
                EXPECT_TRUE(playgrounds.empty());
                continue;
            }
            ++fitting;
            ASSERT_EQ(playgrounds.size(), 1U);
            EXPECT_EQ(playgrounds[0]->mArea, Rings{*first});
        }
    }
    EXPECT_EQ(tried, 6 * kSeeds);
    EXPECT_GT(fitting, tried / 2);
}

TEST(SharedCourtyards, GivesTheSameLayoutWithOneAndWithEightThreads) {
    const std::optional<Files> files = ReadFiles();
    ASSERT_TRUE(files.has_value());
    ThreadPool one(1);
    ThreadPool eight(8);
    std::size_t trees = 0;
    for (const std::string_view kind : {"apartments", "inner_city"}) {
        const BlockSpec spec{.mDistrictKind = std::string(kind), .mColumns = 6};
        for (std::uint64_t seed = 0; seed < 10; ++seed) {
            const std::optional<Layout> onOne = Placed(spec, files->mWith, seed, &one);
            const std::optional<Layout> onEight = Placed(spec, files->mWith, seed, &eight);
            ASSERT_TRUE(onOne.has_value() && onEight.has_value());
            EXPECT_TRUE(CheckLayout(*onOne).empty()) << kind << " " << seed;
            EXPECT_EQ(*onOne, *onEight) << kind << " " << seed;
            trees += onOne->mTrees.size();
        }
    }
    EXPECT_GT(trees, 0U);
}

TEST(SharedCourtyards, GivesABlockWhereNothingFitsNothingAndNoMistake) {
    // The inner city with a ring of buildings 14 m deep, each taking the shape of its land, which
    // leaves 6 x 6 or 8 x 4 m in the middle: too small for a playground, and everywhere nearer
    // than 4 m to a building, so there is no room for a tree either.
    const std::array<std::pair<std::string_view, std::string_view>, 1> ring = {
        {{"Lot  = \"around { 14: Edge | rest: Green }\"",
          "Lot  = \"around { 14: Front | rest: Green }\""}}};
    const std::optional<RuleFile> with = Read(ChangedRules(ring));
    const std::array<std::pair<std::string_view, std::string_view>, 3> ringWithout = {
        {ring[0], {kWholeBlock, kNoWholeBlock}, {kWholeBlock, kNoWholeBlock}}};
    const std::optional<RuleFile> without = Read(ChangedRules(ringWithout));
    ASSERT_TRUE(with.has_value() && without.has_value());
    for (const auto& [widthM, depthM] : {std::pair{34.0, 34.0}, std::pair{36.0, 32.0}}) {
        for (std::uint64_t seed = 0; seed < 10; ++seed) {
            const BlockSpec spec{
                .mDistrictKind = "inner_city", .mWidthM = widthM, .mDepthM = depthM};
            const std::optional<Layout> before = Placed(spec, *without, seed);
            const std::optional<Layout> after = Placed(spec, *with, seed);
            ASSERT_TRUE(before.has_value() && after.has_value());
            EXPECT_EQ(after->mFootprints.size(), 4U) << widthM << " " << seed;
            EXPECT_EQ(*after, *before) << widthM << " " << seed;
            EXPECT_TRUE(CheckLayout(*after).empty()) << widthM << " " << seed;
        }
    }
}

TEST(SharedCourtyards, LeavesOutABuildingThatOnlyALeftOutBuildingKeptInOneRow) {
    // In order: A and B 3 m apart at the street, E behind a 7 m gap, and C behind them, along the
    // whole Block. C touches A and B, so the two count as one row; but C stands 2 m behind E
    // without touching it, and goes. Before #394, B stayed, 3 m from A with nothing between them.
    const std::array<std::pair<std::string_view, std::string_view>, 2> changes = {
        {{"  { when = \"block.park or pattern is freestanding\", do = \"around { 4: Green | 15: "
          "LooseEdge | rest: Court }\" },",
          "  { do = \"back { 10: FrontRow | 10: Front | rest: Green }\" },"},
         {"LoosePiece = ",
          "FrontRow = \"across { 10: Front | 3: Green | 10: Front | 7: Green | 10: Short | rest: "
          "Green }\"\nShort = \"back { 8: Front | rest: Green }\"\nLoosePiece = "}}};
    const std::optional<RuleFile> file = Read(ChangedRules(changes));
    ASSERT_TRUE(file.has_value());
    const std::optional<Layout> layout = Placed(BlockSpec{}, *file, 1);
    ASSERT_TRUE(layout.has_value());
    EXPECT_TRUE(CheckLayout(*layout).empty());
    // A and E.
    ASSERT_EQ(layout->mFootprints.size(), 2U);
    EXPECT_FALSE(RingsNearer(layout->mFootprints[0].mOutline, layout->mFootprints[1].mOutline,
                             MetresToGu(6.0)));
}

TEST(SharedCourtyards, LaysOutSharedCourtyardsOnlyWhereTheLotsOfADistrictKindAreWholeBlocks) {
    const std::optional<Files> files = ReadFiles();
    ASSERT_TRUE(files.has_value());
    std::vector<std::string> cutting;
    for (const DistrictKind& kind : files->mWith.mDistrictKinds) {
        if (CutsWholeBlocks(kind)) {
            cutting.push_back(kind.mName);
        }
    }
    EXPECT_EQ(cutting, (std::vector<std::string>{"apartments", "inner_city"}));
    EXPECT_TRUE(std::ranges::none_of(files->mWithout.mDistrictKinds, [](const DistrictKind& kind) {
        return CutsWholeBlocks(kind);
    }));
}

namespace {

// The shared courtyard that AddSharedCourtyard lays out on a hand-made Block of 100 x 76 m with
// streets all round and one building in its north-east corner, whose open land is green but for
// `strip`, a square along its south side, when it has one.
std::optional<LotPlacement> HandMadeSharedCourtyard(const std::optional<Ring>& strip) {
    const Ring outline = RectangleM(0.0, 0.0, 100.0, 76.0);
    const Ring building = RectangleM(70.0, 50.0, 100.0, 76.0);
    Rings cutOut = {building};
    if (strip.has_value()) {
        cutOut.push_back(*strip);
    }
    const std::optional<std::vector<Rings>> green =
        BooleanAreas(BooleanOperation::Difference, Rings{outline}, cutOut);
    if (!green.has_value()) {
        return std::nullopt;
    }
    LotPlacement placement;
    placement.mFootprints.push_back(Footprint{.mOutline = building, .mSharedWalls = {}});
    for (const Rings& piece : *green) {
        placement.mOpenLand.push_back(
            OpenLand{.mKind = OpenLandKind::Green, .mLot = 0, .mArea = piece});
    }
    if (strip.has_value()) {
        placement.mOpenLand.push_back(
            OpenLand{.mKind = OpenLandKind::Square, .mLot = 0, .mArea = {*strip}});
    }
    const Rings area = {outline};
    const std::array<std::size_t, 4> streets = {0, 1, 2, 3};
    AddSharedCourtyard(placement,
                       SharedCourtyardSite{.mArea = area, .mStreetEdges = streets, .mSeed = 1});
    return placement;
}

} // namespace

TEST(SharedCourtyards, LeadsNoFootpathAcrossOpenLandThatIsNotGreen) {
    // All green, the shared courtyard has a footpath from the south side, so the square there
    // matters.
    const std::optional<LotPlacement> green = HandMadeSharedCourtyard(std::nullopt);
    ASSERT_TRUE(green.has_value());
    EXPECT_TRUE(std::ranges::any_of(green->mFootpaths, [](const Footpath& footpath) {
        return footpath.mCentreLine.front().mNorth == 0;
    }));
    const Ring strip = RectangleM(0.0, 0.0, 100.0, 12.0);
    const std::optional<LotPlacement> paved = HandMadeSharedCourtyard(strip);
    ASSERT_TRUE(paved.has_value());
    EXPECT_FALSE(paved->mFootpaths.empty());
    for (const Footpath& footpath : paved->mFootpaths) {
        EXPECT_FALSE(NearerRegion(footpath.mCentreLine.front(), footpath.mCentreLine.back(), strip,
                                  MetresToGu(kFootpathWidthM / 2.0)));
    }
}

TEST(SharedCourtyards, LeadsNoFootpathOutOfABlockWithAnInwardCornerOrAcrossItsHole) {
    // An L with streets along its south side, edge 0, and along the side that runs north from its
    // inward corner, edge 3, and a building that pushes the playground east of that side: the
    // straight line from anywhere on edge 3 to the playground runs outside the Block.
    const Rings inwardCorner = {{AtM(0.0, 0.0), AtM(150.0, 0.0), AtM(150.0, 60.0), AtM(70.0, 60.0),
                                 AtM(70.0, 130.0), AtM(0.0, 130.0)}};
    // A rectangle with streets along its south and north sides and a hole that lies between the
    // south side and the playground.
    const Rings withHole = {RectangleM(0.0, 0.0, 100.0, 90.0),
                            {AtM(35.0, 12.0), AtM(35.0, 22.0), AtM(65.0, 22.0), AtM(65.0, 12.0)}};
    struct Case {
        std::string_view mName;
        Rings mArea;
        Ring mBuilding;
        std::array<std::size_t, 2> mStreetEdges;
    };
    const std::array<Case, 2> cases = {{{.mName = "inward corner",
                                         .mArea = inwardCorner,
                                         .mBuilding = RectangleM(4.0, 4.0, 66.0, 66.0),
                                         .mStreetEdges = {0, 3}},
                                        {.mName = "hole",
                                         .mArea = withHole,
                                         .mBuilding = RectangleM(4.0, 60.0, 20.0, 80.0),
                                         .mStreetEdges = {0, 2}}}};
    for (const Case& each : cases) {
        SCOPED_TRACE(each.mName);
        const std::optional<std::vector<Rings>> green =
            BooleanAreas(BooleanOperation::Difference, each.mArea, Rings{each.mBuilding});
        ASSERT_TRUE(green.has_value());
        LotPlacement placement;
        placement.mFootprints.push_back(Footprint{.mOutline = each.mBuilding, .mSharedWalls = {}});
        for (const Rings& piece : *green) {
            placement.mOpenLand.push_back(
                OpenLand{.mKind = OpenLandKind::Green, .mLot = 0, .mArea = piece});
        }
        AddSharedCourtyard(placement, SharedCourtyardSite{.mArea = each.mArea,
                                                          .mStreetEdges = each.mStreetEdges,
                                                          .mSeed = 1});
        // There are footpaths left, and each touches only the edge it starts on.
        EXPECT_FALSE(placement.mFootpaths.empty());
        for (const Footpath& footpath : placement.mFootpaths) {
            const GridPoint& start = footpath.mCentreLine.front();
            const GridPoint& end = footpath.mCentreLine.back();
            std::size_t near = 0;
            for (const Ring& ring : each.mArea) {
                for (std::size_t i = 0; i < ring.size(); ++i) {
                    const GridPoint& from = ring[i];
                    const GridPoint& to = ring[(i + 1) % ring.size()];
                    if (SegmentsNearer(start, end, from, to, MetresToGu(kFootpathWidthM / 2.0))) {
                        ++near;
                        EXPECT_TRUE(PointNearerSegment(start, from, to, 2));
                    }
                }
            }
            EXPECT_EQ(near, 1U);
        }
    }
}

// The Layout of one Block that stays whole as one Lot, of `kind`, whose corners are `cornersM`, a
// convex ring counter-clockwise from its lowest corner, in metres, with a street along each side.
// The streets meet at the points where their centre lines cross, which both hold.
Layout MakeBlockOf(std::span<const std::pair<double, double>> cornersM, const std::string& kind) {
    Layout layout;
    layout.mPhases.push_back(CityGrammar::Detail::Phase{.mEra = "Contemporary"});
    const double h = SharedCourtyardBlocks::kHalfStreetM;
    const std::size_t count = cornersM.size();
    // The outward normal of the side from corner i to the next.
    const auto normal = [&](std::size_t i) {
        const auto [fromEast, fromNorth] = cornersM[i];
        const auto [toEast, toNorth] = cornersM[(i + 1) % count];
        const double length = std::hypot(toEast - fromEast, toNorth - fromNorth);
        return std::pair{(toNorth - fromNorth) / length, (fromEast - toEast) / length};
    };
    std::vector<GridPoint> crossings;
    Ring ring;
    for (std::size_t i = 0; i < count; ++i) {
        const auto [beforeEast, beforeNorth] = normal((i + count - 1) % count);
        const auto [afterEast, afterNorth] = normal(i);
        const double scale = h / (1.0 + (beforeEast * afterEast) + (beforeNorth * afterNorth));
        const auto [east, north] = cornersM[i];
        crossings.push_back(AtM(east + ((beforeEast + afterEast) * scale),
                                north + ((beforeNorth + afterNorth) * scale)));
        ring.push_back(AtM(east, north));
    }
    for (std::size_t i = 0; i < count; ++i) {
        layout.mStreets.push_back(
            CityGrammar::Detail::Street{.mCentreLine = {crossings[i], crossings[(i + 1) % count]},
                                        .mHalfWidthGu = MetresToGu(h)});
    }
    layout.mDistricts.push_back(
        CityGrammar::Detail::District{.mOutline = {RectangleM(-100.0, -100.0, 300.0, 300.0)},
                                      .mEra = "Contemporary",
                                      .mDistrictKind = kind});
    layout.mBlocks.push_back(CityGrammar::Detail::Block{.mDistrict = 0, .mArea = {ring}});
    layout.mLots.push_back(CityGrammar::Detail::Lot{.mBlock = 0, .mArea = {ring}});
    return layout;
}

// How thick `outline` is: twice its area over its length round it, in metres.
double ThicknessM(const Ring& outline) {
    double lengthRoundM = 0.0;
    for (std::size_t i = 0; i < outline.size(); ++i) {
        lengthRoundM += DistanceM(outline[i], outline[(i + 1) % outline.size()]);
    }
    const double areaSquareM = std::abs(SignedSquareMetres(std::span<const Ring>(&outline, 1)));
    return 2.0 * areaSquareM / lengthRoundM;
}

TEST(SharedCourtyards, LeavesOutASliverWhereTwoSidesOfTheBlockAlmostRunOn) {
    // The south side of the Block bends by 0.1 m where two streets met. The pieces of the ring
    // along its two halves overlap at their backs, and what the land of such a piece leaves is a
    // sliver a few centimetres thick, though its frame is large. Before #394 each became a Main
    // Building.
    constexpr double kLeastThicknessM = 0.5;
    // From the lowest corner, as the canonical form of a ring starts.
    const std::array<std::pair<double, double>, 5> corners = {
        {{60.0, -0.1}, {110.0, 0.0}, {110.0, 70.0}, {0.0, 70.0}, {0.0, 0.0}}};
    const std::optional<RuleFile> file = Read(ChangedRules());
    ASSERT_TRUE(file.has_value());
    for (const std::string kind : {"apartments", "inner_city"}) {
        for (std::uint64_t seed = 1; seed <= 3; ++seed) {
            SCOPED_TRACE(std::format("{}, seed {}", kind, seed));
            Layout layout = MakeBlockOf(corners, kind);
            ASSERT_TRUE(PlaceDistrict(layout, 0, std::span(&*file, 1), Settings(seed), nullptr)
                            .has_value());
            for (const CityGrammar::Detail::LayoutMistake& mistake : CheckLayout(layout)) {
                ADD_FAILURE() << CityGrammar::Detail::Describe(mistake);
            }
            EXPECT_GE(layout.mFootprints.size(), 6U);
            for (const Footprint& footprint : layout.mFootprints) {
                EXPECT_GE(ThicknessM(footprint.mOutline), kLeastThicknessM)
                    << footprint.mPlacedBy.mName;
            }
        }
    }
}
