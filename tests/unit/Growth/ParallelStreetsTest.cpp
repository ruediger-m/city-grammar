#include "Growth/ParallelStreets.hpp"

#include "Blocks/Blocks.hpp"
#include "Geometry/Clipper.hpp"
#include "Geometry/Grid.hpp"
#include "Geometry/Polygon.hpp"
#include "Growth/Directions.hpp"
#include "Growth/Growth.hpp"
#include "Growth/Phases.hpp"
#include "Layout/Layout.hpp"
#include "Layout/LayoutCheck.hpp"
#include "Plan/DrawLayout.hpp"
#include "Rules/RuleFile.hpp"
#include "unit/Rules/RuleFileChecks.hpp"

#include <CityGrammar/Plan.hpp>
#include <CityGrammar/Result.hpp>
#include <CityGrammar/RuleFiles.hpp>
#include <CityGrammar/SettlementSettings.hpp>

#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <format>
#include <fstream>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

// Growth of the first Phase with parallel streets, `parallel_streets`, with the built-in
// Pre-industrial Rule File, followed by AddBlocks: planned towns of 80 to 200 Main Buildings.

using CityGrammar::EncodePng;
using CityGrammar::PlanImage;
using CityGrammar::Rank;
using CityGrammar::RasterisePlan;
using CityGrammar::Result;
using CityGrammar::Detail::AddBlocks;
using CityGrammar::Detail::AmenityKind;
using CityGrammar::Detail::Block;
using CityGrammar::Detail::BooleanOperation;
using CityGrammar::Detail::CheckLayout;
using CityGrammar::Detail::Describe;
using CityGrammar::Detail::DistanceM;
using CityGrammar::Detail::DrawLayout;
using CityGrammar::Detail::GridPoint;
using CityGrammar::Detail::GrowFirstPhase;
using CityGrammar::Detail::GrowthChoice;
using CityGrammar::Detail::kMaxBlockSquareM;
using CityGrammar::Detail::Layout;
using CityGrammar::Detail::LayoutMistake;
using CityGrammar::Detail::MetresToGu;
using CityGrammar::Detail::NearestOnSegment;
using CityGrammar::Detail::OffsetJoin;
using CityGrammar::Detail::Path;
using CityGrammar::Detail::PointM;
using CityGrammar::Detail::ResolvedPhase;
using CityGrammar::Detail::Ring;
using CityGrammar::Detail::Rings;
using CityGrammar::Detail::RuleFile;
using CityGrammar::Detail::Street;
using CityGrammar::Detail::ToMetres;
using CityGrammar::Detail::TwiceAreaToSquareMetres;
using CityGrammar::Detail::TwiceSignedArea;
using RuleFileChecks::ReadPreIndustrialOfGrowthTests;

namespace {

constexpr std::array<std::int64_t, 5> kSizes = {80, 100, 130, 160, 200};
constexpr std::uint64_t kSeeds = 12;
constexpr std::size_t kLayouts = kSizes.size() * kSeeds;

// What `planned_town` says: 3 rows 37 m apart, cross streets every 84 m, a Main Street of 8 m and
// lanes of 6.2 m, a market square of 1,435 m² and a churchyard of 1,800 m².
constexpr std::size_t kRows = 3;
constexpr double kRowDistanceM = 37.0;
constexpr double kCrossStreetsM = 84.0;
constexpr double kMarketSquareM = 1435.0;
constexpr double kChurchyardSquareM = 1800.0;

// How far apart the rows may lie, in metres: they bow by up to 7 % of their length, which brings
// them nearer each other by up to 4 %, and each lies up to 0.75 m off its place.
constexpr double kRowsNearestM = 34.0;
constexpr double kRowsFurthestM = 38.6;

// How far apart two cross streets next to each other may lie, along a row, in metres, and how far
// all of them are apart on average. Rounding their number to a whole one makes them 63 to 126 m
// apart, and each between the ends lies up to 5 m off its place.
constexpr double kCrossStreetsNearestM = 50.0;
constexpr double kCrossStreetsFurthestM = 130.0;
constexpr double kCrossStreetsMeanOffM = 12.0;

// How close the market square and the churchyard come to their areas, as a share of them: they
// are fitted up to 0.2 %, and rounding to the grid adds a little.
constexpr double kAreaShare = 0.005;

// How close the street front comes to the one asked for, as a share of it. Below the asked front
// at most kFrontBelowShare. Above it, at most what kFrontAboveShares says for each of kSizes: in a
// town of up to 130, the market square, the churchyard and the cross streets round them already
// need rows longer than the street front asks for. The worst of 1,000 seeds of each size are 91,
// 53, 17, 1 and 6 % above it. Tuning is for later.
constexpr double kFrontBelowShare = 0.08;
constexpr std::array<double, kSizes.size()> kFrontAboveShares = {0.95, 0.55, 0.20, 0.08, 0.08};

const RuleFile& PreIndustrial() {
    static const RuleFile file = ReadPreIndustrialOfGrowthTests().value_or(RuleFile{});
    return file;
}

ResolvedPhase PhaseOf(const RuleFile& file, std::int64_t mainBuildings) {
    const auto found = std::ranges::find(file.mDistrictKinds, "planned_town",
                                         &CityGrammar::Detail::DistrictKind::mName);
    EXPECT_NE(found, file.mDistrictKinds.end());
    return {.mEra = file.mEra,
            .mRuleFile = 0,
            .mDistrictKind = static_cast<std::size_t>(found - file.mDistrictKinds.begin()),
            .mRank = Rank::SmallTown,
            .mMainBuildings = mainBuildings};
}

// A Layout grown and with its Blocks, and what Growth chose.
struct Grown {
    Layout mLayout = {};
    GrowthChoice mChoice = {};
};

Grown Grow(std::int64_t mainBuildings, std::uint64_t seed, const RuleFile& file = PreIndustrial()) {
    Grown grown;
    const Result<GrowthChoice> choice =
        GrowFirstPhase(grown.mLayout, PhaseOf(file, mainBuildings), file, seed);
    EXPECT_TRUE(choice.has_value()) << choice.error().mMessage;
    if (choice.has_value()) {
        grown.mChoice = choice.value();
        AddBlocks(grown.mLayout, 0);
    }
    return grown;
}

// The Pre-industrial Rule File with `replace` in its text replaced by `with`, and the values of the
// tests of Growth (PinGrowthTestDensities), or none when it is unreadable then.
std::optional<RuleFile> Changed(std::string_view replace, std::string_view with) {
    const auto builtIn = std::ranges::find(CityGrammar::BuiltInRuleFiles(), "Pre-industrial",
                                           &CityGrammar::BuiltInRuleFile::mEra);
    EXPECT_NE(builtIn, CityGrammar::BuiltInRuleFiles().end());
    std::string text(builtIn->mText);
    const std::size_t at = text.find(replace);
    EXPECT_NE(at, std::string::npos) << replace;
    if (at == std::string::npos) {
        return std::nullopt;
    }
    text.replace(at, replace.size(), with);
    std::optional<RuleFile> file =
        RuleFileChecks::ReadBuiltIn({.mEra = builtIn->mEra, .mText = text});
    if (file.has_value()) {
        RuleFileChecks::PinGrowthTestDensities(*file);
    }
    return file;
}

double LengthM(const Path& line) {
    double lengthM = 0.0;
    for (std::size_t i = 0; i + 1 < line.size(); ++i) {
        lengthM += DistanceM(line[i], line[i + 1]);
    }
    return lengthM;
}

// The distance from `point` to the centre line `line`, in metres.
double DistanceToLineM(const PointM& point, const Path& line) {
    double nearestM = 0.0;
    for (std::size_t i = 0; i + 1 < line.size(); ++i) {
        const PointM on = NearestOnSegment(point, ToMetres(line[i]), ToMetres(line[i + 1]));
        const double distanceM = std::hypot(on.mEastM - point.mEastM, on.mNorthM - point.mNorthM);
        nearestM = i == 0 ? distanceM : std::min(nearestM, distanceM);
    }
    return nearestM;
}

// The nearest any corner of `area` comes to the centre line `line`, in metres.
double AreaToLineM(const Rings& area, const Path& line) {
    double nearestM = 0.0;
    for (std::size_t i = 0; i < area.front().size(); ++i) {
        const double distanceM = DistanceToLineM(ToMetres(area.front()[i]), line);
        nearestM = i == 0 ? distanceM : std::min(nearestM, distanceM);
    }
    return nearestM;
}

double AreaSquareM(const Rings& area) {
    return TwiceAreaToSquareMetres(TwiceSignedArea(std::span<const Ring>(area)));
}

// The rows of a planned town: the streets with more than kRowPoints points. A cross street has one
// point for each row it crosses, and a road through the fields two, while a row of at least 115 m
// has a point about every kRowStepM, and more where cross streets meet it.
constexpr std::size_t kRowPoints = 6;

std::vector<const Street*> RowsOf(const Layout& layout) {
    std::vector<const Street*> rows;
    for (const Street& street : layout.mStreets) {
        if (street.mCentreLine.size() > kRowPoints) {
            rows.push_back(&street);
        }
    }
    return rows;
}

// The Blocks of `layout` with the Amenity `amenity`.
std::vector<const Block*> BlocksOf(const Layout& layout, AmenityKind amenity) {
    std::vector<const Block*> blocks;
    for (const Block& block : layout.mBlocks) {
        if (block.mAmenity == amenity) {
            blocks.push_back(&block);
        }
    }
    return blocks;
}

// How far along `row` each of its points that another street holds lies, in metres.
std::vector<double> JointsAlongM(const Layout& layout, const Street& row) {
    std::vector<double> alongM;
    double atM = 0.0;
    for (std::size_t i = 0; i < row.mCentreLine.size(); ++i) {
        if (i > 0) {
            atM += DistanceM(row.mCentreLine[i - 1], row.mCentreLine[i]);
        }
        const GridPoint& point = row.mCentreLine[i];
        const bool held = std::ranges::any_of(layout.mStreets, [&](const Street& street) {
            return &street != &row &&
                   std::ranges::find(street.mCentreLine, point) != street.mCentreLine.end();
        });
        if (held) {
            alongM.push_back(atM);
        }
    }
    return alongM;
}

// Writes `layout` as a Plan to `name` in the tests' output folder.
void WritePlan(const Layout& layout, const std::string& name) {
    const PlanImage image = RasterisePlan(DrawLayout(layout), 1200);
    const Result<std::vector<std::uint8_t>> png = EncodePng(image);
    ASSERT_TRUE(png.has_value());
    std::ofstream out(std::string(CITY_GRAMMAR_TEST_OUTPUT "/") + name, std::ios::binary);
    out.write(reinterpret_cast<const char*>(png->data()),
              static_cast<std::streamsize>(png->size()));
    EXPECT_TRUE(out.good());
}

// A Layout of the tests over many seeds, with what it was grown from.
struct GrownCase {
    Grown mGrown = {};
    std::int64_t mMainBuildings = 0;
    std::string mName = {};
};

// Every size and seed of the tests over many seeds, grown once for all tests: CTest runs them in
// one process (tests/CMakeLists.txt).
const std::vector<GrownCase>& AllGrown() {
    static const std::vector<GrownCase> all = [] {
        std::vector<GrownCase> grown;
        for (const std::int64_t mainBuildings : kSizes) {
            for (std::uint64_t seed = 0; seed < kSeeds; ++seed) {
                grown.push_back({.mGrown = Grow(mainBuildings, seed),
                                 .mMainBuildings = mainBuildings,
                                 .mName = std::format("planned_town, {} Main Buildings, seed {}",
                                                      mainBuildings, seed)});
            }
        }
        return grown;
    }();
    return all;
}

// Calls `check` for every Layout of AllGrown, and returns how many it checked.
template <class Check>
std::size_t ForEachGrown(const Check& check) {
    std::size_t checked = 0;
    for (const GrownCase& grown : AllGrown()) {
        SCOPED_TRACE(grown.mName);
        check(grown.mGrown, grown.mMainBuildings);
        ++checked;
    }
    return checked;
}

} // namespace

TEST(ParallelStreets, LaysOutLayoutsWithoutAMistake) {
    const std::size_t checked = ForEachGrown([](const Grown& grown, std::int64_t) {
        // CheckLayout also finds streets that don't connect, or meet other than at shared points.
        for (const LayoutMistake& mistake : CheckLayout(grown.mLayout)) {
            ADD_FAILURE() << Describe(mistake);
        }
        EXPECT_EQ(grown.mLayout.mPhases.size(), 1U);
        EXPECT_EQ(grown.mLayout.mDistricts.size(), 1U);
        EXPECT_EQ(grown.mChoice.mRows, kRows);
        EXPECT_FALSE(grown.mChoice.mForm.has_value());
    });
    EXPECT_EQ(checked, kLayouts);
}

TEST(ParallelStreets, MakesTheMainStreet8MWideAndTheLanes6Point2M) {
    ForEachGrown([](const Grown& grown, std::int64_t) {
        std::size_t mainStreets = 0;
        for (const Street& street : grown.mLayout.mStreets) {
            EXPECT_EQ(street.mHalfWidthGu, MetresToGu(street.mIsMainStreet ? 4.0 : 3.1));
            mainStreets += street.mIsMainStreet ? 1U : 0U;
        }
        // The middle row, and a road through the fields beyond each of its ends.
        EXPECT_EQ(mainStreets, 3U);
    });
}

TEST(ParallelStreets, LaysOutThreeRowsAbout37MApart) {
    std::size_t measured = 0;
    ForEachGrown([&](const Grown& grown, std::int64_t) {
        const std::vector<const Street*> rows = RowsOf(grown.mLayout);
        ASSERT_EQ(rows.size(), kRows);
        // The middle row is the Main Street. Each of its points but the ends lies about 37 m from
        // each of the other two.
        const auto main =
            std::ranges::find_if(rows, [](const Street* row) { return row->mIsMainStreet; });
        ASSERT_NE(main, rows.end());
        const Path& line = (*main)->mCentreLine;
        for (const Street* other : rows) {
            if (other == *main) {
                continue;
            }
            for (std::size_t i = 1; i + 1 < line.size(); ++i) {
                const double apartM = DistanceToLineM(ToMetres(line[i]), other->mCentreLine);
                EXPECT_GE(apartM, kRowsNearestM);
                EXPECT_LE(apartM, kRowsFurthestM);
                ++measured;
            }
        }
    });
    EXPECT_GT(measured, kLayouts * 10);
}

TEST(ParallelStreets, LaysOutCrossStreetsAbout84MApart) {
    double sumM = 0.0;
    std::size_t gaps = 0;
    ForEachGrown([&](const Grown& grown, std::int64_t) {
        // The outer row away from the market square meets every cross street, and nothing else.
        const std::vector<const Block*> markets =
            BlocksOf(grown.mLayout, AmenityKind::MarketSquare);
        ASSERT_EQ(markets.size(), 1U);
        std::vector<const Street*> away;
        for (const Street* row : RowsOf(grown.mLayout)) {
            if (AreaToLineM(markets[0]->mArea, row->mCentreLine) > kRowDistanceM / 2.0) {
                away.push_back(row);
            }
        }
        ASSERT_EQ(away.size(), 1U);
        const std::vector<double> alongM = JointsAlongM(grown.mLayout, *away[0]);
        ASSERT_GE(alongM.size(), 2U);
        // A cross street at each end of the row.
        EXPECT_EQ(alongM.front(), 0.0);
        for (std::size_t i = 0; i + 1 < alongM.size(); ++i) {
            const double gapM = alongM[i + 1] - alongM[i];
            EXPECT_GE(gapM, kCrossStreetsNearestM);
            EXPECT_LE(gapM, kCrossStreetsFurthestM);
            sumM += gapM;
            ++gaps;
        }
    });
    ASSERT_GT(gaps, kLayouts);
    EXPECT_NEAR(sumM / static_cast<double>(gaps), kCrossStreetsM, kCrossStreetsMeanOffM);
}

TEST(ParallelStreets, MakesAMarketSquareOfAbout1435SquareMetresBetweenTheMainStreetAndARow) {
    ForEachGrown([](const Grown& grown, std::int64_t) {
        const std::vector<const Block*> markets =
            BlocksOf(grown.mLayout, AmenityKind::MarketSquare);
        ASSERT_EQ(markets.size(), 1U);
        const Rings& square = markets[0]->mArea;
        EXPECT_NEAR(AreaSquareM(square), kMarketSquareM, kMarketSquareM * kAreaShare);
        // It reaches to the land of the Main Street and to that of one other row.
        std::size_t besideRows = 0;
        for (const Street* row : RowsOf(grown.mLayout)) {
            const double edgeM = row->mIsMainStreet ? 4.0 : 3.1;
            const double apartM = AreaToLineM(square, row->mCentreLine);
            if (std::abs(apartM - edgeM) < 0.01) {
                ++besideRows;
                EXPECT_TRUE(row->mIsMainStreet || besideRows == 2) << "the Main Street first";
            }
        }
        EXPECT_EQ(besideRows, 2U);
        // The Centre is its middle.
        EXPECT_NE(CityGrammar::Detail::Locate(square.front(), grown.mLayout.mCentre),
                  CityGrammar::Detail::RingSide::Outside);
    });
}

TEST(ParallelStreets, MakesAChurchyardOfAbout1800SquareMetresNextToTheMarketSquare) {
    ForEachGrown([](const Grown& grown, std::int64_t) {
        const std::vector<const Block*> markets =
            BlocksOf(grown.mLayout, AmenityKind::MarketSquare);
        const std::vector<const Block*> churchyards = BlocksOf(grown.mLayout, AmenityKind::Church);
        ASSERT_EQ(markets.size(), 1U);
        ASSERT_EQ(churchyards.size(), 1U);
        EXPECT_NEAR(AreaSquareM(churchyards[0]->mArea), kChurchyardSquareM,
                    kChurchyardSquareM * kAreaShare);
        // They share an edge across the land between the rows: the market square grown by 1 m
        // overlaps the churchyard by about as many square metres as that land is deep.
        const std::optional<Rings> grownSquare =
            CityGrammar::Detail::OffsetRings(markets[0]->mArea, MetresToGu(1.0), OffsetJoin::Mitre);
        ASSERT_TRUE(grownSquare.has_value());
        const std::optional<Rings> common = CityGrammar::Detail::Boolean(
            BooleanOperation::Intersection, *grownSquare, churchyards[0]->mArea);
        ASSERT_TRUE(common.has_value());
        EXPECT_GT(common->empty() ? 0.0 : AreaSquareM(*common), 25.0);
    });
}

TEST(ParallelStreets, KeepsEveryBlockAtMost5Hectares) {
    ForEachGrown([](const Grown& grown, std::int64_t) {
        // The market square, the churchyard, the two outer strips and at least one more.
        EXPECT_GE(grown.mLayout.mBlocks.size(), 5U);
        for (const Block& block : grown.mLayout.mBlocks) {
            EXPECT_LE(AreaSquareM(block.mArea), static_cast<double>(kMaxBlockSquareM));
        }
    });
}

TEST(ParallelStreets, LaysOutAStreetFrontCloseToTheOneAsked) {
    double worst200 = 0.0;
    double worst = 0.0;
    ForEachGrown([&](const Grown& grown, std::int64_t mainBuildings) {
        // 11 Main Buildings fit on 100 m of street front.
        EXPECT_NEAR(grown.mChoice.mAskedFrontM, static_cast<double>(mainBuildings) / 11.0 * 100.0,
                    1e-9);
        // Twice the length of the built streets: all but the roads through the fields.
        double builtM = 0.0;
        for (const Street& street : grown.mLayout.mStreets) {
            if (!(street.mIsMainStreet && street.mCentreLine.size() == 2)) {
                builtM += LengthM(street.mCentreLine);
            }
        }
        EXPECT_NEAR(grown.mChoice.mStreetFrontM, 2.0 * builtM, 1e-6);
        const double share = grown.mChoice.mStreetFrontM / grown.mChoice.mAskedFrontM - 1.0;
        EXPECT_GE(share, -kFrontBelowShare);
        const auto size = std::ranges::find(kSizes, mainBuildings);
        ASSERT_NE(size, kSizes.end());
        EXPECT_LE(share, kFrontAboveShares[static_cast<std::size_t>(size - kSizes.begin())]);
        if (mainBuildings == 200) {
            worst200 = std::max(worst200, std::abs(share));
        }
        worst = std::max(worst, std::abs(share));
    });
    std::printf("The street front came within %.1f %% of the one asked in a planned town of 200, "
                "and within %.1f %% in every planned town.\n",
                worst200 * 100.0, worst * 100.0);
}

TEST(ParallelStreets, GivesTheSameLayoutForTheSameSeed) {
    std::size_t checked = 0;
    for (const std::int64_t mainBuildings : kSizes) {
        for (std::uint64_t seed = 0; seed < 3; ++seed) {
            SCOPED_TRACE(std::format("{} Main Buildings, seed {}", mainBuildings, seed));
            const Grown first = Grow(mainBuildings, seed);
            EXPECT_EQ(first.mLayout, Grow(mainBuildings, seed).mLayout);
            EXPECT_NE(first.mLayout, Grow(mainBuildings, seed + 1).mLayout);
            ++checked;
        }
    }
    EXPECT_EQ(checked, kSizes.size() * 3);
}

TEST(ParallelStreets, LaysOutAsManyRowsAsRowsSays) {
    for (const std::size_t rows : {2U, 4U, 5U}) {
        const std::optional<RuleFile> file =
            Changed("rows = 3\nrow_distance", std::format("rows = {}\nrow_distance", rows));
        ASSERT_TRUE(file.has_value());
        for (std::uint64_t seed = 0; seed < 4; ++seed) {
            SCOPED_TRACE(std::format("{} rows, seed {}", rows, seed));
            const Grown grown = Grow(130, seed, *file);
            EXPECT_EQ(RowsOf(grown.mLayout).size(), rows);
            EXPECT_EQ(grown.mChoice.mRows, rows);
            for (const LayoutMistake& mistake : CheckLayout(grown.mLayout)) {
                ADD_FAILURE() << Describe(mistake);
            }
            EXPECT_EQ(BlocksOf(grown.mLayout, AmenityKind::MarketSquare).size(), 1U);
            EXPECT_EQ(BlocksOf(grown.mLayout, AmenityKind::Church).size(), 1U);
        }
    }
}

TEST(ParallelStreets, LaysOutAPlannedTownWithoutAChurch) {
    // Its church, taken over from grown_town, applies only in a village, which a planned town
    // never is.
    const std::optional<RuleFile> withoutChurch =
        Changed("[planned_town.amenities]\n",
                "[planned_town.amenities]\nchurch = { where = \"centre\", area = 1800, when = "
                "\"rank is village\" }\n");
    ASSERT_TRUE(withoutChurch.has_value());
    for (std::uint64_t seed = 0; seed < 4; ++seed) {
        SCOPED_TRACE(std::format("seed {}", seed));
        const Grown grown = Grow(130, seed, *withoutChurch);
        EXPECT_TRUE(BlocksOf(grown.mLayout, AmenityKind::Church).empty());
        EXPECT_EQ(BlocksOf(grown.mLayout, AmenityKind::MarketSquare).size(), 1U);
        EXPECT_TRUE(CheckLayout(grown.mLayout).empty());
    }
}

TEST(ParallelStreets, StopsTryingSizesWhenItsFlagIsSet) {
    const std::atomic<bool> stop = true;
    for (std::uint64_t seed = 0; seed < 3; ++seed) {
        Layout layout;
        const Result<GrowthChoice> choice = GrowFirstPhase(layout, PhaseOf(PreIndustrial(), 200),
                                                           PreIndustrial(), seed, nullptr, &stop);
        ASSERT_TRUE(choice.has_value());
        // Only the first size that fits was taken, though 200 Main Buildings want a larger one.
        EXPECT_LT(choice->mFactor, Grow(200, seed).mChoice.mFactor);
        EXPECT_TRUE(CheckLayout(layout).empty());
    }
}

TEST(ParallelStreets, RefusesStreetsWithoutTheirValuesAndATownWithoutItsMarketSquare) {
    const auto refused = [](std::string_view replace, std::string_view with) {
        const std::optional<RuleFile> file = Changed(replace, with);
        if (!file.has_value()) {
            return std::string("unreadable");
        }
        Layout layout;
        const Result<GrowthChoice> grown = GrowFirstPhase(layout, PhaseOf(*file, 130), *file, 1);
        EXPECT_FALSE(grown.has_value());
        EXPECT_EQ(layout, Layout{});
        return grown.has_value() ? std::string() : grown.error().mMessage;
    };
    EXPECT_EQ(refused("rows = 3\n", ""), "The streets of the District Kind planned_town lack rows");
    EXPECT_EQ(refused("rows = 3\n", "rows = 1\n"),
              "The rows of the streets of the District Kind planned_town gives no number from 2 "
              "up to 12");
    EXPECT_EQ(refused("rows = 3\n", "rows = 2.5\n"),
              "The rows of the streets of the District Kind planned_town give no whole number");
    EXPECT_EQ(refused("cross_streets = 84\n", "cross_streets = 0\n"),
              "The cross_streets of the streets of the District Kind planned_town gives no number "
              "above 0 up to 2048");
    EXPECT_EQ(refused("row_distance = 37\n", "row_distance = 7\n"),
              "The row_distance of the streets of the District Kind planned_town leaves no land "
              "between the rows: it is at most half of main_street and lane together");
    EXPECT_EQ(refused("market_square = { at_most = 1, where = \"centre\", area = 1435 }\n",
                      "market_square = { at_most = 1, where = \"square\", area = 1435 }\n"),
              "The District Kind planned_town has the streets parallel_streets, but no "
              "market_square at the Centre");
}

TEST(ParallelStreets, DrawsPlansOfPlannedTownsOf130) {
    for (std::uint64_t seed = 1; seed <= 3; ++seed) {
        const Grown town = Grow(130, seed);
        ASSERT_NO_FATAL_FAILURE(
            WritePlan(town.mLayout, std::format("parallel-town-130-seed-{}.png", seed)));
        EXPECT_FALSE(town.mLayout.mBlocks.empty());
    }
}
