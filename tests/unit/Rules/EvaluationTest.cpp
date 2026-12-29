#include "Rules/Evaluation.hpp"

#include "RuleFileChecks.hpp"
#include "Rules/Notation.hpp"
#include "Rules/RuleFile.hpp"

#include <CityGrammar/Result.hpp>

#include <gtest/gtest.h>

#include <cstddef>
#include <cstdint>
#include <format>
#include <optional>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

using CityGrammar::Result;
using CityGrammar::Detail::BelongsShares;
using CityGrammar::Detail::Calculation;
using CityGrammar::Detail::ChoicePer;
using CityGrammar::Detail::Condition;
using CityGrammar::Detail::DistrictKind;
using CityGrammar::Detail::Evaluator;
using CityGrammar::Detail::FactValue;
using CityGrammar::Detail::FactValues;
using CityGrammar::Detail::KeyOfPart;
using CityGrammar::Detail::KeyOfRepeatedPart;
using CityGrammar::Detail::NumberOrWord;
using CityGrammar::Detail::PickBelongs;
using CityGrammar::Detail::PickShare;
using CityGrammar::Detail::Place;
using CityGrammar::Detail::ReadRuleFile;
using CityGrammar::Detail::RuleDefinition;
using CityGrammar::Detail::RuleFile;
using CityGrammar::Detail::Shares;
using CityGrammar::Detail::SliderDefinition;
using RuleFileChecks::FindRule;
using RuleFileChecks::ReadTestRules;

namespace {

constexpr std::uint64_t kSeed = 42;

// A small Rule File whose `storeys_at_most` and rule `Test` the tests below fill in.
constexpr std::string_view kFile = R"(format = 1
era = "Test"

[sliders]
share = { value = 20, min = 0, max = 30, step = 5, unit = "%", label = "Share" }
width = { value = 10, min = 0, max = 20, step = 1, unit = "m", label = "Width" }

[town.choices]
form = { per = "district", from = "50%: square | rest: line" }
height = { per = "lot", from = [{ when = "street.main", do = "50%: 1 | rest: 2" }] }
colour = { per = "building", from = "50%: brick | rest: ochre" }

[town.placement]
storeys_at_most = AT_MOST
Lot = "Front"
Test = TEST
)";

// `text` with each `from` replaced by `to`.
std::string Replace(std::string_view text, std::string_view from, std::string_view to) {
    std::string changed(text);
    const std::size_t at = changed.find(from);
    EXPECT_NE(at, std::string::npos) << from;
    if (at != std::string::npos) {
        changed.replace(at, from.size(), to);
    }
    return changed;
}

std::optional<RuleFile> Read(const std::string& text) {
    const Result<RuleFile> read = ReadRuleFile(text);
    if (!read.has_value()) {
        ADD_FAILURE() << read.error().mMessage << " at " << read.error().mLine << ":"
                      << read.error().mColumn << ", " << read.error().mKeyPath;
        return std::nullopt;
    }
    return *read;
}

// kFile with `storeys_at_most` and the rule `Test` as TOML values.
std::optional<RuleFile> ReadSmall(std::string_view atMost, std::string_view test = "\"Green\"") {
    return Read(Replace(Replace(kFile, "AT_MOST", atMost), "TEST", test));
}

// The facts of Placement at an ordinary place.
FactValues PlacementFacts() {
    FactValues facts;
    facts.Set("rank", std::string("big_city"));
    facts.Set("region", std::string("north"));
    facts.Set("centre.distance", 300.0);
    facts.Set("phase.main_buildings", 400.0);
    facts.Set("street.main", true);
    facts.Set("street.width", 18.0);
    facts.Set("block.area", 6000.0);
    facts.Set("block.depth", 60.0);
    facts.Set("lot.width", 16.0);
    facts.Set("lot.depth", 30.0);
    facts.Set("lot.area", 480.0);
    facts.Set("side.number", 2.0);
    facts.Set("lot.corner", false);
    facts.Set("block.park", false);
    facts.Set("street.park", false);
    facts.Set("lot.amenity", std::string("none"));
    return facts;
}

// What `storeys_at_most = "<text>"` gives.
std::optional<double> Calculate(std::string_view text) {
    const std::optional<RuleFile> file = ReadSmall("\"" + std::string(text) + "\"");
    if (!file.has_value()) {
        return std::nullopt;
    }
    Evaluator evaluator(*file, 0, kSeed);
    return evaluator.Calculate(file->mDistrictKinds[0].mStoreysAtMost[0].mDo.mValue,
                               PlacementFacts(), Place{});
}

// The rule `Test` of kFile, which a caller checks for before it reads it.
const RuleDefinition* TestRule(const RuleFile& file) {
    return FindRule(file.mDistrictKinds[0].mPlacementRules, "Test");
}

// What the condition `text` gives, as the `when` of the rule Test.
std::optional<bool> Holds(std::string_view text, const FactValues& facts = PlacementFacts()) {
    const std::optional<RuleFile> file =
        ReadSmall("2", "[{ when = \"" + std::string(text) + "\", do = \"Green\" }]");
    if (!file.has_value()) {
        return std::nullopt;
    }
    const RuleDefinition* test = TestRule(*file);
    EXPECT_NE(test, nullptr);
    if (test == nullptr || test->mCases.empty() || !test->mCases[0].mWhen.has_value()) {
        ADD_FAILURE() << "no `when` in the rule Test";
        return std::nullopt;
    }
    Evaluator evaluator(*file, 0, kSeed);
    return evaluator.Holds(test->mCases[0].mWhen->mValue, facts, Place{});
}

// The index of the Slider called `name`.
std::size_t SliderIndex(const RuleFile& file, std::string_view name) {
    for (std::size_t i = 0; i < file.mSliders.size(); ++i) {
        if (file.mSliders[i].mName == name) {
            return i;
        }
    }
    ADD_FAILURE() << "no Slider " << name;
    return 0;
}

// The index of the Choice called `name` in `kind`.
std::size_t ChoiceIndex(const DistrictKind& kind, std::string_view name) {
    for (std::size_t i = 0; i < kind.mChoices.size(); ++i) {
        if (kind.mChoices[i].mName == name) {
            return i;
        }
    }
    ADD_FAILURE() << "no Choice " << name;
    return 0;
}

NumberOrWord Word(const char* word) {
    return std::string(word);
}

} // namespace

TEST(Evaluation, GetsTheValueOfAFactByItsName) {
    FactValues facts;
    facts.Set("building.roof", std::string("gabled"));
    facts.Set("building.base_height", 0.6);
    EXPECT_EQ(facts.Get("building.roof"), FactValue(std::string("gabled")));
    EXPECT_EQ(facts.Get("building.base_height"), FactValue(0.6));
}

TEST(Evaluation, CalculatesNumbersSlidersAndFacts) {
    EXPECT_EQ(Calculate("2.5"), 2.5);
    EXPECT_EQ(Calculate("width"), 10.0);
    EXPECT_EQ(Calculate("street.width"), 18.0);
}

TEST(Evaluation, CalculatesSumsAndProductsFromLeftToRight) {
    EXPECT_EQ(Calculate("street.width + 2"), 20.0);
    EXPECT_EQ(Calculate("street.width - 2 - 6"), 10.0);
    EXPECT_EQ(Calculate("street.width * 2"), 36.0);
    EXPECT_EQ(Calculate("street.width / 3 / 2"), 3.0);
    EXPECT_EQ(Calculate("1 + street.width / 3 * 2"), 13.0);
    EXPECT_EQ(Calculate("(1 + 2) * 3"), 9.0);
}

TEST(Evaluation, CalculatesMinAndMax) {
    EXPECT_EQ(Calculate("min(20, lot.depth - 23)"), 7.0);
    EXPECT_EQ(Calculate("min(2, lot.depth)"), 2.0);
    EXPECT_EQ(Calculate("max(20, lot.depth - 23)"), 20.0);
    EXPECT_EQ(Calculate("max(lot.depth, 2)"), 30.0);
}

TEST(Evaluation, ADivisionByZeroGivesNoValue) {
    EXPECT_EQ(Calculate("street.width / (width - 10)"), std::nullopt);
    EXPECT_EQ(Calculate("1 + street.width / 0"), std::nullopt);
    EXPECT_EQ(Calculate("min(1, 1 / 0)"), std::nullopt);
    EXPECT_EQ(Calculate("0 / 0"), std::nullopt);
}

// The notation has no exponents, so the Slider `width` is moved beyond what a person can set.
TEST(Evaluation, AResultThatIsNotFiniteGivesNoValue) {
    const auto calculate = [](std::string_view text, double width) -> std::optional<double> {
        std::optional<RuleFile> file = ReadSmall("\"" + std::string(text) + "\"");
        if (!file.has_value()) {
            return 0.0;
        }
        file->mSliders[SliderIndex(*file, "width")].mValue = width;
        return Evaluator(*file, 0, kSeed)
            .Calculate(file->mDistrictKinds[0].mStoreysAtMost[0].mDo.mValue, PlacementFacts(),
                       Place{});
    };
    EXPECT_EQ(calculate("width * width", 1.0e200), std::nullopt);
    EXPECT_EQ(calculate("width + width", 1.0e308), std::nullopt);
    EXPECT_EQ(calculate("width - 2 * width", 1.0e308), std::nullopt);
    EXPECT_EQ(calculate("width / 0.5", 1.0e308), std::nullopt);
    // Once infinite, a calculation stays without a value, even where it would come back.
    EXPECT_EQ(calculate("width * width / width", 1.0e200), std::nullopt);
    EXPECT_EQ(calculate("min(width * width, 1)", 1.0e200), std::nullopt);
    EXPECT_EQ(calculate("width * width", 1.0e100), 1.0e200);
}

TEST(Evaluation, MovingASliderChangesOnlyItsNumber) {
    std::optional<RuleFile> file = ReadSmall("\"width * 2\"");
    ASSERT_TRUE(file.has_value());
    const Calculation& calculation = file->mDistrictKinds[0].mStoreysAtMost[0].mDo.mValue;
    EXPECT_EQ(Evaluator(*file, 0, kSeed).Calculate(calculation, PlacementFacts(), Place{}), 20.0);
    file->mSliders[SliderIndex(*file, "width")].mValue = 12.5;
    EXPECT_EQ(Evaluator(*file, 0, kSeed).Calculate(calculation, PlacementFacts(), Place{}), 25.0);
}

TEST(Evaluation, AsksYesOrNoFacts) {
    EXPECT_EQ(Holds("street.main"), true);
    EXPECT_EQ(Holds("lot.corner"), false);
}

TEST(Evaluation, ComparesNumbers) {
    EXPECT_EQ(Holds("street.width is 18"), true);
    EXPECT_EQ(Holds("street.width is 18.5"), false);
    EXPECT_EQ(Holds("lot.depth < 30"), false);
    EXPECT_EQ(Holds("lot.depth < 30.5"), true);
    EXPECT_EQ(Holds("lot.depth <= 30"), true);
    EXPECT_EQ(Holds("lot.depth <= 29"), false);
    EXPECT_EQ(Holds("lot.depth > 30"), false);
    EXPECT_EQ(Holds("lot.depth > 29.5"), true);
    EXPECT_EQ(Holds("lot.depth >= 30"), true);
    EXPECT_EQ(Holds("lot.depth >= 31"), false);
    EXPECT_EQ(Holds("lot.depth - 23 > width / 2"), true);
}

TEST(Evaluation, AsksWordsOfFactsAndChoices) {
    EXPECT_EQ(Holds("rank is big_city"), true);
    EXPECT_EQ(Holds("rank is village"), false);
    const std::optional<bool> square = Holds("form is square");
    const std::optional<bool> line = Holds("form is line");
    ASSERT_TRUE(square.has_value() && line.has_value());
    EXPECT_NE(*square, *line);
}

TEST(Evaluation, NegatesJoinsAndBrackets) {
    EXPECT_EQ(Holds("not lot.corner"), true);
    EXPECT_EQ(Holds("not not lot.corner"), false);
    EXPECT_EQ(Holds("not not not lot.corner"), true);
    EXPECT_EQ(Holds("street.main and lot.corner"), false);
    EXPECT_EQ(Holds("street.main and not lot.corner"), true);
    EXPECT_EQ(Holds("lot.corner or street.main"), true);
    EXPECT_EQ(Holds("lot.corner or block.park"), false);
    EXPECT_EQ(Holds("lot.corner or (street.main and rank is big_city)"), true);
    EXPECT_EQ(Holds("not (lot.corner or street.main)"), false);
}

TEST(Evaluation, AConditionWithoutAValueHasNone) {
    EXPECT_EQ(Holds("lot.depth / (width - 10) > 1"), std::nullopt);
    EXPECT_EQ(Holds("not (1 / 0 > 1)"), std::nullopt);
    EXPECT_EQ(Holds("street.main or 1 / 0 > 1"), std::nullopt);
    EXPECT_EQ(Holds("lot.corner and 1 / 0 > 1"), std::nullopt);
}

TEST(Evaluation, AChoiceWithoutAResultGivesNoValue) {
    FactValues facts = PlacementFacts();
    EXPECT_TRUE(Holds("height > 0", facts).has_value());
    facts.Set("street.main", false);
    EXPECT_EQ(Holds("height > 0", facts), std::nullopt);
}

TEST(Evaluation, ADivisionByZeroLetsTheNextCaseWin) {
    const std::optional<RuleFile> file = ReadSmall(
        R"([{ when = "lot.depth / (width - 10) > 1", do = "1" }, { do = "2" }])",
        R"([{ when = "street.width / 0 < 5", do = "Green" }, { when = "street.main", do = "Front" }])");
    ASSERT_TRUE(file.has_value());
    const RuleDefinition* test = TestRule(*file);
    ASSERT_NE(test, nullptr);
    Evaluator evaluator(*file, 0, kSeed);
    EXPECT_EQ(evaluator.FirstCase(file->mDistrictKinds[0].mStoreysAtMost, "storeys_at_most",
                                  PlacementFacts(), Place{}),
              1U);
    EXPECT_EQ(evaluator.FirstCase(test->mCases, "Test", PlacementFacts(), Place{}), 1U);
}

TEST(Evaluation, TheFirstCaseThatAppliesWins) {
    const std::optional<RuleFile> file =
        ReadSmall(R"([{ when = "lot.corner", do = "1" }, { when = "street.main", do = "2" },
                      { do = "3" }])");
    ASSERT_TRUE(file.has_value());
    Evaluator evaluator(*file, 0, kSeed);
    const auto& cases = file->mDistrictKinds[0].mStoreysAtMost;
    EXPECT_EQ(evaluator.FirstCase(cases, "storeys_at_most", PlacementFacts(), Place{}), 1U);
    FactValues side = PlacementFacts();
    side.Set("street.main", false);
    EXPECT_EQ(evaluator.FirstCase(cases, "storeys_at_most", side, Place{}), 2U);
}

TEST(Evaluation, NoCaseMayApply) {
    const std::optional<RuleFile> file =
        ReadSmall("2", R"([{ when = "lot.corner", do = "Green" }, { chance = 0, do = "Front" }])");
    ASSERT_TRUE(file.has_value());
    const RuleDefinition* test = TestRule(*file);
    ASSERT_NE(test, nullptr);
    Evaluator evaluator(*file, 0, kSeed);
    EXPECT_EQ(evaluator.FirstCase(test->mCases, "Test", PlacementFacts(), Place{}), std::nullopt);
}

TEST(Evaluation, ChanceZeroNeverAppliesAndChanceHundredAlwaysDoes) {
    const std::optional<RuleFile> file =
        ReadSmall("2", R"([{ chance = 0, do = "Green" }, { chance = 100, do = "Front" }])");
    ASSERT_TRUE(file.has_value());
    const RuleDefinition* test = TestRule(*file);
    ASSERT_NE(test, nullptr);
    Evaluator evaluator(*file, 0, kSeed);
    const FactValues facts = PlacementFacts();
    for (std::size_t piece = 0; piece < 1000; ++piece) {
        const Place place{.mBlock = piece % 7, .mLot = piece, .mPiece = KeyOfPart(0, piece)};
        EXPECT_EQ(evaluator.FirstCase(test->mCases, "Test", facts, place), 1U);
    }
}

TEST(Evaluation, AChanceAppliesAboutAsOftenAsItSays) {
    const std::optional<RuleFile> file =
        ReadSmall("2", R"([{ chance = "share", do = "Green" }, { do = "Front" }])");
    ASSERT_TRUE(file.has_value());
    const RuleDefinition* test = TestRule(*file);
    ASSERT_NE(test, nullptr);
    Evaluator evaluator(*file, 0, kSeed);
    const FactValues facts = PlacementFacts();
    int applied = 0;
    for (std::size_t lot = 0; lot < 10000; ++lot) {
        const Place place{.mBlock = lot / 100, .mLot = lot % 100};
        applied += evaluator.FirstCase(test->mCases, "Test", facts, place) == 0U ? 1 : 0;
    }
    // The Slider `share` is 20.
    EXPECT_GT(applied, 1800);
    EXPECT_LT(applied, 2200);
}

TEST(Evaluation, GivesAKeptResultOfAChoiceWithoutRollingIt) {
    const std::optional<RuleFile> file = ReadSmall("2");
    ASSERT_TRUE(file.has_value());
    const std::size_t height = ChoiceIndex(file->mDistrictKinds[0], "height");
    const Place place{.mBlock = 3, .mLot = 4};
    // Off a Main Street, no case of `height` applies, so only the kept result gives one.
    FactValues sideStreet = PlacementFacts();
    sideStreet.Set("street.main", false);
    Evaluator evaluator(*file, 0, kSeed);
    evaluator.Keep(height, place, NumberOrWord(2.0));
    EXPECT_EQ(evaluator.ChoiceResult(height, sideStreet, place), NumberOrWord(2.0));
    // It is kept for the Lot, so another piece of it gets it too.
    EXPECT_EQ(
        evaluator.ChoiceResult(height, sideStreet, Place{.mBlock = 3, .mLot = 4, .mPiece = 9}),
        NumberOrWord(2.0));
    // And not for another Lot.
    EXPECT_EQ(evaluator.ChoiceResult(height, sideStreet, Place{.mBlock = 3, .mLot = 5}),
              std::nullopt);
    // A result that is kept already stays.
    evaluator.Keep(height, place, NumberOrWord(1.0));
    EXPECT_EQ(evaluator.ChoiceResult(height, sideStreet, place), NumberOrWord(2.0));
}

// A Choice is kept with the facts of the first place that asks. If the case's `chance`, which
// asks about `height`, were rolled although its `when` fails, `height` would be kept without a
// result, because `street.main` is false there.
TEST(Evaluation, WhenIsAskedBeforeChanceIsRolled) {
    const std::optional<RuleFile> file = ReadSmall(
        "2",
        R"([{ when = "lot.corner", chance = "height * 100", do = "Green" }, { do = "Front" }])");
    ASSERT_TRUE(file.has_value());
    const RuleDefinition* test = TestRule(*file);
    ASSERT_NE(test, nullptr);
    Evaluator evaluator(*file, 0, kSeed);
    FactValues sideStreet = PlacementFacts();
    sideStreet.Set("street.main", false);
    const Place place{.mBlock = 3, .mLot = 4};
    EXPECT_EQ(evaluator.FirstCase(test->mCases, "Test", sideStreet, place), 1U);
    const std::size_t height = ChoiceIndex(file->mDistrictKinds[0], "height");
    EXPECT_TRUE(evaluator.ChoiceResult(height, PlacementFacts(), place).has_value());

    // The other way round: once `when` holds, the chance asks and keeps `height` without a result.
    Evaluator other(*file, 0, kSeed);
    FactValues corner = sideStreet;
    corner.Set("lot.corner", true);
    EXPECT_EQ(other.FirstCase(test->mCases, "Test", corner, place), 1U);
    EXPECT_EQ(other.ChoiceResult(height, PlacementFacts(), place), std::nullopt);
}

TEST(Evaluation, SharesPickByTheRunningSum) {
    Shares shares;
    shares.mParts.resize(3);
    shares.mParts[0].mPercent = 50.0;
    shares.mParts[0].mResult = Word("ochre");
    shares.mParts[1].mPercent = 30.0;
    shares.mParts[1].mResult = Word("grey");
    shares.mParts[2].mPercent = 20.0;
    shares.mParts[2].mResult = Word("brick");
    EXPECT_EQ(PickShare(shares, {}, 0.0), Word("ochre"));
    EXPECT_EQ(PickShare(shares, {}, 49.999), Word("ochre"));
    EXPECT_EQ(PickShare(shares, {}, 50.0), Word("grey"));
    EXPECT_EQ(PickShare(shares, {}, 79.999), Word("grey"));
    EXPECT_EQ(PickShare(shares, {}, 80.0), Word("brick"));
    EXPECT_EQ(PickShare(shares, {}, 99.999), Word("brick"));
}

TEST(Evaluation, SharesTakeSlidersAndRest) {
    std::vector<SliderDefinition> sliders(2);
    sliders[1].mValue = 55.0;
    Shares shares;
    shares.mParts.resize(2);
    shares.mParts[0].mKind = CityGrammar::Detail::ShareKind::Slider;
    shares.mParts[0].mSlider.mIndex = 1;
    shares.mParts[0].mResult = Word("yes");
    shares.mParts[1].mKind = CityGrammar::Detail::ShareKind::Rest;
    shares.mParts[1].mResult = Word("no");
    EXPECT_EQ(PickShare(shares, sliders, 54.999), Word("yes"));
    EXPECT_EQ(PickShare(shares, sliders, 55.0), Word("no"));
    sliders[1].mValue = 100.0;
    EXPECT_EQ(PickShare(shares, sliders, 99.999), Word("yes"));
    sliders[1].mValue = 0.0;
    EXPECT_EQ(PickShare(shares, sliders, 0.0), Word("no"));
}

TEST(Evaluation, WhenRoundingLeavesNoneSharesTakeTheLastAboveZero) {
    Shares shares;
    shares.mParts.resize(4);
    for (std::size_t i = 0; i < 3; ++i) {
        shares.mParts[i].mPercent = 33.3;
        shares.mParts[i].mResult = static_cast<double>(i);
    }
    shares.mParts[3].mPercent = 0.0;
    shares.mParts[3].mResult = 3.0;
    EXPECT_EQ(PickShare(shares, {}, 99.95), NumberOrWord(2.0));
}

TEST(Evaluation, SharesWithoutANameRollForThePieceTheRuleAndTheCase) {
    const std::optional<RuleFile> file = ReadSmall("2");
    ASSERT_TRUE(file.has_value());
    const Evaluator evaluator(*file, 0, kSeed);
    Shares shares;
    shares.mParts.resize(2);
    shares.mParts[0].mPercent = 50.0;
    shares.mParts[0].mResult = 4.0;
    shares.mParts[1].mKind = CityGrammar::Detail::ShareKind::Rest;
    shares.mParts[1].mResult = 5.0;
    int fours = 0;
    int differentRule = 0;
    int differentCase = 0;
    for (std::size_t piece = 0; piece < 1000; ++piece) {
        const Place place{.mBlock = 1, .mLot = 2, .mPiece = KeyOfRepeatedPart(0, 1, piece)};
        const NumberOrWord picked = evaluator.Pick(shares, "storeys", 0, place);
        EXPECT_EQ(evaluator.Pick(shares, "storeys", 0, place), picked);
        fours += picked == NumberOrWord(4.0) ? 1 : 0;
        differentRule += evaluator.Pick(shares, "roof", 0, place) != picked ? 1 : 0;
        differentCase += evaluator.Pick(shares, "storeys", 1, place) != picked ? 1 : 0;
    }
    EXPECT_GT(fours, 430);
    EXPECT_LT(fours, 570);
    EXPECT_GT(differentRule, 430);
    EXPECT_GT(differentCase, 430);
}

TEST(Evaluation, MovingRearShareFrom50To55OnlyTurnsNoIntoYes) {
    std::optional<RuleFile> file = Read(ReadTestRules("gruenderzeit.toml"));
    ASSERT_TRUE(file.has_value());
    std::size_t kind = 0;
    while (kind < file->mDistrictKinds.size() && file->mDistrictKinds[kind].mName != "tenements") {
        ++kind;
    }
    ASSERT_LT(kind, file->mDistrictKinds.size());
    const std::size_t choice = ChoiceIndex(file->mDistrictKinds[kind], "rear_building");
    const std::size_t slider = SliderIndex(*file, "rear_share");
    ASSERT_EQ(file->mSliders[slider].mValue, 50.0);
    RuleFile moved = *file;
    moved.mSliders[slider].mValue = 55.0;
    Evaluator before(*file, kind, kSeed);
    Evaluator after(moved, kind, kSeed);
    const FactValues facts = PlacementFacts();
    int noToYes = 0;
    int yesToNo = 0;
    int yesBefore = 0;
    for (std::size_t lot = 0; lot < 10000; ++lot) {
        const Place place{.mPhase = 1, .mBlock = lot / 100, .mLot = lot % 100};
        const std::optional<NumberOrWord> was = before.ChoiceResult(choice, facts, place);
        const std::optional<NumberOrWord> is = after.ChoiceResult(choice, facts, place);
        ASSERT_TRUE(was.has_value() && is.has_value());
        yesBefore += *was == Word("yes") ? 1 : 0;
        noToYes += *was == Word("no") && *is == Word("yes") ? 1 : 0;
        yesToNo += *was == Word("yes") && *is == Word("no") ? 1 : 0;
    }
    EXPECT_GT(yesBefore, 4700);
    EXPECT_LT(yesBefore, 5300);
    EXPECT_GE(noToYes, 400);
    EXPECT_LE(noToYes, 600);
    EXPECT_EQ(yesToNo, 0);
}

TEST(Evaluation, AnUnusedChoiceChangesNoOtherChoice) {
    const std::string text = Replace(kFile, "AT_MOST", "2");
    const std::optional<RuleFile> file = Read(Replace(text, "TEST", "\"Green\""));
    const std::optional<RuleFile> more =
        Read(Replace(Replace(text, "TEST", "\"Green\""), "[town.choices]\n",
                     "[town.choices]\nunused = { per = \"lot\", from = \"50%: a | rest: b\" }\n"));
    ASSERT_TRUE(file.has_value() && more.has_value());
    ASSERT_EQ(more->mDistrictKinds[0].mChoices[0].mName, "unused");
    Evaluator without(*file, 0, kSeed);
    Evaluator with(*more, 0, kSeed);
    const FactValues facts = PlacementFacts();
    std::size_t compared = 0;
    for (std::size_t element = 0; element < 1000; ++element) {
        const Place place{.mPhase = element % 3,
                          .mDistrict = element % 11,
                          .mBlock = element / 10,
                          .mLot = element % 10,
                          .mBuilding = KeyOfRepeatedPart(KeyOfPart(0, 0), 2, element % 4)};
        // Ask `unused` first, so that it is rolled too.
        EXPECT_TRUE(with.ChoiceResult(0, facts, place).has_value());
        for (std::size_t i = 0; i < file->mDistrictKinds[0].mChoices.size(); ++i) {
            const std::size_t j =
                ChoiceIndex(more->mDistrictKinds[0], file->mDistrictKinds[0].mChoices[i].mName);
            EXPECT_EQ(without.ChoiceResult(i, facts, place), with.ChoiceResult(j, facts, place));
            ++compared;
        }
    }
    EXPECT_EQ(compared, 3000U);
}

TEST(Evaluation, BothPartnersOfAPairGetTheSameChoice) {
    const std::optional<RuleFile> file = Read(ReadTestRules("gruenderzeit.toml"));
    ASSERT_TRUE(file.has_value());
    const std::size_t choice = ChoiceIndex(file->mDistrictKinds[0], "rear_building");
    ASSERT_EQ(file->mDistrictKinds[0].mChoices[choice].mPer, CityGrammar::Detail::ChoicePer::Pair);
    Evaluator evaluator(*file, 0, kSeed);
    const FactValues facts = PlacementFacts();
    int yes = 0;
    for (std::size_t block = 0; block < 200; ++block) {
        const Place left{.mBlock = block, .mLot = 6, .mPartner = 7};
        const Place right{.mBlock = block, .mLot = 7, .mPartner = 6};
        const std::optional<NumberOrWord> result = evaluator.ChoiceResult(choice, facts, left);
        ASSERT_TRUE(result.has_value());
        EXPECT_EQ(evaluator.ChoiceResult(choice, facts, right), result);
        yes += *result == Word("yes") ? 1 : 0;

        // A Lot without a partner rolls for itself, with its own number, so a fresh Evaluator
        // gives Lot 6 alone what it gave the Pair of 6 and 7, and Lot 7 alone may differ.
        Evaluator fresh(*file, 0, kSeed);
        EXPECT_EQ(fresh.ChoiceResult(choice, facts, Place{.mBlock = block, .mLot = 6}), result);
    }
    EXPECT_GT(yes, 60);
    EXPECT_LT(yes, 140);
    int differ = 0;
    for (std::size_t block = 0; block < 200; ++block) {
        const Place alone{.mBlock = block, .mLot = 7};
        const Place paired{.mBlock = block, .mLot = 7, .mPartner = 6};
        differ += evaluator.ChoiceResult(choice, facts, alone) !=
                          evaluator.ChoiceResult(choice, facts, paired)
                      ? 1
                      : 0;
    }
    EXPECT_GT(differ, 60);
}

TEST(Evaluation, EachChoiceIsRolledOncePerElement) {
    const std::optional<RuleFile> file = ReadSmall("2");
    ASSERT_TRUE(file.has_value());
    const DistrictKind& kind = file->mDistrictKinds[0];
    const std::size_t form = ChoiceIndex(kind, "form");
    const std::size_t colour = ChoiceIndex(kind, "colour");
    Evaluator evaluator(*file, 0, kSeed);
    const FactValues facts = PlacementFacts();
    int squares = 0;
    int sameColour = 0;
    int differentBuilding = 0;
    for (std::size_t district = 0; district < 400; ++district) {
        const std::optional<NumberOrWord> result =
            evaluator.ChoiceResult(form, facts, Place{.mDistrict = district});
        // Every Block and Lot of the District gets the same.
        EXPECT_EQ(evaluator.ChoiceResult(form, facts,
                                         Place{.mDistrict = district, .mBlock = 9, .mLot = 3}),
                  result);
        squares += result == Word("square") ? 1 : 0;

        const Place building{
            .mBlock = district, .mLot = 1, .mBuilding = KeyOfRepeatedPart(0, 0, 1)};
        Place inside = building;
        inside.mPiece = KeyOfPart(building.mBuilding, 3);
        const std::optional<NumberOrWord> ofBuilding =
            evaluator.ChoiceResult(colour, facts, building);
        sameColour += evaluator.ChoiceResult(colour, facts, inside) == ofBuilding ? 1 : 0;
        Place next = building;
        next.mBuilding = KeyOfRepeatedPart(0, 0, 2);
        differentBuilding += evaluator.ChoiceResult(colour, facts, next) != ofBuilding ? 1 : 0;
    }
    EXPECT_GT(squares, 150);
    EXPECT_LT(squares, 250);
    EXPECT_EQ(sameColour, 400);
    EXPECT_GT(differentBuilding, 150);
}

// The Phase is a word of a Choice's roll, so it is part of the element the result is kept for: an
// Evaluator that has already answered for an earlier Phase gives what a fresh one gives.
TEST(Evaluation, AChoiceIsKeptForEachPhase) {
    const std::optional<RuleFile> file = ReadSmall("2");
    ASSERT_TRUE(file.has_value());
    const std::size_t form = ChoiceIndex(file->mDistrictKinds[0], "form");
    const FactValues facts = PlacementFacts();
    Evaluator evaluator(*file, 0, kSeed);
    int differ = 0;
    for (std::size_t district = 0; district < 400; ++district) {
        const Place first{.mPhase = 0, .mDistrict = district};
        const Place second{.mPhase = 1, .mDistrict = district};
        const std::optional<NumberOrWord> earlier = evaluator.ChoiceResult(form, facts, first);
        const std::optional<NumberOrWord> later = evaluator.ChoiceResult(form, facts, second);
        EXPECT_EQ(later, Evaluator(*file, 0, kSeed).ChoiceResult(form, facts, second));
        differ += earlier != later ? 1 : 0;
    }
    EXPECT_GT(differ, 150);
}

// Changing any of these values changes every Settlement.
TEST(Evaluation, ChoicePerKeepsItsNumbers) {
    EXPECT_EQ(static_cast<int>(ChoicePer::Building), 0);
    EXPECT_EQ(static_cast<int>(ChoicePer::Lot), 1);
    EXPECT_EQ(static_cast<int>(ChoicePer::Pair), 2);
    EXPECT_EQ(static_cast<int>(ChoicePer::Block), 3);
    EXPECT_EQ(static_cast<int>(ChoicePer::District), 4);
}

// Changing any of these values changes every Settlement.
TEST(Evaluation, PartKeysKeepTheirValues) {
    static_assert(KeyOfPart(0, 1) == 0x6E789E6AA1B965F4ULL);
    static_assert(KeyOfRepeatedPart(0, 1, 2) == 0x236015F966465D29ULL);
    static_assert(KeyOfPart(KeyOfRepeatedPart(0, 1, 2), 4) == 0x4560EDFFE637D8EBULL);
}

// The words of each roll and their order. The expected values were worked out apart from this code.
// Changing any of them changes every Settlement.
TEST(Evaluation, EveryRollKeepsItsWords) {
    // Shares of 1 % each, so that the result is the roll without its fraction.
    std::string percents = "1%: 0";
    for (int i = 1; i < 100; ++i) {
        percents += std::format(" | 1%: {}", i);
    }
    std::string text = "format = 1\nera = \"Test\"\n\n[town.choices]\n";
    for (const std::string_view per : {"building", "lot", "pair", "block", "district"}) {
        text += std::format("of_{0} = {{ per = \"{0}\", from = \"{1}\" }}\n", per, percents);
    }
    text += R"(chanced = { per = "lot", from = [
  { chance = 0, do = "100%: 0" }, { chance = 50, do = "100%: 1" }, { do = "100%: 2" }] }

[town.placement]
Lot = "Front"
Test = [{ chance = 0, do = "Green" }, { chance = 50, do = "Front" }, { do = "Green" }]
)";
    const std::optional<RuleFile> file = Read(text);
    ASSERT_TRUE(file.has_value());
    const DistrictKind& kind = file->mDistrictKinds[0];
    const RuleDefinition* test = TestRule(*file);
    ASSERT_NE(test, nullptr);

    const std::uint64_t building = KeyOfRepeatedPart(0, 1, 2);
    const Place place{.mPhase = 2,
                      .mDistrict = 3,
                      .mBlock = 5,
                      .mLot = 7,
                      .mPartner = 6,
                      .mBuilding = building,
                      .mPiece = KeyOfPart(building, 4)};
    const FactValues facts = PlacementFacts();
    Evaluator evaluator(*file, 0, kSeed);
    const auto roll = [&](std::string_view choice) {
        return evaluator.ChoiceResult(ChoiceIndex(kind, choice), facts, place);
    };
    EXPECT_EQ(roll("of_building"), NumberOrWord(47.0));
    EXPECT_EQ(roll("of_lot"), NumberOrWord(51.0));
    EXPECT_EQ(roll("of_pair"), NumberOrWord(20.0));
    EXPECT_EQ(roll("of_block"), NumberOrWord(41.0));
    EXPECT_EQ(roll("of_district"), NumberOrWord(14.0));
    const Shares& shares = kind.mChoices[ChoiceIndex(kind, "of_lot")].mFrom[0].mDo.mValue;
    EXPECT_EQ(evaluator.Pick(shares, "Test", 1, place), NumberOrWord(67.0));

    // One bit for each of 64 Lots: whether the case 1, with a chance of 50, applies.
    std::uint64_t ofRule = 0;
    std::uint64_t ofChoice = 0;
    const std::size_t chanced = ChoiceIndex(kind, "chanced");
    for (std::size_t lot = 0; lot < 64; ++lot) {
        Place at = place;
        at.mLot = lot;
        const bool rule = evaluator.FirstCase(test->mCases, "Test", facts, at) == 1U;
        const bool choice = evaluator.ChoiceResult(chanced, facts, at) == NumberOrWord(1.0);
        ofRule |= static_cast<std::uint64_t>(rule ? 1 : 0) << lot;
        ofChoice |= static_cast<std::uint64_t>(choice ? 1 : 0) << lot;
    }
    EXPECT_EQ(ofRule, 0x0EAC43E42CD4A6F8ULL);
    EXPECT_EQ(ofChoice, 0x4AFAC7679E08C378ULL);
}

TEST(Evaluation, PartKeysDifferAndTheWholeLotIsZero) {
    EXPECT_NE(KeyOfPart(0, 0), 0U);
    EXPECT_NE(KeyOfPart(0, 0), KeyOfPart(0, 1));
    EXPECT_NE(KeyOfPart(KeyOfPart(0, 0), 1), KeyOfPart(KeyOfPart(0, 1), 0));
    EXPECT_NE(KeyOfRepeatedPart(0, 0, 0), KeyOfPart(0, 0));
    EXPECT_NE(KeyOfRepeatedPart(0, 0, 0), KeyOfRepeatedPart(0, 0, 1));
}

TEST(Evaluation, BelongsOfTheExampleForABigCity) {
    const std::optional<RuleFile> file = Read(ReadTestRules("example.toml"));
    ASSERT_TRUE(file.has_value());
    ASSERT_EQ(file->mDistrictKinds.size(), 2U);
    ASSERT_EQ(file->mDistrictKinds[0].mName, "tenements");
    ASSERT_EQ(file->mDistrictKinds[1].mName, "rows");
    const std::vector<double> shares = BelongsShares(*file, PlacementFacts());
    ASSERT_EQ(shares.size(), 2U);
    // Only tenements belong in a big city, so their 70 becomes every Main Building.
    EXPECT_EQ(shares[0], 100.0);
    EXPECT_EQ(shares[1], 0.0);
}

TEST(Evaluation, BelongsSharesAreScaledTo100) {
    const std::optional<RuleFile> file = Read(ReadTestRules("example.toml"));
    ASSERT_TRUE(file.has_value());
    FactValues town = PlacementFacts();
    town.Set("rank", std::string("middle_sized_town"));
    const std::vector<double> shares = BelongsShares(*file, town);
    ASSERT_EQ(shares.size(), 2U);
    // The file says 40 and 50.
    EXPECT_DOUBLE_EQ(shares[0], 400.0 / 9.0);
    EXPECT_DOUBLE_EQ(shares[1], 500.0 / 9.0);
    EXPECT_DOUBLE_EQ(shares[0] + shares[1], 100.0);
}

TEST(Evaluation, WithoutABelongsThatAppliesEveryShareIsZero) {
    const std::optional<RuleFile> file = Read(ReadTestRules("example.toml"));
    ASSERT_TRUE(file.has_value());
    FactValues village = PlacementFacts();
    village.Set("rank", std::string("village"));
    EXPECT_EQ(BelongsShares(*file, village), std::vector<double>({0.0, 0.0}));
}

TEST(Evaluation, BelongsPicksTheKindsInFileOrderByTheirShares) {
    const std::optional<RuleFile> file = Read(ReadTestRules("example.toml"));
    ASSERT_TRUE(file.has_value());
    FactValues town = PlacementFacts();
    town.Set("rank", std::string("middle_sized_town"));
    // The shares are 44.4 and 55.6: a roll of 44 picks tenements, one of 45 rows.
    const auto hashOfRoll = [](double roll) {
        return static_cast<std::uint64_t>(roll / 100.0 * 0x1.0p64);
    };
    EXPECT_EQ(PickBelongs(*file, town, 0), std::optional<std::size_t>(0));
    EXPECT_EQ(PickBelongs(*file, town, hashOfRoll(44.0)), std::optional<std::size_t>(0));
    EXPECT_EQ(PickBelongs(*file, town, hashOfRoll(45.0)), std::optional<std::size_t>(1));
    EXPECT_EQ(PickBelongs(*file, town, UINT64_MAX), std::optional<std::size_t>(1));
    FactValues village = PlacementFacts();
    village.Set("rank", std::string("village"));
    EXPECT_EQ(PickBelongs(*file, village, 0), std::nullopt);
}
