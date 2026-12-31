#include "Growth/LanesPhase.hpp"

#include "Blocks/Blocks.hpp"
#include "Geometry/Clipper.hpp"
#include "Geometry/Grid.hpp"
#include "Geometry/Polygon.hpp"
#include "Growth/CentreForms.hpp"
#include "Growth/GrownLanes.hpp"
#include "Growth/Growth.hpp"
#include "Growth/Phases.hpp"
#include "Layout/Layout.hpp"
#include "Layout/LayoutCheck.hpp"
#include "Layout/StreetLand.hpp"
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
#include <vector>

// Growth of the first Phase with lanes, `grown_lanes`, with the built-in Pre-industrial Rule File,
// followed by AddBlocks: villages above 45 Main Buildings and grown towns with a market square.

using CityGrammar::EncodePng;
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
using CityGrammar::Detail::DrawLayout;
using CityGrammar::Detail::GridPoint;
using CityGrammar::Detail::GrowFirstPhase;
using CityGrammar::Detail::GrowthChoice;
using CityGrammar::Detail::GuToMetres;
using CityGrammar::Detail::kCrossingDrawings;
using CityGrammar::Detail::kLanesCrossingReachM;
using CityGrammar::Detail::kLanesCrossingStreets;
using CityGrammar::Detail::kLaneWidthChange;
using CityGrammar::Detail::kMaxBlockSquareM;
using CityGrammar::Detail::kNarrowLaneM;
using CityGrammar::Detail::Layout;
using CityGrammar::Detail::LayoutMistake;
using CityGrammar::Detail::MetresToGu;
using CityGrammar::Detail::OffsetJoin;
using CityGrammar::Detail::Path;
using CityGrammar::Detail::ResolvedPhase;
using CityGrammar::Detail::Ring;
using CityGrammar::Detail::Rings;
using CityGrammar::Detail::RuleFile;
using CityGrammar::Detail::SketchCentre;
using CityGrammar::Detail::Street;
using CityGrammar::Detail::StreetLand;
using CityGrammar::Detail::TwiceAreaToSquareMetres;
using CityGrammar::Detail::TwiceSignedArea;
using RuleFileChecks::ReadBuiltInOfEra;

namespace {

// A District Kind and a size of the tests over many seeds.
struct Case {
    std::string_view mKind;
    std::int64_t mMainBuildings = 0;
};

constexpr std::array<Case, 8> kCases = {{{"village", 46},
                                         {"village", 100},
                                         {"village", 200},
                                         {"village", 350},
                                         {"grown_town", 80},
                                         {"grown_town", 130},
                                         {"grown_town", 200},
                                         {"village", 150}}};
constexpr std::uint64_t kSeeds = 12;

// The Slider `junctions` at its ends, for villages of 150.
constexpr std::array<double, 2> kJunctionsM = {40.0, 90.0};

// How close the street front comes to the one asked for, as a share of it, in a village and in a
// grown town of 200. The lanes stop at the first that reaches it, and the size factors that are
// tried move it by a few per cent: the worst of the seeds tried is 7 %, a village of 46.
constexpr double kFrontShare = 0.08;

// How far the street front of a grown town of 80 to 200 may lie above the one asked for. The
// market square, the churchyard, the lanes round them and round the town and the Main Streets
// between them already hold more street front than `main_buildings_per_100_m` asks for in a small
// town: with the 7.5 of the Rule File, the worst of the seeds tried is 41.5 %.
constexpr double kSmallTownFrontShare = 1.15;

// How close the market square comes to its area, as a share of it: the streets round it are
// rounded to the grid, and its crooked sides lie a little nearer than half a street's width.
constexpr double kSquareShare = 0.02;

const RuleFile& PreIndustrial() {
    static const RuleFile file = ReadBuiltInOfEra("Pre-industrial").value_or(RuleFile{});
    return file;
}

// The Pre-industrial Rule File with the Slider `junctions` at `metres`.
RuleFile WithJunctions(double metres) {
    RuleFile file = PreIndustrial();
    for (CityGrammar::Detail::SliderDefinition& slider : file.mSliders) {
        if (slider.mName == "junctions") {
            slider.mValue = metres;
        }
    }
    return file;
}

ResolvedPhase PhaseOf(const RuleFile& file, std::string_view kind, std::int64_t mainBuildings) {
    const auto found =
        std::ranges::find(file.mDistrictKinds, kind, &CityGrammar::Detail::DistrictKind::mName);
    EXPECT_NE(found, file.mDistrictKinds.end()) << kind;
    return {.mEra = file.mEra,
            .mRuleFile = 0,
            .mDistrictKind = static_cast<std::size_t>(found - file.mDistrictKinds.begin()),
            .mRank = kind == "grown_town" ? Rank::SmallTown : Rank::Village,
            .mMainBuildings = mainBuildings};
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

bool IsTown(const Case& grownCase) {
    return grownCase.mKind == "grown_town";
}

// The streets that aren't Main Streets.
std::vector<const Street*> LanesOf(const Layout& layout) {
    std::vector<const Street*> lanes;
    for (const Street& street : layout.mStreets) {
        if (!street.mIsMainStreet) {
            lanes.push_back(&street);
        }
    }
    return lanes;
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

// Whether a street other than `self` holds `point`.
bool HeldByAnother(const Layout& layout, const Street& self, const GridPoint& point) {
    return std::ranges::any_of(layout.mStreets, [&](const Street& street) {
        return &street != &self &&
               std::ranges::find(street.mCentreLine, point) != street.mCentreLine.end();
    });
}

double AreaSquareM(const Rings& area) {
    return TwiceAreaToSquareMetres(TwiceSignedArea(std::span<const Ring>(area)));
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
    Case mCase = {};
    std::string mName = {};
};

// Every case and seed of the tests over many seeds, and villages of 150 with the Slider
// `junctions` at 40 and at 90 m, grown once for all tests: CTest runs them in one process
// (tests/CMakeLists.txt).
const std::vector<GrownCase>& AllGrown() {
    static const std::vector<GrownCase> all = [] {
        std::vector<GrownCase> grown;
        for (const Case& grownCase : kCases) {
            for (std::uint64_t seed = 0; seed < kSeeds; ++seed) {
                grown.push_back(
                    {.mGrown = Grow(grownCase.mKind, grownCase.mMainBuildings, seed),
                     .mCase = grownCase,
                     .mName = std::format("{}, {} Main Buildings, seed {}", grownCase.mKind,
                                          grownCase.mMainBuildings, seed)});
            }
        }
        for (const double junctionsM : kJunctionsM) {
            const RuleFile file = WithJunctions(junctionsM);
            for (std::uint64_t seed = 0; seed < kSeeds; ++seed) {
                grown.push_back(
                    {.mGrown = Grow("village", 150, seed, file),
                     .mCase = {.mKind = "village", .mMainBuildings = 150},
                     .mName = std::format("village, 150 Main Buildings, junctions {} m, seed {}",
                                          junctionsM, seed)});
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
        check(grown.mGrown, grown.mCase);
        ++checked;
    }
    return checked;
}

constexpr std::size_t kLayouts = (kCases.size() + kJunctionsM.size()) * kSeeds;

} // namespace

TEST(LanesPhase, LaysOutLayoutsWithoutAMistakeWhoseStreetsConnect) {
    const std::size_t checked = ForEachGrown([](const Grown& grown, const Case&) {
        // CheckLayout also finds streets that don't connect, or meet other than at shared points.
        for (const LayoutMistake& mistake : CheckLayout(grown.mLayout)) {
            ADD_FAILURE() << Describe(mistake);
        }
        EXPECT_EQ(grown.mLayout.mPhases.size(), 1U);
        EXPECT_EQ(grown.mLayout.mDistricts.size(), 1U);
    });
    EXPECT_EQ(checked, kLayouts);
}

TEST(LanesPhase, MakesMainStreetsAsWideAsMainStreetSays) {
    ForEachGrown([](const Grown& grown, const Case& grownCase) {
        // 15 m for a village above 45, 8 m for a grown town.
        const std::int64_t halfWidthGu = MetresToGu(IsTown(grownCase) ? 4.0 : 7.5);
        for (const Street& street : grown.mLayout.mStreets) {
            if (street.mIsMainStreet) {
                EXPECT_EQ(street.mHalfWidthGu, halfWidthGu);
            }
        }
    });
}

TEST(LanesPhase, GivesLanesTheirWidthsWithinAThird) {
    std::size_t lanes = 0;
    std::size_t changed = 0;
    ForEachGrown([&](const Grown& grown, const Case& grownCase) {
        // 9 m in a village, 6.2 m in a grown town, whose narrow lanes are 4 m.
        const double laneM = IsTown(grownCase) ? 6.2 : 9.0;
        // A width is twice a half width rounded to the grid, so it may lie a grid unit off.
        const double roundingM = GuToMetres(1);
        for (const Street* street : LanesOf(grown.mLayout)) {
            const double widthM = 2.0 * GuToMetres(street->mHalfWidthGu);
            if (IsTown(grownCase) && street->mHalfWidthGu == MetresToGu(kNarrowLaneM / 2.0)) {
                continue;
            }
            EXPECT_GE(widthM, laneM * (1.0 - kLaneWidthChange) - roundingM);
            EXPECT_LE(widthM, laneM * (1.0 + kLaneWidthChange) + roundingM);
            EXPECT_GT(widthM, laneM * 2.0 / 3.0);
            EXPECT_LT(widthM, laneM * 4.0 / 3.0);
            ++lanes;
            changed += std::abs(widthM - laneM) > 0.5 ? 1U : 0U;
        }
    });
    // Widths change along the way.
    EXPECT_GT(lanes, 500U);
    EXPECT_GT(changed, lanes / 3);
}

TEST(LanesPhase, GrowsMoreLanesForMoreMainBuildingsAndCloserJunctions) {
    const auto lanesOf = [](std::string_view kind, std::int64_t mainBuildings,
                            const RuleFile& file) {
        std::size_t lanes = 0;
        for (std::uint64_t seed = 0; seed < kSeeds; ++seed) {
            lanes += Grow(kind, mainBuildings, seed, file).mChoice.mLanes;
        }
        return lanes;
    };
    EXPECT_GT(lanesOf("village", 350, PreIndustrial()),
              2 * lanesOf("village", 150, PreIndustrial()));
    EXPECT_GT(lanesOf("village", 150, WithJunctions(40.0)),
              lanesOf("village", 150, WithJunctions(90.0)));
}

TEST(LanesPhase, LetsSomeLanesOfAVillageEndInTheFieldsButNoneOfATown) {
    std::size_t villageEnds = 0;
    std::size_t villageLanes = 0;
    ForEachGrown([&](const Grown& grown, const Case& grownCase) {
        for (const Street* street : LanesOf(grown.mLayout)) {
            const bool open = !HeldByAnother(grown.mLayout, *street, street->mCentreLine.back()) ||
                              !HeldByAnother(grown.mLayout, *street, street->mCentreLine.front());
            if (IsTown(grownCase)) {
                EXPECT_FALSE(open);
            } else {
                villageEnds += open ? 1U : 0U;
                ++villageLanes;
            }
        }
    });
    // `dead_ends` is 15 % for a village: some, but far from all.
    EXPECT_GT(villageEnds, 0U);
    EXPECT_LT(villageEnds, villageLanes / 4);
}

TEST(LanesPhase, GivesAGrownTownItsNarrowLaneRoundItAndRoundTheChurchyard) {
    std::size_t towns = 0;
    ForEachGrown([&](const Grown& grown, const Case& grownCase) {
        if (!IsTown(grownCase)) {
            return;
        }
        ++towns;
        const Layout& layout = grown.mLayout;
        std::vector<Street> narrow;
        for (const Street& street : layout.mStreets) {
            if (street.mHalfWidthGu == MetresToGu(kNarrowLaneM / 2.0)) {
                narrow.push_back(street);
            }
        }
        // Round the town: every point of the District's outline lies on a narrow lane.
        for (const GridPoint& point : layout.mDistricts.at(0).mOutline.front()) {
            EXPECT_TRUE(std::ranges::any_of(narrow, [&](const Street& street) {
                return std::ranges::find(street.mCentreLine, point) != street.mCentreLine.end();
            }));
        }
        // Round the churchyard: a band along its edge is all churchyard or narrow lane.
        const std::vector<const Block*> churchyards = BlocksOf(layout, AmenityKind::Church);
        ASSERT_EQ(churchyards.size(), 1U);
        const std::optional<Rings> band = CityGrammar::Detail::OffsetRings(
            churchyards[0]->mArea, MetresToGu(1.5), OffsetJoin::Mitre);
        const std::optional<Rings> lanes = StreetLand(narrow);
        ASSERT_TRUE(band.has_value() && lanes.has_value());
        const std::optional<Rings> covered =
            CityGrammar::Detail::Boolean(BooleanOperation::Union, *lanes, churchyards[0]->mArea);
        ASSERT_TRUE(covered.has_value());
        const std::optional<Rings> left =
            CityGrammar::Detail::Boolean(BooleanOperation::Difference, *band, *covered);
        ASSERT_TRUE(left.has_value());
        EXPECT_LT(left->empty() ? 0.0 : AreaSquareM(*left), 1.0);
        EXPECT_NEAR(AreaSquareM(churchyards[0]->mArea), 1800.0, 1800.0 * 0.01);
    });
    EXPECT_EQ(towns, 3 * kSeeds);
}

TEST(LanesPhase, MakesAMarketSquareOfAbout1400SquareMetresInEveryTown) {
    std::size_t squares = 0;
    ForEachGrown([&](const Grown& grown, const Case& grownCase) {
        const std::vector<const Block*> markets =
            BlocksOf(grown.mLayout, AmenityKind::MarketSquare);
        if (!IsTown(grownCase)) {
            EXPECT_TRUE(markets.empty());
            return;
        }
        ASSERT_EQ(markets.size(), 1U);
        EXPECT_NEAR(AreaSquareM(markets[0]->mArea), 1400.0, 1400.0 * kSquareShare);
        ++squares;
    });
    EXPECT_EQ(squares, 3 * kSeeds);
}

TEST(LanesPhase, KeepsEveryBlockAtMost5Hectares) {
    ForEachGrown([](const Grown& grown, const Case&) {
        for (const Block& block : grown.mLayout.mBlocks) {
            EXPECT_LE(AreaSquareM(block.mArea), static_cast<double>(kMaxBlockSquareM));
        }
    });
}

TEST(LanesPhase, LaysOutAStreetFrontCloseToTheOneAsked) {
    double worstVillage = 0.0;
    double worstTown = 0.0;
    ForEachGrown([&](const Grown& grown, const Case& grownCase) {
        const double share = grown.mChoice.mStreetFrontM / grown.mChoice.mAskedFrontM - 1.0;
        if (IsTown(grownCase)) {
            EXPECT_GE(share, -kFrontShare);
            EXPECT_LE(share, kSmallTownFrontShare);
            if (grownCase.mMainBuildings == 200) {
                EXPECT_LE(share, kFrontShare);
            }
            worstTown = std::max(worstTown, std::abs(share));
        } else {
            EXPECT_LE(std::abs(share), kFrontShare);
            worstVillage = std::max(worstVillage, std::abs(share));
        }
    });
    std::printf("The street front came within %.1f %% of the one asked in a village, and within "
                "%.1f %% in a grown town.\n",
                worstVillage * 100.0, worstTown * 100.0);
}

TEST(LanesPhase, GivesTheSameLayoutForTheSameSeed) {
    std::size_t checked = 0;
    for (const Case& grownCase : kCases) {
        for (std::uint64_t seed = 0; seed < 3; ++seed) {
            SCOPED_TRACE(std::format("{}, {} Main Buildings, seed {}", grownCase.mKind,
                                     grownCase.mMainBuildings, seed));
            const Grown first = Grow(grownCase.mKind, grownCase.mMainBuildings, seed);
            EXPECT_EQ(first.mLayout, Grow(grownCase.mKind, grownCase.mMainBuildings, seed).mLayout);
            EXPECT_NE(first.mLayout,
                      Grow(grownCase.mKind, grownCase.mMainBuildings, seed + 1).mLayout);
            ++checked;
        }
    }
    EXPECT_EQ(checked, kCases.size() * 3);
}

TEST(LanesPhase, GrowsVillagesWhoseMainStreetsCrossAtFirstOrWhoseChurchyardLeavesAHair) {
    // The first drawing of the Main Streets crosses itself at every size with seeds 49 and 58.
    // With seeds 168 and 176, rounding leaves a hair between the churchyard and a street
    // (Blocks.AHairBetweenAStreetAndAnAmenityJoinsNoBlocks shows it on a small input).
    for (const std::uint64_t seed : {49U, 58U, 168U, 176U}) {
        for (const std::int64_t mainBuildings : {46, 100}) {
            SCOPED_TRACE(std::format("{} Main Buildings, seed {}", mainBuildings, seed));
            const Grown grown = Grow("village", mainBuildings, seed);
            EXPECT_EQ(grown.mLayout.mDistricts.size(), 1U);
            for (const LayoutMistake& mistake : CheckLayout(grown.mLayout)) {
                ADD_FAILURE() << Describe(mistake);
            }
        }
    }
}

TEST(LanesPhase, DrawsTheMainStreetsAgainWhenNoSizeOfTheFirstDrawingComesCloseToTheFront) {
    // With seed 340368, the Main Streets of the first drawing meet well at only one size, whose
    // street front is a third of the one 113 Main Buildings ask for.
    const Grown grown = Grow("village", 113, 340368);
    EXPECT_NEAR(grown.mChoice.mStreetFrontM / grown.mChoice.mAskedFrontM, 1.0, kFrontShare);
    // The case still shows what it is for: its Main Streets are those of a later drawing. A change
    // to the generator that lets the first drawing come close fails here, not silently.
    ASSERT_FALSE(grown.mLayout.mStreets.empty());
    std::optional<std::size_t> drawn;
    for (std::size_t drawing = 0; drawing < kCrossingDrawings && !drawn; ++drawing) {
        const CentreSketch sketch =
            SketchCentre(CentreForm::Crossing, {.mSeed = 340368,
                                                .mFactor = grown.mChoice.mFactor,
                                                .mCrossingStreets = kLanesCrossingStreets,
                                                .mCrossingReachM = kLanesCrossingReachM,
                                                .mCrossingDrawing = drawing});
        // The Layout's Main Street runs on beyond the sketch's, so its first points tell.
        const Path& sketched = sketch.mStreets.front().mCentreLine;
        const Path& laidOut = grown.mLayout.mStreets.front().mCentreLine;
        if (sketched.size() >= 3 && laidOut.size() >= 3 &&
            std::equal(sketched.begin(), sketched.begin() + 3, laidOut.begin())) {
            drawn = drawing;
        }
    }
    ASSERT_TRUE(drawn.has_value());
    EXPECT_GT(*drawn, 0U);
    for (const LayoutMistake& mistake : CheckLayout(grown.mLayout)) {
        ADD_FAILURE() << Describe(mistake);
    }
}

TEST(LanesPhase, StopsTryingSizesWhenItsFlagIsSet) {
    const std::atomic<bool> stop = true;
    for (std::uint64_t seed = 0; seed < 3; ++seed) {
        Layout layout;
        const Result<GrowthChoice> choice =
            GrowFirstPhase(layout, PhaseOf(PreIndustrial(), "village", 200), PreIndustrial(), seed,
                           nullptr, &stop);
        ASSERT_TRUE(choice.has_value());
        // Only the first size that fits was taken, though 200 Main Buildings want a larger one.
        EXPECT_LT(choice->mFactor, Grow("village", 200, seed).mChoice.mFactor);
        EXPECT_TRUE(CheckLayout(layout).empty());
    }
}

TEST(LanesPhase, RefusesMoreThan350MainBuildings) {
    Layout layout;
    const Result<GrowthChoice> grown =
        GrowFirstPhase(layout, PhaseOf(PreIndustrial(), "village", 351), PreIndustrial(), 1);
    ASSERT_FALSE(grown.has_value());
    EXPECT_EQ(grown.error().mCode, CityGrammar::ErrorCode::OutOfRange);
    EXPECT_EQ(grown.error().mMessage,
              "The first Phase asks for 351 Main Buildings, but Growth lays out lanes for up to "
              "350");
    EXPECT_EQ(layout, Layout{});
}

TEST(LanesPhase, RefusesLanesWithoutGrownLanesOrTheirValuesAndAMarketWithoutItsSquare) {
    const auto builtIn = std::ranges::find(CityGrammar::BuiltInRuleFiles(), "Pre-industrial",
                                           &CityGrammar::BuiltInRuleFile::mEra);
    ASSERT_NE(builtIn, CityGrammar::BuiltInRuleFiles().end());
    const std::string text(builtIn->mText);
    const auto refused = [&](std::string_view replace, std::string_view with, std::string_view kind,
                             std::int64_t mainBuildings) {
        std::string changed = text;
        const std::size_t at = changed.find(replace);
        EXPECT_NE(at, std::string::npos) << replace;
        changed.replace(at, replace.size(), with);
        const std::optional<RuleFile> file =
            RuleFileChecks::ReadBuiltIn({.mEra = builtIn->mEra, .mText = changed});
        if (!file.has_value()) {
            return std::string("unreadable");
        }
        Layout layout;
        const Result<GrowthChoice> grown =
            GrowFirstPhase(layout, PhaseOf(*file, kind, mainBuildings), *file, 1);
        EXPECT_FALSE(grown.has_value());
        EXPECT_EQ(layout, Layout{});
        return grown.has_value() ? std::string() : grown.error().mMessage;
    };
    EXPECT_EQ(refused("technique = \"grown_lanes\"\ncentre = \"form\"",
                      "technique = \"street_grid\"\ncentre = \"form\"", "village", 46),
              "The first Phase asks for 46 Main Buildings of the form crossing, but Growth lays "
              "out more than 45, and the form market, only with the streets grown_lanes, which "
              "the District Kind village lacks");
    EXPECT_EQ(refused("lane = 9\n", "", "village", 100),
              "The streets of the District Kind village lack lane");
    EXPECT_EQ(refused("lane = 9\n", "lane = 0\n", "village", 100),
              "The lane of the streets of the District Kind village gives no number above 0 up "
              "to 2048");
    EXPECT_EQ(refused("follow_centre = 50", "follow_centre = 120", "grown_town", 100),
              "The follow_centre of the streets of the District Kind grown_town gives no number "
              "from 0 up to 100");
    EXPECT_EQ(refused("market_square = { at_most = 1, where = \"centre\", area = 1400, width = "
                      "29, length = 48 }\n",
                      "", "grown_town", 100),
              "The District Kind grown_town has the form market, but no market_square at the "
              "Centre");
}

TEST(LanesPhase, DrawsPlansOfVillagesOf150AndGrownTownsOf130) {
    for (std::uint64_t seed = 1; seed <= 3; ++seed) {
        const Grown village = Grow("village", 150, seed);
        ASSERT_NO_FATAL_FAILURE(
            WritePlan(village.mLayout, std::format("lanes-village-150-seed-{}.png", seed)));
        const Grown town = Grow("grown_town", 130, seed);
        ASSERT_NO_FATAL_FAILURE(
            WritePlan(town.mLayout, std::format("lanes-town-130-seed-{}.png", seed)));
        EXPECT_EQ(town.mChoice.mForm, CentreForm::Market);
        EXPECT_EQ(village.mChoice.mForm, CentreForm::Crossing);
    }
}
