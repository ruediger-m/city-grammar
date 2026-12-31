#include "Growth/Growth.hpp"

#include "Basics/Assert.hpp"
#include "Blocks/Blocks.hpp"
#include "Geometry/Clipper.hpp"
#include "Geometry/Grid.hpp"
#include "Geometry/Polygon.hpp"
#include "Growth/CentreForms.hpp"
#include "Growth/Phases.hpp"
#include "Layout/Layout.hpp"
#include "Layout/LayoutCheck.hpp"
#include "Plan/DrawLayout.hpp"
#include "Rules/Facts.hpp"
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
#include <utility>
#include <vector>

// Growth of the first Phase of a village without lanes, with the built-in Pre-industrial Rule
// File, followed by AddBlocks.

using CityGrammar::EncodePng;
using CityGrammar::ErrorCode;
using CityGrammar::PlanImage;
using CityGrammar::Rank;
using CityGrammar::RasterisePlan;
using CityGrammar::Result;
using CityGrammar::Detail::AddBlocks;
using CityGrammar::Detail::AmenityKind;
using CityGrammar::Detail::Block;
using CityGrammar::Detail::BooleanOperation;
using CityGrammar::Detail::CentreForm;
using CityGrammar::Detail::CentreSketch;
using CityGrammar::Detail::CheckLayout;
using CityGrammar::Detail::Describe;
using CityGrammar::Detail::DistanceM;
using CityGrammar::Detail::DrawLayout;
using CityGrammar::Detail::GridPoint;
using CityGrammar::Detail::GrowFirstPhase;
using CityGrammar::Detail::GrowthChoice;
using CityGrammar::Detail::GuToMetres;
using CityGrammar::Detail::kLargestSize;
using CityGrammar::Detail::kMaxBlockSquareM;
using CityGrammar::Detail::Layout;
using CityGrammar::Detail::LayoutMistake;
using CityGrammar::Detail::Locate;
using CityGrammar::Detail::MetresToGu;
using CityGrammar::Detail::Path;
using CityGrammar::Detail::ResolvedPhase;
using CityGrammar::Detail::Ring;
using CityGrammar::Detail::Rings;
using CityGrammar::Detail::RingSide;
using CityGrammar::Detail::RuleFile;
using CityGrammar::Detail::SketchCentre;
using CityGrammar::Detail::Street;
using CityGrammar::Detail::StreetFrontM;
using CityGrammar::Detail::TwiceAreaToSquareMetres;
using CityGrammar::Detail::TwiceSignedArea;
using RuleFileChecks::ReadBuiltIn;
using RuleFileChecks::ReadBuiltInOfEra;

namespace {

// The sizes and District Kinds that the tests over many seeds grow.
constexpr std::array<std::int64_t, 6> kSizes = {20, 25, 30, 35, 40, 45};
constexpr std::array<std::string_view, 2> kKinds = {"village", "green_village"};
constexpr std::uint64_t kSeeds = 40;

// How close the street front comes to the one asked for, as a share of it. The size factors move
// the front of a road or a crossing by 4 to 6 % a step, and the roads of a green are built as
// long as the front still missing asks: the worst of the seeds tried is 3.6 %.
constexpr double kFrontShare = 0.10;

const RuleFile& PreIndustrial() {
    static const RuleFile file = ReadBuiltInOfEra("Pre-industrial").value_or(RuleFile{});
    return file;
}

ResolvedPhase PhaseOf(const RuleFile& file, std::string_view kind, std::int64_t mainBuildings) {
    const auto found =
        std::ranges::find(file.mDistrictKinds, kind, &CityGrammar::Detail::DistrictKind::mName);
    EXPECT_NE(found, file.mDistrictKinds.end()) << kind;
    return {.mEra = file.mEra,
            .mRuleFile = 0,
            .mDistrictKind = static_cast<std::size_t>(found - file.mDistrictKinds.begin()),
            .mRank = Rank::Village,
            .mMainBuildings = mainBuildings,
            .mSettlementMainBuildings = mainBuildings};
}

// A Layout grown and with its Blocks, and what Growth chose.
struct Grown {
    Layout mLayout = {};
    GrowthChoice mChoice = {};
};

Grown Grow(std::string_view kind, std::int64_t mainBuildings, std::uint64_t seed,
           const RuleFile& file = PreIndustrial()) {
    Grown grown;
    const Result<GrowthChoice> choice =
        GrowFirstPhase(grown.mLayout, PhaseOf(file, kind, mainBuildings), file, seed);
    EXPECT_TRUE(choice.has_value()) << choice.error().mMessage;
    if (choice.has_value()) {
        grown.mChoice = choice.value();
        AddBlocks(grown.mLayout, 0);
    }
    return grown;
}

// Calls `check` for every District Kind, size and seed of the tests over many seeds.
template <class Check>
void ForEachGrown(const Check& check) {
    for (const std::string_view kind : kKinds) {
        for (const std::int64_t size : kSizes) {
            for (std::uint64_t seed = 0; seed < kSeeds; ++seed) {
                SCOPED_TRACE(std::format("{}, {} Main Buildings, seed {}", kind, size, seed));
                check(Grow(kind, size, seed), size);
            }
        }
    }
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

double AreaSquareM(const Rings& area) {
    return TwiceAreaToSquareMetres(TwiceSignedArea(std::span<const Ring>(area)));
}

// The largest distance between two points of `ring`, in metres, and the two points.
std::pair<GridPoint, GridPoint> FarthestPair(const Ring& ring) {
    std::pair<GridPoint, GridPoint> farthest{ring.front(), ring.front()};
    double farthestM = 0.0;
    for (const GridPoint& a : ring) {
        for (const GridPoint& b : ring) {
            if (DistanceM(a, b) > farthestM) {
                farthestM = DistanceM(a, b);
                farthest = {a, b};
            }
        }
    }
    return farthest;
}

// How far `ring` reaches across the line through `through` at right angles to the line from
// `from` to `to`, in metres: the length of that line inside the ring, from its first crossing of
// an edge to its last.
double WidthAcrossM(const Ring& ring, const GridPoint& from, const GridPoint& to,
                    const GridPoint& through) {
    const double alongEast = static_cast<double>(to.mEast - from.mEast);
    const double alongNorth = static_cast<double>(to.mNorth - from.mNorth);
    const double length = std::sqrt((alongEast * alongEast) + (alongNorth * alongNorth));
    const double acrossEast = -alongNorth / length;
    const double acrossNorth = alongEast / length;
    double lowest = 0.0;
    double highest = 0.0;
    for (std::size_t i = 0; i < ring.size(); ++i) {
        const GridPoint& a = ring[i];
        const GridPoint& b = ring[(i + 1) % ring.size()];
        // Where along the line through `through` the edge crosses it, if it does.
        const auto sideOf = [&](const GridPoint& point) {
            return ((static_cast<double>(point.mEast - through.mEast) * alongEast) +
                    (static_cast<double>(point.mNorth - through.mNorth) * alongNorth)) /
                   length;
        };
        const double sideA = sideOf(a);
        const double sideB = sideOf(b);
        if ((sideA < 0.0) == (sideB < 0.0)) {
            continue;
        }
        const double share = sideA / (sideA - sideB);
        const double east = static_cast<double>(a.mEast - through.mEast) +
                            (share * static_cast<double>(b.mEast - a.mEast));
        const double north = static_cast<double>(a.mNorth - through.mNorth) +
                             (share * static_cast<double>(b.mNorth - a.mNorth));
        const double across = (east * acrossEast) + (north * acrossNorth);
        lowest = std::min(lowest, across);
        highest = std::max(highest, across);
    }
    return (highest - lowest) / static_cast<double>(MetresToGu(1.0));
}

// The points that both centre lines hold, in the order of the first.
std::vector<GridPoint> SharedPoints(const Path& first, const Path& second) {
    std::vector<GridPoint> shared;
    for (const GridPoint& point : first) {
        if (std::ranges::find(second, point) != second.end()) {
            shared.push_back(point);
        }
    }
    return shared;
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

} // namespace

TEST(Growth, LaysOutLayoutsWithoutAMistakeWhoseStreetsConnectAndAre13MWide) {
    std::size_t checked = 0;
    ForEachGrown([&](const Grown& grown, std::int64_t) {
        const std::vector<LayoutMistake> mistakes = CheckLayout(grown.mLayout);
        for (const LayoutMistake& mistake : mistakes) {
            ADD_FAILURE() << Describe(mistake);
        }
        EXPECT_EQ(grown.mLayout.mPhases.size(), 1U);
        EXPECT_EQ(grown.mLayout.mDistricts.size(), 1U);
        EXPECT_GE(grown.mLayout.mStreets.size(), 2U);
        // 13 m, from `main_street` for a village up to 45.
        for (const Street& street : grown.mLayout.mStreets) {
            EXPECT_TRUE(street.mIsMainStreet);
            EXPECT_EQ(street.mHalfWidthGu, MetresToGu(6.5));
        }
        ++checked;
    });
    EXPECT_EQ(checked, kKinds.size() * kSizes.size() * kSeeds);
}

TEST(Growth, AddsThePhaseTheDistrictAndMainStreetsAsWideAsMainStreetSays) {
    const Grown grown = Grow("green_village", 30, 7);
    const Layout& layout = grown.mLayout;
    ASSERT_EQ(layout.mPhases.size(), 1U);
    EXPECT_EQ(layout.mPhases[0], (CityGrammar::Detail::Phase{.mEra = "Pre-industrial",
                                                             .mRank = "village",
                                                             .mMainBuildingsAsked = 30,
                                                             .mMainBuildingsMade = 0}));
    ASSERT_EQ(layout.mDistricts.size(), 1U);
    EXPECT_EQ(layout.mDistricts[0].mEra, "Pre-industrial");
    EXPECT_EQ(layout.mDistricts[0].mDistrictKind, "green_village");
    EXPECT_EQ(layout.mDistricts[0].mPhase, 0U);
    EXPECT_EQ(grown.mChoice.mForm, CentreForm::Green);
    for (const Street& street : layout.mStreets) {
        EXPECT_TRUE(street.mIsMainStreet);
        EXPECT_EQ(street.mHalfWidthGu, MetresToGu(6.5));
    }
    for (const Block& block : layout.mBlocks) {
        EXPECT_EQ(block.mDistrict, 0U);
    }
}

TEST(Growth, LetAtMostTwoMainStreetsPassThroughTheCentre) {
    std::size_t through = 0;
    ForEachGrown([&](const Grown& grown, std::int64_t) {
        const auto passing = std::ranges::count_if(grown.mLayout.mStreets, [&](const Street& s) {
            return s.mIsMainStreet &&
                   std::ranges::find(s.mCentreLine, grown.mLayout.mCentre) != s.mCentreLine.end();
        });
        EXPECT_LE(passing, 2);
        through += passing == 2 ? 1U : 0U;
    });
    // The roads and crossings, but not the greens, have two Main Streets at the Centre.
    EXPECT_GT(through, kSizes.size() * kSeeds / 2);
}

TEST(Growth, LetEveryMainStreetReachBeyondTheOutline) {
    ForEachGrown([](const Grown& grown, std::int64_t) {
        const Ring& outline = grown.mLayout.mDistricts.at(0).mOutline.front();
        for (const Street& street : grown.mLayout.mStreets) {
            EXPECT_EQ(Locate(outline, street.mCentreLine.back()), RingSide::Outside);
            // It leaves the outline outwards: its last segment leads away from the Centre.
            const GridPoint& last = street.mCentreLine.back();
            const GridPoint& before = street.mCentreLine[street.mCentreLine.size() - 2];
            EXPECT_GT(DistanceM(grown.mLayout.mCentre, last),
                      DistanceM(grown.mLayout.mCentre, before));
        }
    });
}

TEST(Growth, LaysOutAStreetFrontCloseToTheOneAsked) {
    double worst = 0.0;
    std::size_t checked = 0;
    ForEachGrown([&](const Grown& grown, std::int64_t size) {
        const std::string& kind = grown.mLayout.mDistricts.at(0).mDistrictKind;
        const auto found = std::ranges::find(PreIndustrial().mDistrictKinds, kind,
                                             &CityGrammar::Detail::DistrictKind::mName);
        ASSERT_NE(found, PreIndustrial().mDistrictKinds.end());
        ASSERT_TRUE(found->mMainBuildingsFit.has_value());
        // As many Main Buildings fit on 100 m of street front as the Rule File says.
        EXPECT_NEAR(grown.mChoice.mAskedFrontM,
                    static_cast<double>(size) / found->mMainBuildingsFit->mCount.mValue * 100.0,
                    1e-9);
        const double share =
            std::abs(grown.mChoice.mStreetFrontM / grown.mChoice.mAskedFrontM - 1.0);
        EXPECT_LE(share, kFrontShare);
        worst = std::max(worst, share);
        ++checked;
    });
    EXPECT_EQ(checked, kKinds.size() * kSizes.size() * kSeeds);
    std::printf("The street front came within %.1f %% of the one asked.\n", worst * 100.0);
}

TEST(Growth, MakesAGreenOfAbout190By48MAt20MainBuildingsWithThePondInside) {
    for (std::uint64_t seed = 0; seed < kSeeds; ++seed) {
        SCOPED_TRACE(seed);
        const Grown grown = Grow("green_village", 20, seed);
        const std::vector<const Block*> greens = BlocksOf(grown.mLayout, AmenityKind::Green);
        ASSERT_EQ(greens.size(), 1U);
        // From where its two Main Streets fork to where they join again.
        ASSERT_EQ(grown.mLayout.mStreets.size(), 2U);
        const std::vector<GridPoint> forks = SharedPoints(grown.mLayout.mStreets[0].mCentreLine,
                                                          grown.mLayout.mStreets[1].mCentreLine);
        ASSERT_EQ(forks.size(), 2U);
        EXPECT_NEAR(DistanceM(forks[0], forks[1]), 190.0, 19.0);
        // Its land ends where the streets part far enough to leave some between them.
        const Ring& green = greens[0]->mArea.front();
        const auto [from, to] = FarthestPair(green);
        EXPECT_GT(DistanceM(from, to), 0.8 * DistanceM(forks[0], forks[1]));
        EXPECT_NEAR(WidthAcrossM(green, from, to, grown.mLayout.mCentre), 48.0, 7.0);
        ASSERT_EQ(grown.mLayout.mWater.size(), 1U);
        const Rings& pond = grown.mLayout.mWater[0];
        EXPECT_GT(AreaSquareM(pond), 200.0);
        const std::optional<Rings> outside =
            CityGrammar::Detail::Boolean(BooleanOperation::Difference, pond, greens[0]->mArea);
        ASSERT_TRUE(outside.has_value());
        EXPECT_TRUE(outside->empty());
    }
}

TEST(Growth, MakesTheGreenLongerWithMoreMainBuildings) {
    for (std::uint64_t seed = 0; seed < 5; ++seed) {
        const auto lengthM = [&](std::int64_t size) {
            const Grown grown = Grow("green_village", size, seed);
            const auto [from, to] =
                FarthestPair(BlocksOf(grown.mLayout, AmenityKind::Green).at(0)->mArea.front());
            return DistanceM(from, to);
        };
        EXPECT_GT(lengthM(45), 1.8 * lengthM(20)) << seed;
    }
}

TEST(Growth, KeepsEveryBlockAtMost5Hectares) {
    std::size_t checked = 0;
    ForEachGrown([&](const Grown& grown, std::int64_t) {
        for (const Block& block : grown.mLayout.mBlocks) {
            EXPECT_LE(AreaSquareM(block.mArea), static_cast<double>(kMaxBlockSquareM));
        }
        ++checked;
    });
    EXPECT_EQ(checked, kKinds.size() * kSizes.size() * kSeeds);
}

TEST(Growth, LeadsSideRoadsFromTheGreenOnlyWhenItsTwoRoadsLeaveBlocksTooLarge) {
    std::size_t withSideRoads = 0;
    for (std::uint64_t seed = 0; seed < kSeeds; ++seed) {
        SCOPED_TRACE(seed);
        // At 20, the green and its two roads hold the street front.
        EXPECT_EQ(Grow("green_village", 20, seed).mLayout.mStreets.size(), 2U);
        const Grown large = Grow("green_village", 45, seed);
        const std::size_t streets = large.mLayout.mStreets.size();
        EXPECT_TRUE(streets == 2 || streets == 4) << streets;
        withSideRoads += streets == 4 ? 1U : 0U;
    }
    // At 45, the two roads at the ends would leave Blocks over 5 ha beside the green in most.
    EXPECT_GT(withSideRoads, kSeeds / 2);
}

TEST(Growth, LeadsSideRoadsFromTheRoadOnlyBeyondTheLargestSizeOfTheOtherForms) {
    std::size_t roads = 0;
    std::size_t withSideRoads = 0;
    ForEachGrown([&](const Grown& grown, std::int64_t) {
        if (grown.mChoice.mForm != CentreForm::Road) {
            return;
        }
        ++roads;
        const std::size_t streets = grown.mLayout.mStreets.size();
        EXPECT_TRUE(streets == 2 || streets == 4) << streets;
        if (streets == 4) {
            ++withSideRoads;
            EXPECT_GT(grown.mChoice.mFactor, kLargestSize);
        }
    });
    std::printf("%zu of %zu roads have side roads.\n", withSideRoads, roads);
    EXPECT_GT(withSideRoads, 0U);
    EXPECT_LT(withSideRoads, roads);
}

TEST(Growth, MakesAChurchyardOfAbout1350SquareMetres) {
    ForEachGrown([](const Grown& grown, std::int64_t) {
        const std::vector<const Block*> churchyards = BlocksOf(grown.mLayout, AmenityKind::Church);
        ASSERT_EQ(churchyards.size(), 1U);
        EXPECT_NEAR(AreaSquareM(churchyards[0]->mArea), 1350.0, 1350.0 * 0.01);
    });
}

TEST(Growth, GivesTheSameLayoutForTheSameSeed) {
    std::size_t checked = 0;
    for (const std::string_view kind : kKinds) {
        for (const std::int64_t size : kSizes) {
            for (std::uint64_t seed = 0; seed < 8; ++seed) {
                SCOPED_TRACE(std::format("{}, {} Main Buildings, seed {}", kind, size, seed));
                const Grown first = Grow(kind, size, seed);
                EXPECT_EQ(first.mLayout, Grow(kind, size, seed).mLayout);
                EXPECT_NE(first.mLayout, Grow(kind, size, seed + 1).mLayout);
                ++checked;
            }
        }
    }
    EXPECT_EQ(checked, kKinds.size() * kSizes.size() * 8);
}

TEST(Growth, RollsEachFormOfAVillage) {
    std::array<std::size_t, 3> counts{};
    for (std::uint64_t seed = 0; seed < 60; ++seed) {
        ++counts.at(static_cast<std::size_t>(Grow("village", 20, seed).mChoice.mForm.value()));
    }
    for (const std::size_t count : counts) {
        EXPECT_GE(count, 10U);
    }
}

TEST(Growth, StopsTryingSizesWhenItsFlagIsSet) {
    const std::atomic<bool> stop = true;
    Layout layout;
    const Result<GrowthChoice> choice = GrowFirstPhase(
        layout, PhaseOf(PreIndustrial(), "village", 45), PreIndustrial(), 3, nullptr, &stop);
    ASSERT_TRUE(choice.has_value());
    // Only the smallest size was tried, though 45 Main Buildings want a larger one.
    EXPECT_DOUBLE_EQ(choice->mFactor, 0.7);
    EXPECT_GT(Grow("village", 45, 3).mChoice.mFactor, 1.0);
}

TEST(Growth, LeavesTheRoadsOfTheGreenUnbuiltWhenItsFlagIsSet) {
    const std::atomic<bool> stop = true;
    std::size_t checked = 0;
    for (std::uint64_t seed = 0; seed < 5; ++seed) {
        SCOPED_TRACE(seed);
        Layout layout;
        const Result<GrowthChoice> choice =
            GrowFirstPhase(layout, PhaseOf(PreIndustrial(), "green_village", 45), PreIndustrial(),
                           seed, nullptr, &stop);
        ASSERT_TRUE(choice.has_value());
        EXPECT_DOUBLE_EQ(choice->mFactor, 0.7);
        ASSERT_EQ(layout.mStreets.size(), 2U);
        // The street front is the green's alone, at the smallest size: no road is built and no side
        // road leads off, though 45 Main Buildings ask for far more.
        const CentreSketch green =
            SketchCentre(CentreForm::Green,
                         {.mSeed = seed,
                          .mFactor = 0.7,
                          .mStreetWidthM = 2.0 * GuToMetres(layout.mStreets.front().mHalfWidthGu)});
        EXPECT_DOUBLE_EQ(choice->mStreetFrontM, StreetFrontM(green));
        EXPECT_LT(choice->mStreetFrontM, Grow("green_village", 45, seed).mChoice.mStreetFrontM);
        EXPECT_TRUE(CheckLayout(layout).empty());
        ++checked;
    }
    EXPECT_EQ(checked, 5U);
}

TEST(Growth, BuildsVillagesUpTo45WithoutLanes) {
    for (std::uint64_t seed = 0; seed < 5; ++seed) {
        EXPECT_EQ(Grow("village", 45, seed).mChoice.mLanes, 0U);
        EXPECT_GT(Grow("village", 100, seed).mChoice.mLanes, 0U);
    }
    Layout empty;
    const Result<GrowthChoice> large =
        GrowFirstPhase(empty, PhaseOf(PreIndustrial(), "village", 351), PreIndustrial(), 1);
    ASSERT_FALSE(large.has_value());
    EXPECT_EQ(large.error().mCode, ErrorCode::OutOfRange);
    EXPECT_EQ(empty, Layout{});
}

#if CITY_GRAMMAR_ASSERTIONS
TEST(GrowthDeathTest, BuildsOnlyTheFirstPhase) {
    GTEST_FLAG_SET(death_test_style, "threadsafe");
    Layout layout = Grow("village", 20, 1).mLayout;
    EXPECT_DEATH(static_cast<void>(GrowFirstPhase(layout, PhaseOf(PreIndustrial(), "village", 20),
                                                  PreIndustrial(), 1)),
                 "Growth builds only the first Phase");
}
#endif

TEST(Growth, RefusesAFormItDoesNotBuildAndStreetsWithoutWidthOrCentre) {
    const auto builtIn = std::ranges::find(CityGrammar::BuiltInRuleFiles(), "Pre-industrial",
                                           &CityGrammar::BuiltInRuleFile::mEra);
    ASSERT_NE(builtIn, CityGrammar::BuiltInRuleFiles().end());
    const std::string text(builtIn->mText);
    const auto refused = [&](std::string_view replace, std::string_view with,
                             std::string_view kind) {
        std::string changed = text;
        const std::size_t at = changed.find(replace);
        EXPECT_NE(at, std::string::npos) << replace;
        changed.replace(at, replace.size(), with);
        const std::optional<RuleFile> file = ReadBuiltIn({.mEra = builtIn->mEra, .mText = changed});
        if (!file.has_value()) {
            return std::string("unreadable");
        }
        Layout layout;
        const Result<GrowthChoice> grown =
            GrowFirstPhase(layout, PhaseOf(*file, kind, 20), *file, 1);
        EXPECT_FALSE(grown.has_value());
        EXPECT_EQ(layout, Layout{});
        return grown.has_value() ? std::string() : grown.error().mMessage;
    };
    EXPECT_EQ(refused(R"(form = { per = "district", from = "100%: green" })",
                      R"(form = { per = "district", from = "100%: ring" })", "green_village"),
              "The centre of the streets of the District Kind green_village gives ring, but "
              "Growth builds only the forms green, road, crossing and market");
    EXPECT_EQ(
        refused("main_street = [ { when = \"phase.main_buildings > 45\", do = 15 }, { do = 13 "
                "} ]",
                "", "village"),
        "The streets of the District Kind village lack main_street");
    EXPECT_EQ(refused("centre = \"form\"\n", "", "village"),
              "The streets of the District Kind village lack centre");
    EXPECT_EQ(refused("main_buildings_per_100_m = 2.75", "", "village"),
              "The District Kind village doesn't say how many Main Buildings fit on 100 m of "
              "street front: it has no main_buildings_per_100_m");
}

TEST(Growth, DrawsPlansOfEachForm) {
    std::array<std::size_t, 3> drawn{};
    for (std::uint64_t seed = 0; seed < 60; ++seed) {
        const Grown grown = Grow("village", 20 + static_cast<std::int64_t>(seed % 26), seed);
        std::size_t& count = drawn.at(static_cast<std::size_t>(grown.mChoice.mForm.value()));
        if (count >= 3) {
            continue;
        }
        ++count;
        constexpr std::array<std::string_view, 3> kNames = {"green", "road", "crossing"};
        ASSERT_NO_FATAL_FAILURE(WritePlan(
            grown.mLayout,
            std::format("growth-{}-seed-{}.png",
                        kNames.at(static_cast<std::size_t>(grown.mChoice.mForm.value())), seed)));
    }
    EXPECT_EQ(drawn, (std::array<std::size_t, 3>{3, 3, 3}));
}
