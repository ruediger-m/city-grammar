#include "Blocks/Blocks.hpp"
#include "Geometry/Clipper.hpp"
#include "Geometry/Grid.hpp"
#include "Geometry/Polygon.hpp"
#include "Growth/Directions.hpp"
#include "Growth/LaterPhase.hpp"
#include "Growth/MainStreets.hpp"
#include "Growth/Phases.hpp"
#include "Layout/Layout.hpp"
#include "Layout/LayoutCheck.hpp"
#include "Placement/PhaseEstimate.hpp"
#include "Plan/DrawLayout.hpp"
#include "Rules/RuleFile.hpp"
#include "Rules/Sliders.hpp"
#include "Settlement/SettlementAccess.hpp"
#include "fakes/FakeExecutors.hpp"

#include <CityGrammar/Executor.hpp>
#include <CityGrammar/Plan.hpp>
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
#include <fstream>
#include <ios>
#include <map>
#include <optional>
#include <set>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

// GrowLaterPhase: a Gründerzeit Phase of 900 and one of 140 Main Buildings grown onto the old town
// centres of examples 3 and 4, a grown town and a planned town of 130, seed 1.

using CityGrammar::PhaseSettings;
using CityGrammar::Rank;
using CityGrammar::Result;
using CityGrammar::SettlementSettings;
using CityGrammar::Detail::AddBlocks;
using CityGrammar::Detail::BooleanAreas;
using CityGrammar::Detail::BooleanOperation;
using CityGrammar::Detail::CheckLayout;
using CityGrammar::Detail::CheckOlderPhasesKept;
using CityGrammar::Detail::District;
using CityGrammar::Detail::EstimatePhaseMainBuildings;
using CityGrammar::Detail::GridPoint;
using CityGrammar::Detail::GrowFirstPhaseAsLater;
using CityGrammar::Detail::GrowLaterPhase;
using CityGrammar::Detail::LaterPhaseChoice;
using CityGrammar::Detail::Layout;
using CityGrammar::Detail::LayoutMistake;
using CityGrammar::Detail::PointM;
using CityGrammar::Detail::ResolvedPhase;
using CityGrammar::Detail::ResolvePhases;
using CityGrammar::Detail::Ring;
using CityGrammar::Detail::Rings;
using CityGrammar::Detail::RuleFile;
using CityGrammar::Detail::Street;
using CityGrammar::Detail::ToGrid;

namespace {

constexpr std::uint64_t kSeed = 1;
constexpr std::int64_t kFirstMainBuildings = 130;
constexpr std::string_view kGruenderzeit = "Gründerzeit";

// The texts of the built-in Rule Files, with `tenement_width` moved to `tenementWidthM` when it is
// set.
std::vector<std::string> Texts(std::optional<double> tenementWidthM = std::nullopt) {
    std::vector<std::string> texts;
    for (const CityGrammar::BuiltInRuleFile& file : CityGrammar::BuiltInRuleFiles()) {
        std::string text(file.mText);
        if (tenementWidthM.has_value() && text.find("tenement_width") != std::string::npos) {
            Result<std::string> moved =
                CityGrammar::Detail::MoveSlider(text, "tenement_width", *tenementWidthM);
            if (moved.has_value()) {
                text = std::move(moved).value();
            }
        }
        texts.push_back(std::move(text));
    }
    return texts;
}

std::vector<RuleFile> Read(const std::vector<std::string>& texts) {
    std::vector<RuleFile> files;
    for (const std::string& text : texts) {
        Result<RuleFile> file = CityGrammar::Detail::ReadRuleFile(text);
        if (file.has_value()) {
            files.push_back(std::move(file).value());
        }
    }
    return files;
}

// The settings of the first Phase of `kind`, and of a Gründerzeit Phase of `later` Main Buildings
// when it is set, of District Kind `laterKind` when that is set.
SettlementSettings SettingsOf(std::string_view kind, std::optional<std::int64_t> later,
                              std::optional<std::string_view> laterKind = std::nullopt) {
    SettlementSettings settings{.mSeed = kSeed};
    settings.mPhases.push_back(PhaseSettings{.mEra = "Pre-industrial",
                                             .mMainBuildings = kFirstMainBuildings,
                                             .mDistrictKind = std::string(kind)});
    if (later.has_value()) {
        PhaseSettings phase{.mEra = std::string(kGruenderzeit), .mMainBuildings = *later};
        if (laterKind.has_value()) {
            phase.mDistrictKind = std::string(*laterKind);
        }
        settings.mPhases.push_back(std::move(phase));
    }
    return settings;
}

// The Layout of the first Phase of `kind`, as MakeSettlement makes it; empty when it fails.
const Layout& FirstPhase(std::string_view kind) {
    static std::map<std::string, Layout, std::less<>> sMade;
    const auto found = sMade.find(kind);
    if (found != sMade.end()) {
        return found->second;
    }
    const std::vector<std::string> texts = Texts();
    const std::vector<std::string_view> views(texts.begin(), texts.end());
    Result<CityGrammar::Settlement> settlement =
        CityGrammar::MakeSettlement(SettingsOf(kind, std::nullopt), views, nullptr, nullptr);
    Layout layout;
    if (settlement.has_value()) {
        layout = CityGrammar::Detail::SettlementAccess::LayoutOf(settlement.value());
    }
    return sMade.emplace(std::string(kind), std::move(layout)).first->second;
}

// A later Phase grown onto a first one, with the Blocks of its Districts.
struct Grown {
    Layout mBefore = {};
    Layout mAfter = {};
    Result<LaterPhaseChoice> mChoice = Result<LaterPhaseChoice>(LaterPhaseChoice{});
    ResolvedPhase mPhase = {};
};

// How a test grows a later Phase, apart from the first Phase and the number.
struct GrowOptions {
    CityGrammar::Executor* mExecutor = nullptr;
    std::optional<double> mTenementWidthM = std::nullopt;
    std::optional<std::string_view> mDistrictKind = std::nullopt;
};

Grown Grow(std::string_view kind, std::int64_t mainBuildings, const GrowOptions& options = {}) {
    const std::vector<RuleFile> files = Read(Texts(options.mTenementWidthM));
    const SettlementSettings settings = SettingsOf(kind, mainBuildings, options.mDistrictKind);
    Grown grown;
    grown.mBefore = FirstPhase(kind);
    const Result<std::vector<ResolvedPhase>> phases = ResolvePhases(settings, files);
    if (!phases.has_value() || phases->size() != 2 || grown.mBefore.mPhases.empty()) {
        grown.mChoice = CityGrammar::Unexpected(CityGrammar::Error{
            .mCode = CityGrammar::ErrorCode::OutOfRange, .mMessage = "no first Phase"});
        return grown;
    }
    grown.mPhase = phases->back();
    grown.mAfter = grown.mBefore;
    grown.mChoice = GrowLaterPhase(grown.mAfter, grown.mPhase, files, settings,
                                   &EstimatePhaseMainBuildings, options.mExecutor);
    for (std::size_t d = grown.mBefore.mDistricts.size(); d < grown.mAfter.mDistricts.size(); ++d) {
        AddBlocks(grown.mAfter, static_cast<std::uint32_t>(d));
    }
    return grown;
}

// The four cases of the ticket, each grown once.
struct Case {
    std::string_view mKind;
    std::int64_t mMainBuildings = 0;
    // How far the estimate may miss, as a share.
    double mWithin = 0.0;
};

constexpr std::array<Case, 4> kCases = {{
    {"grown_town", 900, 0.10},
    {"grown_town", 140, 0.25},
    {"planned_town", 900, 0.10},
    {"planned_town", 140, 0.25},
}};

const Grown& GrownCase(std::size_t index) {
    static std::map<std::size_t, Grown> sGrown;
    const auto found = sGrown.find(index);
    if (found != sGrown.end()) {
        return found->second;
    }
    return sGrown.emplace(index, Grow(kCases[index].mKind, kCases[index].mMainBuildings))
        .first->second;
}

std::string NameOf(const Case& grownCase) {
    return std::format("{}-{}", grownCase.mKind, grownCase.mMainBuildings);
}

void WritePlan(const Layout& layout, const std::string& name) {
    const CityGrammar::PlanImage image =
        CityGrammar::RasterisePlan(CityGrammar::Detail::DrawLayout(layout), 1400);
    const Result<std::vector<std::uint8_t>> png = CityGrammar::EncodePng(image);
    ASSERT_TRUE(png.has_value());
    std::ofstream out(std::string(CITY_GRAMMAR_TEST_OUTPUT "/") + name, std::ios::binary);
    out.write(reinterpret_cast<const char*>(png->data()),
              static_cast<std::streamsize>(png->size()));
    EXPECT_TRUE(out.good());
}

// The District Kinds of the Districts that the later Phase of `grown` made.
std::set<std::string> NewKindsOf(const Grown& grown) {
    std::set<std::string> kinds;
    for (std::size_t d = grown.mBefore.mDistricts.size(); d < grown.mAfter.mDistricts.size(); ++d) {
        kinds.insert(grown.mAfter.mDistricts[d].mDistrictKind);
    }
    return kinds;
}

// What is wrong with how the Districts of `layout` cover its land, empty when nothing is: together
// they must make one area without a hole, and none may overlap another. A strip left out along the
// old edge makes a hole, or parts the new Districts from the old ones.
std::string CoverMistake(const std::vector<District>& districts) {
    Rings all;
    CityGrammar::Detail::Int128 sum = 0;
    for (const District& district : districts) {
        all.insert(all.end(), district.mOutline.begin(), district.mOutline.end());
        sum = sum + CityGrammar::Detail::TwiceSignedArea(district.mOutline);
    }
    const std::optional<std::vector<Rings>> together =
        BooleanAreas(BooleanOperation::Union, all, std::span<const Ring>{});
    if (!together.has_value()) {
        return "the union failed";
    }
    // Rounding to the grid leaves slivers far smaller than a square metre where Districts meet.
    const auto large = [](const Ring& ring) {
        const double squareM = CityGrammar::Detail::TwiceAreaToSquareMetres(
            CityGrammar::Detail::TwiceSignedArea(std::span<const Ring>(&ring, 1)));
        return std::abs(squareM) >= 1.0;
    };
    std::vector<Rings> areas;
    for (const Rings& area : *together) {
        if (large(area.front())) {
            areas.push_back(area);
        }
    }
    if (areas.size() != 1) {
        return std::format("the Districts make {} areas", areas.size());
    }
    const auto holes = std::ranges::count_if(areas.front().begin() + 1, areas.front().end(), large);
    if (holes != 0) {
        return std::format("the Districts leave {} holes", holes);
    }
    const double unionSquareM = CityGrammar::Detail::TwiceAreaToSquareMetres(
        CityGrammar::Detail::TwiceSignedArea(areas.front()));
    const double sumSquareM = CityGrammar::Detail::TwiceAreaToSquareMetres(sum);
    // Rounding to the grid explains far less than a square metre for each District.
    if (std::abs(sumSquareM - unionSquareM) > static_cast<double>(districts.size())) {
        return std::format("the Districts overlap: {} m² together, {} m² apart", unionSquareM,
                           sumSquareM);
    }
    return {};
}
} // namespace

TEST(GrowLaterPhase, GrowsPhasesOf900And140OntoTheOldTownCentresWithoutMistakes) {
    for (std::size_t i = 0; i < kCases.size(); ++i) {
        const Case& grownCase = kCases[i];
        SCOPED_TRACE(NameOf(grownCase));
        const Grown& grown = GrownCase(i);
        ASSERT_TRUE(grown.mChoice.has_value()) << grown.mChoice.error().mMessage;
        for (const LayoutMistake& mistake : CheckLayout(grown.mAfter)) {
            ADD_FAILURE() << CityGrammar::Detail::Describe(mistake);
        }
        for (const LayoutMistake& mistake : CheckOlderPhasesKept(grown.mBefore, grown.mAfter)) {
            ADD_FAILURE() << CityGrammar::Detail::Describe(mistake);
        }
        const LaterPhaseChoice& choice = grown.mChoice.value();
        const auto asked = static_cast<double>(grownCase.mMainBuildings);
        EXPECT_LE(std::abs(choice.mEstimate / asked - 1.0), grownCase.mWithin)
            << choice.mEstimate << " after " << choice.mTries << " tries";
        WritePlan(grown.mAfter, std::format("grow-later-{}.png", NameOf(grownCase)));
        WritePlan(grown.mBefore, std::format("grow-later-{}-before.png", grownCase.mKind));
    }
}

TEST(GrowLaterPhase, APhaseOf900GetsTenementsRowsAndVillasAndOneOf140TenementsAndRows) {
    const std::set<std::string> of900 = {"rows", "tenements", "villas"};
    const std::set<std::string> of140 = {"rows", "tenements"};
    for (std::size_t i = 0; i < kCases.size(); ++i) {
        SCOPED_TRACE(NameOf(kCases[i]));
        const Grown& grown = GrownCase(i);
        ASSERT_TRUE(grown.mChoice.has_value()) << grown.mChoice.error().mMessage;
        EXPECT_EQ(NewKindsOf(grown), kCases[i].mMainBuildings == 900 ? of900 : of140);
    }
}

TEST(GrowLaterPhase, EveryNewDistrictConnectsToAnOlderOneAndTheStreetsMakeOneNetwork) {
    for (std::size_t i = 0; i < kCases.size(); ++i) {
        SCOPED_TRACE(NameOf(kCases[i]));
        const Grown& grown = GrownCase(i);
        ASSERT_TRUE(grown.mChoice.has_value()) << grown.mChoice.error().mMessage;
        EXPECT_GT(grown.mAfter.mDistricts.size(), grown.mBefore.mDistricts.size());
        for (const LayoutMistake& mistake : CheckLayout(grown.mAfter)) {
            EXPECT_NE(mistake.mKind, LayoutMistake::Kind::DistrictApart)
                << CityGrammar::Detail::Describe(mistake);
            EXPECT_NE(mistake.mKind, LayoutMistake::Kind::StreetsNotConnected)
                << CityGrammar::Detail::Describe(mistake);
        }
    }
}

namespace {

// A place made by hand, a square of 200 m round the Centre at the origin, with a Main Street from
// the Centre to each of `ends`, in metres: a single segment, so that its road through the fields
// holds no point between the old edge and its end.
Layout SquareWithRoadsTo(const std::vector<PointM>& ends) {
    Layout layout;
    layout.mPhases.push_back({.mEra = "Pre-industrial", .mRank = "small_town"});
    layout.mDistricts.push_back(
        {.mOutline = {Ring{ToGrid({-100.0, -100.0}), ToGrid({100.0, -100.0}),
                           ToGrid({100.0, 100.0}), ToGrid({-100.0, 100.0})}},
         .mEra = "Pre-industrial",
         .mDistrictKind = "grown_town",
         .mPhase = 0});
    for (const PointM& end : ends) {
        layout.mStreets.push_back(Street{.mCentreLine = {GridPoint{}, ToGrid(end)},
                                         .mHalfWidthGu = CityGrammar::Detail::MetresToGu(4.0),
                                         .mIsMainStreet = true});
    }
    return layout;
}

// Grows a Gründerzeit Phase of `mainBuildings` onto `layout`, and checks that CheckLayout finds no
// mistake.
void GrowWithoutMistakes(Layout& layout, std::int64_t mainBuildings) {
    const std::vector<RuleFile> files = Read(Texts());
    const SettlementSettings settings = SettingsOf("grown_town", mainBuildings);
    const Result<std::vector<ResolvedPhase>> phases = ResolvePhases(settings, files);
    ASSERT_TRUE(phases.has_value()) << phases.error().mMessage;
    ASSERT_TRUE(CheckLayout(layout).empty());
    const Layout before = layout;
    const Result<LaterPhaseChoice> choice =
        GrowLaterPhase(layout, phases->back(), files, settings, &EstimatePhaseMainBuildings);
    ASSERT_TRUE(choice.has_value()) << choice.error().mMessage;
    for (const LayoutMistake& mistake : CheckLayout(layout)) {
        ADD_FAILURE() << CityGrammar::Detail::Describe(mistake);
    }
    EXPECT_TRUE(CheckOlderPhasesKept(before, layout).empty());
}

} // namespace

TEST(GrowLaterPhase, LinksItsStreetsToAnOlderRoadThatHoldsNoPointAsFarAsThePhaseReaches) {
    // Before, the streets 1 m beside each road shared no point with it, so the Phase was a network
    // of its own.
    Layout layout = SquareWithRoadsTo({{400.0, 0.0}, {0.0, 400.0}, {-400.0, 0.0}, {0.0, -400.0}});
    const std::size_t older = layout.mStreets.size();
    ASSERT_NO_FATAL_FAILURE(GrowWithoutMistakes(layout, 140));
    // The Phase ends short of the roads' ends, so no Main Street goes on from there: links do, and
    // they lie on the land of the road.
    std::size_t links = 0;
    for (std::size_t s = older; s < layout.mStreets.size(); ++s) {
        const Street& street = layout.mStreets[s];
        const bool atAnEnd =
            std::ranges::any_of(std::span(layout.mStreets).first(older), [&](const Street& road) {
                return std::ranges::find(street.mCentreLine, road.mCentreLine.back()) !=
                       street.mCentreLine.end();
            });
        if (atAnEnd) {
            ++links;
            EXPECT_FALSE(street.mIsMainStreet);
            EXPECT_EQ(street.mCentreLine.size(), 2U);
            EXPECT_EQ(street.mHalfWidthGu, CityGrammar::Detail::MetresToGu(3.0));
        }
    }
    EXPECT_GT(links, 0U);
}

TEST(GrowLaterPhase, AStreetStraightFromOneOlderRoadToTheNextEndsWhereTheLandDoes) {
    // Two roads leave through one straight side, so the border street between them is a single
    // segment. Before, its ends and the corners of the land beside it moved off the roads in
    // different ways, and lay centimetres apart.
    Layout layout =
        SquareWithRoadsTo({{400.0, 150.0}, {-150.0, 400.0}, {-400.0, 0.0}, {400.0, -170.0}});
    GrowWithoutMistakes(layout, 300);
}

TEST(GrowLaterPhase, TheDistrictsLeaveNoStripAlongTheOldEdgeWithOneKindOrSeveral) {
    const Grown tenements = Grow("grown_town", 900, {.mDistrictKind = "tenements"});
    ASSERT_TRUE(tenements.mChoice.has_value()) << tenements.mChoice.error().mMessage;
    EXPECT_EQ(NewKindsOf(tenements), std::set<std::string>{"tenements"});
    EXPECT_EQ(CoverMistake(tenements.mAfter.mDistricts), "");
    for (std::size_t i = 0; i < kCases.size(); ++i) {
        SCOPED_TRACE(NameOf(kCases[i]));
        const Grown& grown = GrownCase(i);
        ASSERT_TRUE(grown.mChoice.has_value()) << grown.mChoice.error().mMessage;
        EXPECT_GT(NewKindsOf(grown).size(), 1U);
        EXPECT_EQ(CoverMistake(grown.mAfter.mDistricts), "");
    }
}

TEST(GrowLaterPhase, TheCoverCheckFindsAStripLeftOutAlongTheOldEdge) {
    const Grown& grown = GrownCase(0);
    ASSERT_TRUE(grown.mChoice.has_value()) << grown.mChoice.error().mMessage;
    Rings old;
    for (const District& district : grown.mBefore.mDistricts) {
        old.insert(old.end(), district.mOutline.begin(), district.mOutline.end());
    }
    const std::optional<Rings> oldGrown = CityGrammar::Detail::OffsetRings(
        old, CityGrammar::Detail::MetresToGu(8.0), CityGrammar::Detail::OffsetJoin::Mitre);
    ASSERT_TRUE(oldGrown.has_value());
    std::vector<District> stripped = grown.mBefore.mDistricts;
    for (std::size_t d = grown.mBefore.mDistricts.size(); d < grown.mAfter.mDistricts.size(); ++d) {
        const std::optional<std::vector<Rings>> rest = BooleanAreas(
            BooleanOperation::Difference, grown.mAfter.mDistricts[d].mOutline, *oldGrown);
        ASSERT_TRUE(rest.has_value());
        for (const Rings& part : *rest) {
            stripped.push_back(District{.mOutline = part});
        }
    }
    EXPECT_NE(CoverMistake(stripped), "");
}

TEST(GrowLaterPhase, TheWidthOfTenementsChangesNoDistrictStreetOrBlock) {
    const Grown narrow = Grow("grown_town", 900, {.mTenementWidthM = 12.0});
    const Grown wide = Grow("grown_town", 900, {.mTenementWidthM = 30.0});
    ASSERT_TRUE(narrow.mChoice.has_value()) << narrow.mChoice.error().mMessage;
    ASSERT_TRUE(wide.mChoice.has_value()) << wide.mChoice.error().mMessage;
    EXPECT_TRUE(narrow.mAfter.mDistricts == wide.mAfter.mDistricts);
    EXPECT_TRUE(narrow.mAfter.mStreets == wide.mAfter.mStreets);
    EXPECT_TRUE(narrow.mAfter.mBlocks == wide.mAfter.mBlocks);
}

TEST(GrowLaterPhase, OneThreadAndSeveralGrowTheSameLayout) {
    CityGrammar::ThreadPool pool(4);
    CityGrammar::Testing::ShuffledExecutor shuffled;
    for (const std::int64_t mainBuildings : {std::int64_t{900}, std::int64_t{140}}) {
        SCOPED_TRACE(mainBuildings);
        const Grown one = Grow("planned_town", mainBuildings);
        const Grown several = Grow("planned_town", mainBuildings, {.mExecutor = &pool});
        const Grown inAnyOrder = Grow("planned_town", mainBuildings, {.mExecutor = &shuffled});
        ASSERT_TRUE(one.mChoice.has_value()) << one.mChoice.error().mMessage;
        EXPECT_TRUE(one.mAfter == several.mAfter);
        EXPECT_TRUE(one.mAfter == inAnyOrder.mAfter);
    }
}

namespace {

// Grows a Phase of 900 onto the grown town with the built-in Rule Files, `from` replaced by `to`
// in them, and checks that GrowLaterPhase returns ErrorCode::OutOfRange, with a message that says
// `says`, and leaves the Layout as it was.
// The built-in Rule Files, `from` replaced by `to` in them; a failure of the test when no text
// holds `from`.
std::vector<RuleFile> Replaced(std::string_view from, std::string_view to) {
    std::vector<std::string> texts = Texts();
    bool changed = false;
    for (std::string& text : texts) {
        const std::size_t at = text.find(from);
        if (at != std::string::npos) {
            text.replace(at, from.size(), to);
            changed = true;
        }
    }
    EXPECT_TRUE(changed);
    return Read(texts);
}

// Grows a first Phase of the Gründerzeit of 900 with the built-in Rule Files, `from` replaced by
// `to` in them, and checks that GrowFirstPhaseAsLater returns ErrorCode::OutOfRange, with a message
// that says `says`, and leaves the Layout, which holds nothing but its Centre, as it was.
void ExpectFirstPhaseOutOfRange(std::string_view from, std::string_view to, std::string_view says) {
    const std::vector<RuleFile> files = Replaced(from, to);
    const SettlementSettings settings{
        .mSeed = kSeed,
        .mPhases = {PhaseSettings{.mEra = std::string(kGruenderzeit), .mMainBuildings = 900}}};
    const Result<std::vector<ResolvedPhase>> phases = ResolvePhases(settings, files);
    ASSERT_TRUE(phases.has_value()) << phases.error().mMessage;
    const Layout before{.mCentre = ToGrid(PointM{.mEastM = 120.0, .mNorthM = -40.0})};
    Layout layout = before;
    const Result<LaterPhaseChoice> choice = GrowFirstPhaseAsLater(
        layout, phases->front(), files, settings, &EstimatePhaseMainBuildings);
    ASSERT_FALSE(choice.has_value());
    EXPECT_EQ(choice.error().mCode, CityGrammar::ErrorCode::OutOfRange);
    EXPECT_NE(choice.error().mMessage.find(says), std::string::npos) << choice.error().mMessage;
    EXPECT_TRUE(layout == before);
}

void ExpectOutOfRange(std::string_view from, std::string_view to, std::string_view says) {
    const std::vector<RuleFile> files = Replaced(from, to);
    const SettlementSettings settings = SettingsOf("grown_town", 900);
    const Result<std::vector<ResolvedPhase>> phases = ResolvePhases(settings, files);
    ASSERT_TRUE(phases.has_value()) << phases.error().mMessage;
    const Layout& before = FirstPhase("grown_town");
    ASSERT_FALSE(before.mPhases.empty());
    Layout layout = before;
    const Result<LaterPhaseChoice> choice =
        GrowLaterPhase(layout, phases->back(), files, settings, &EstimatePhaseMainBuildings);
    ASSERT_FALSE(choice.has_value());
    EXPECT_EQ(choice.error().mCode, CityGrammar::ErrorCode::OutOfRange);
    EXPECT_NE(choice.error().mMessage.find(says), std::string::npos) << choice.error().mMessage;
    EXPECT_TRUE(layout == before);
}

} // namespace

TEST(GrowLaterPhase, ADistrictKindWithoutAMainStreetIsOutOfRangeAndLeavesTheLayoutAsItWas) {
    ExpectOutOfRange("main_street = 24, block_length = \"tenement_block\"",
                     "block_length = \"tenement_block\"", "lack main_street");
    ExpectFirstPhaseOutOfRange("main_street = 24, block_length = \"tenement_block\"",
                               "block_length = \"tenement_block\"", "lack main_street");
}

TEST(GrowLaterPhase, AnotherStreetTechniqueIsOutOfRangeAndLeavesTheLayoutAsItWas) {
    ExpectOutOfRange("technique = \"grids_between_main_streets\", main_street = 24, "
                     "block_length = \"tenement_block\"",
                     "technique = \"ribbons\", main_street = 24, "
                     "block_length = \"tenement_block\"",
                     "lays out its streets as ribbons, but a Phase after the first builds only "
                     "grids_between_main_streets, cut_in_two and plain_rows");
}

TEST(GrowLaterPhase, ADistrictKindWithoutACountIsOutOfRangeAndLeavesTheLayoutAsItWas) {
    ExpectOutOfRange("main_buildings_per_100_m = 4.3\n", "",
                     "doesn't say how many Main Buildings fit");
    ExpectFirstPhaseOutOfRange("main_buildings_per_100_m = 4.3\n", "",
                               "doesn't say how many Main Buildings fit");
}

TEST(GrowLaterPhase, GrowsAPhaseOfTheVillageEdgeAloneWithItsOutlineAndOneWithApartmentsWithBlocks) {
    const std::vector<RuleFile> files = Read(Texts());
    SettlementSettings settings = SettingsOf("grown_town", std::nullopt);
    settings.mPhases.push_back(PhaseSettings{
        .mEra = "Contemporary", .mMainBuildings = 250, .mDistrictKind = "village_edge"});
    const Result<std::vector<ResolvedPhase>> phases = ResolvePhases(settings, files);
    ASSERT_TRUE(phases.has_value()) << phases.error().mMessage;
    const Layout& before = FirstPhase("grown_town");
    ASSERT_FALSE(before.mPhases.empty());
    const auto grow = [&](const ResolvedPhase& phase) {
        Layout layout = before;
        return GrowLaterPhase(layout, phase, files, settings, &EstimatePhaseMainBuildings);
    };
    const Result<LaterPhaseChoice> alone = grow(phases->back());
    ASSERT_TRUE(alone.has_value()) << alone.error().mMessage;
    EXPECT_EQ(alone->mOutlineValues.mBorderWidthM,
              CityGrammar::Detail::kPlainRowsOutline.mBorderWidthM);
    EXPECT_EQ(alone->mOutlineValues.mLeastDepthM,
              CityGrammar::Detail::kPlainRowsOutline.mLeastDepthM);
    EXPECT_EQ(alone->mOutlineValues.mLargestDepthM,
              CityGrammar::Detail::kPlainRowsOutline.mLargestDepthM);
    // Half of it apartments, half the village edge.
    ResolvedPhase mixed = phases->back();
    const RuleFile& file = files[mixed.mRuleFile];
    const CityGrammar::Detail::DistrictKind* apartments =
        CityGrammar::Detail::DistrictKindNamed(file, "apartments");
    ASSERT_NE(apartments, nullptr);
    mixed.mShares[CityGrammar::Detail::DistrictKindIndex(file, *apartments)] = 0.5;
    mixed.mShares[mixed.mDistrictKind] = 0.5;
    const Result<LaterPhaseChoice> withApartments = grow(mixed);
    ASSERT_TRUE(withApartments.has_value()) << withApartments.error().mMessage;
    EXPECT_EQ(withApartments->mOutlineValues.mBorderWidthM,
              CityGrammar::Detail::kBlockOutline.mBorderWidthM);
    EXPECT_EQ(withApartments->mOutlineValues.mLeastDepthM,
              CityGrammar::Detail::kBlockOutline.mLeastDepthM);
    EXPECT_EQ(withApartments->mOutlineValues.mLargestDepthM,
              CityGrammar::Detail::kBlockOutline.mLargestDepthM);
}

TEST(GrowLaterPhase, APhaseOfTheVillageEdgeWithoutAStreetWidthIsOutOfRangeAndLeavesTheLayout) {
    const std::vector<RuleFile> files =
        Replaced("technique = \"plain_rows\"\nstreet = 8\n", "technique = \"plain_rows\"\n");
    SettlementSettings settings = SettingsOf("grown_town", std::nullopt);
    settings.mPhases.push_back(PhaseSettings{
        .mEra = "Contemporary", .mMainBuildings = 250, .mDistrictKind = "village_edge"});
    const Result<std::vector<ResolvedPhase>> phases = ResolvePhases(settings, files);
    ASSERT_TRUE(phases.has_value()) << phases.error().mMessage;
    const Layout& before = FirstPhase("grown_town");
    ASSERT_FALSE(before.mPhases.empty());
    Layout layout = before;
    const Result<LaterPhaseChoice> choice =
        GrowLaterPhase(layout, phases->back(), files, settings, &EstimatePhaseMainBuildings);
    ASSERT_FALSE(choice.has_value());
    EXPECT_EQ(choice.error().mCode, CityGrammar::ErrorCode::OutOfRange);
    EXPECT_NE(choice.error().mMessage.find(
                  "The street of the streets of the District Kind village_edge gives no number"),
              std::string::npos)
        << choice.error().mMessage;
    EXPECT_TRUE(layout == before);
}
