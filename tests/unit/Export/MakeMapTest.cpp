#include "Export/Map.hpp"
#include "Layout/Layout.hpp"
#include "Plan/DrawLayout.hpp"
#include "Plan/Legend.hpp"
#include "Settlement/SettlementAccess.hpp"
#include "unit/Export/XmlTree.hpp"

#include <CityGrammar/Export.hpp>
#include <CityGrammar/Plan.hpp>
#include <CityGrammar/Result.hpp>
#include <CityGrammar/RuleFiles.hpp>
#include <CityGrammar/Settlement.hpp>
#include <CityGrammar/SettlementSettings.hpp>

#include <gtest/gtest.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <format>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

// MakeMap: the Map of a Settlement, as a host gets it.

using CityGrammar::BuiltInRuleFile;
using CityGrammar::BuiltInRuleFiles;
using CityGrammar::ErrorCode;
using CityGrammar::MakeMap;
using CityGrammar::MakeSettlement;
using CityGrammar::MapOptions;
using CityGrammar::OriginValue;
using CityGrammar::OriginValuesOf;
using CityGrammar::Paper;
using CityGrammar::PhaseSettings;
using CityGrammar::Plan;
using CityGrammar::PlanStyle;
using CityGrammar::Rank;
using CityGrammar::Result;
using CityGrammar::Settlement;
using CityGrammar::SettlementSettings;
using CityGrammar::Detail::DrawLayout;
using CityGrammar::Detail::EncodeMap;
using CityGrammar::Detail::kPapers;
using CityGrammar::Detail::LayoutOf;
using CityGrammar::Detail::LegendLine;
using CityGrammar::Detail::LegendOf;
using CityGrammar::Detail::MapContent;
using CityGrammar::Detail::MapScaleOf;
using CityGrammar::Detail::PaperName;
using XmlTree::Element;

namespace {

constexpr std::array<PlanStyle, 3> kStyles = {PlanStyle::Coloured, PlanStyle::BlackPlan,
                                              PlanStyle::ByEra};

std::vector<std::string_view> BuiltInTexts() {
    std::vector<std::string_view> texts;
    for (const BuiltInRuleFile& file : BuiltInRuleFiles()) {
        texts.push_back(file.mText);
    }
    return texts;
}

// The Settlement of `settings`, made with the built-in Rule Files on the calling thread.
Result<Settlement> Make(const SettlementSettings& settings) {
    return MakeSettlement(settings, BuiltInTexts(), nullptr, nullptr);
}

// The settings of example 1 of tests/examples/: a village of 20 round a green.
SettlementSettings Example1(bool borough = false) {
    return {.mSeed = 1,
            .mBorough = borough,
            .mPhases = {PhaseSettings{
                .mEra = "Pre-industrial", .mMainBuildings = 20, .mDistrictKind = "green_village"}}};
}

// A grown town of 80 Main Buildings that ends with `rank`.
SettlementSettings TownOf(Rank rank) {
    return {.mSeed = 1,
            .mPhases = {PhaseSettings{.mEra = "Pre-industrial",
                                      .mMainBuildings = 80,
                                      .mDistrictKind = "grown_town",
                                      .mRank = rank}}};
}

// Reads the Map's bytes as XML into `root`, failing when it isn't well-formed.
void ReadMap(const std::vector<std::uint8_t>& bytes, Element& root) {
    std::variant<Element, std::string> read =
        XmlTree::Read(std::string_view(reinterpret_cast<const char*>(bytes.data()), bytes.size()));
    ASSERT_TRUE(std::holds_alternative<Element>(read)) << std::get<std::string>(read);
    root = std::move(std::get<Element>(read));
}

// The texts of the sheet, one for each line, each followed by a space, so that a text that goes
// on in the next line at a space reads as it was.
std::string JoinedTexts(const Element& root) {
    std::string joined;
    for (const Element* text : root.All("text")) {
        joined += text->mText;
        joined += ' ';
    }
    return joined;
}

// The title on the sheet: its bold lines, joined.
std::string SheetTitle(const Element& root) {
    std::string title;
    for (const Element* line : root.All("text")) {
        if (line->Attribute("font-weight") == "bold") {
            title += title.empty() ? "" : " ";
            title += line->mText;
        }
    }
    return title;
}

// The title of the page and that on the sheet of the Map of `settings` with `options`.
void ExpectTitle(const SettlementSettings& settings, const MapOptions& options,
                 std::string_view title) {
    const Result<Settlement> settlement = Make(settings);
    ASSERT_TRUE(settlement) << settlement.error().mMessage;
    const Result<std::vector<std::uint8_t>> map = MakeMap(*settlement, options);
    ASSERT_TRUE(map) << map.error().mMessage;
    Element root;
    ASSERT_NO_FATAL_FAILURE(ReadMap(*map, root));
    const std::vector<const Element*> titles = root.All("title");
    ASSERT_EQ(titles.size(), 1U);
    EXPECT_EQ(titles.front()->mText, title);
    EXPECT_EQ(SheetTitle(root), title);
}

} // namespace

TEST(MakeMap, ShowsExample1InEveryStyleOnEveryPaperThatFits) {
    const Result<Settlement> settlement = Make(Example1());
    ASSERT_TRUE(settlement) << settlement.error().mMessage;
    const std::int64_t mainBuildings = settlement->Phases().front().mMainBuildingsMade;
    ASSERT_GT(mainBuildings, 0);
    ASSERT_LT(mainBuildings, 1000);
    const std::vector<OriginValue> originValues = OriginValuesOf(*settlement);
    std::size_t checked = 0;
    for (const PlanStyle style : kStyles) {
        const Plan plan =
            DrawLayout(LayoutOf(*settlement), nullptr, {.mStyle = style, .mScaleBar = false});
        const std::vector<LegendLine> legend = LegendOf(LayoutOf(*settlement), style);
        ASSERT_FALSE(legend.empty());
        for (const Paper paper : kPapers) {
            SCOPED_TRACE(
                std::format("style {}, paper {}", static_cast<int>(style), PaperName(paper)));
            const MapOptions options{.mStyle = style, .mTitle = "Example 1", .mPaper = paper};
            const Result<std::vector<std::uint8_t>> map = MakeMap(*settlement, options);
            if (!MapScaleOf(plan.mArea, paper)) {
                ASSERT_FALSE(map);
                EXPECT_EQ(map.error().mCode, ErrorCode::OutOfRange);
                EXPECT_NE(map.error().mMessage.find(PaperName(paper)), std::string::npos);
                continue;
            }
            ASSERT_TRUE(map) << map.error().mMessage;
            Element root;
            ASSERT_NO_FATAL_FAILURE(ReadMap(*map, root));
            EXPECT_EQ(root.All("title").front()->mText, "Example 1");
            EXPECT_EQ(SheetTitle(root), "Example 1");
            const std::string texts = JoinedTexts(root);
            EXPECT_NE(texts.find(std::format(" {} Main Buildings ", mainBuildings)),
                      std::string::npos)
                << texts;
            for (const LegendLine& line : legend) {
                EXPECT_NE(texts.find(" " + line.mName + " "), std::string::npos) << line.mName;
            }
            for (const OriginValue& value : originValues) {
                EXPECT_NE(texts.find(value.mName + ": " + value.mValue + " "), std::string::npos)
                    << value.mName;
            }
            // It is the Map that EncodeMap lays out of the Plan without a scale bar.
            const Result<std::vector<std::uint8_t>> encoded = EncodeMap(
                plan, MapContent{.mTitle = "Example 1",
                                 .mMainBuildingCount = static_cast<std::uint64_t>(mainBuildings),
                                 .mLegend = legend,
                                 .mOriginValues = originValues,
                                 .mPaper = paper});
            ASSERT_TRUE(encoded) << encoded.error().mMessage;
            EXPECT_EQ(*map, *encoded);
            for (const Element* group : root.All("g")) {
                EXPECT_NE(group->Attribute("id"), "scale-bar");
            }
            ++checked;
        }
    }
    // A village of 20 fits on every paper.
    EXPECT_EQ(checked, kStyles.size() * kPapers.size());
}

TEST(MakeMap, TakesTheKindOfPlaceAsTheTitleWhenItHasNone) {
    ASSERT_NO_FATAL_FAILURE(ExpectTitle(Example1(), {}, "Village"));
    ASSERT_NO_FATAL_FAILURE(ExpectTitle(TownOf(Rank::Village), {}, "Village"));
    ASSERT_NO_FATAL_FAILURE(ExpectTitle(TownOf(Rank::SmallTown), {}, "Small town"));
    ASSERT_NO_FATAL_FAILURE(ExpectTitle(TownOf(Rank::MiddleSizedTown), {}, "Town"));
    ASSERT_NO_FATAL_FAILURE(ExpectTitle(TownOf(Rank::BigCity), {}, "Big city"));
    ASSERT_NO_FATAL_FAILURE(ExpectTitle(Example1(true), {}, "Borough"));
    SettlementSettings borough = TownOf(Rank::BigCity);
    borough.mBorough = true;
    ASSERT_NO_FATAL_FAILURE(ExpectTitle(borough, {}, "Borough"));
    // A title that was given wins.
    ASSERT_NO_FATAL_FAILURE(ExpectTitle(Example1(true), {.mTitle = "Lindenau"}, "Lindenau"));
}

TEST(MakeMap, KeepsATitleWithMarkupCharactersAsItWasTyped) {
    const std::string title = R"(Ober<dorf> & "Mühle")";
    ASSERT_NO_FATAL_FAILURE(ExpectTitle(Example1(), {.mTitle = title}, title));
    const Result<Settlement> settlement = Make(Example1());
    ASSERT_TRUE(settlement) << settlement.error().mMessage;
    const Result<std::vector<std::uint8_t>> map = MakeMap(*settlement, {.mTitle = title});
    ASSERT_TRUE(map) << map.error().mMessage;
    Element root;
    ASSERT_NO_FATAL_FAILURE(ReadMap(*map, root));
    EXPECT_TRUE(root.All("dorf").empty());
}

TEST(MakeMap, ReturnsTheErrorsOfEncodeMapAndRefusesOptionsThatAreNoneOfTheirValues) {
    const Result<Settlement> settlement = Make(Example1());
    ASSERT_TRUE(settlement) << settlement.error().mMessage;

    const Result<std::vector<std::uint8_t>> badTitle =
        MakeMap(*settlement, {.mTitle = "Linden\xC3\x28u"});
    ASSERT_FALSE(badTitle);
    EXPECT_EQ(badTitle.error().mCode, ErrorCode::OutOfRange);
    EXPECT_EQ(badTitle.error().mMessage, "The title of the Map isn't valid UTF-8");

    const Result<std::vector<std::uint8_t>> badStyle =
        MakeMap(*settlement, {.mStyle = static_cast<PlanStyle>(7)});
    ASSERT_FALSE(badStyle);
    EXPECT_EQ(badStyle.error().mCode, ErrorCode::OutOfRange);
    EXPECT_EQ(badStyle.error().mKeyPath, "style");

    const Result<std::vector<std::uint8_t>> badPaper =
        MakeMap(*settlement, {.mPaper = static_cast<Paper>(9)});
    ASSERT_FALSE(badPaper);
    EXPECT_EQ(badPaper.error().mCode, ErrorCode::OutOfRange);
    EXPECT_EQ(badPaper.error().mKeyPath, "paper");
}

TEST(MakeMap, IsThePaperA3AndTheColouredStyleWithoutOptions) {
    const Result<Settlement> settlement = Make(Example1());
    ASSERT_TRUE(settlement) << settlement.error().mMessage;
    const Result<std::vector<std::uint8_t>> plain = MakeMap(*settlement, {});
    const Result<std::vector<std::uint8_t>> asked = MakeMap(
        *settlement, {.mStyle = PlanStyle::Coloured, .mTitle = "Village", .mPaper = Paper::A3});
    ASSERT_TRUE(plain) << plain.error().mMessage;
    ASSERT_TRUE(asked) << asked.error().mMessage;
    EXPECT_EQ(*plain, *asked);
}
