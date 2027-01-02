#include "Edits.hpp"

#include "Settlements.hpp"

#include <CityGrammar/Result.hpp>
#include <CityGrammar/RuleFiles.hpp>
#include <CityGrammar/Sliders.hpp>

#include <gtest/gtest.h>

#include <algorithm>
#include <cstddef>
#include <set>
#include <string>
#include <string_view>

namespace CityGrammar::Bench {
namespace {

// The Settlement of kSettlements called `name`; fails the test without one.
const BenchSettlement& Find(std::string_view name) {
    const auto found = std::ranges::find(kSettlements, name, &BenchSettlement::mName);
    EXPECT_NE(found, kSettlements.end()) << name;
    return found == kSettlements.end() ? kSettlements.front() : *found;
}

// The place of the Rule File of the Gründerzeit in `from`.
std::size_t GruenderzeitIndex(const MadeFrom& from) {
    for (std::size_t index = 0; index < from.mRuleFiles.size(); ++index) {
        if (from.mRuleFiles.at(index).find("era = \"Gründerzeit\"") != std::string::npos) {
            return index;
        }
    }
    ADD_FAILURE() << "No Rule File of the Gründerzeit";
    return 0;
}

// Whether the settings of `first` and `second` ask for the same, as far as the edits change them.
bool SameSettings(const MadeFrom& first, const MadeFrom& second) {
    const auto& firstPhases = first.mSettings.mPhases;
    const auto& secondPhases = second.mSettings.mPhases;
    return first.mSettings.mSeed == second.mSettings.mSeed &&
           std::ranges::equal(firstPhases, secondPhases, {}, &PhaseSettings::mMainBuildings,
                              &PhaseSettings::mMainBuildings);
}

// The value of the Slider `name` in `text`, or -1 without one.
double SliderValue(const std::string& text, std::string_view name) {
    const Result<RuleFileContents> contents = DescribeRuleFile(text);
    if (!contents) {
        return -1.0;
    }
    for (const RuleFileSlider& slider : contents.value().mSliders) {
        if (slider.mName == name) {
            return slider.mValue;
        }
    }
    return -1.0;
}

TEST(BenchEdits, NameEachOnceAndWhatItChanges) {
    std::set<std::string_view> names;
    std::set<EditKind> kinds;
    for (const BenchEdit& edit : kEdits) {
        EXPECT_TRUE(names.insert(edit.mName).second) << edit.mName;
        EXPECT_TRUE(kinds.insert(edit.mKind).second) << edit.mName;
        for (const char letter : edit.mName) {
            EXPECT_TRUE((letter >= 'a' && letter <= 'z') || letter == '_') << edit.mName;
        }
    }
    EXPECT_EQ(kEdits.size(), 8U);
}

TEST(BenchEdits, AreMeasuredOnTheTownOfExample3AndOnExample6) {
    std::set<std::string_view> edited;
    for (const BenchSettlement& settlement : kSettlements) {
        if (settlement.mEdited) {
            edited.insert(settlement.mName);
        }
    }
    EXPECT_EQ(edited, (std::set<std::string_view>{"town_1030", "large_town_5000"}));
}

// Each edit once, on each Settlement that is edited: the text or the settings differ, and every
// Rule File is still complete, so that MakeSettlement takes it.
TEST(BenchEdits, ChangeTheTextOrTheSettings) {
    int edits = 0;
    for (const std::string_view name : {"town_1030", "large_town_5000"}) {
        const MadeFrom from = MadeFromOf(Find(name), 1);
        const std::size_t gruenderzeit = GruenderzeitIndex(from);
        for (const BenchEdit& edit : kEdits) {
            const Result<MadeFrom> edited = ApplyEdit(edit.mKind, from);
            ASSERT_TRUE(edited) << name << " " << edit.mName << ": " << edited.error().mMessage;
            const MadeFrom& to = edited.value();
            ASSERT_EQ(to.mRuleFiles.size(), from.mRuleFiles.size());
            const bool sameTexts = to.mRuleFiles == from.mRuleFiles;
            // One of the two, never both.
            EXPECT_NE(sameTexts, SameSettings(to, from)) << name << " " << edit.mName;
            for (std::size_t index = 0; index < to.mRuleFiles.size(); ++index) {
                if (index != gruenderzeit) {
                    EXPECT_EQ(to.mRuleFiles.at(index), from.mRuleFiles.at(index));
                }
                const Result<CheckedRuleFile> checked = CheckRuleFile(to.mRuleFiles.at(index));
                EXPECT_TRUE(checked)
                    << name << " " << edit.mName << ": " << checked.error().mMessage;
            }
            ++edits;
        }
    }
    EXPECT_EQ(edits, 16);
}

TEST(BenchEdits, ChangeWhatTheirNamesSay) {
    const MadeFrom from = MadeFromOf(Find("town_1030"), 1);
    const std::size_t gruenderzeit = GruenderzeitIndex(from);
    const std::string& text = from.mRuleFiles.at(gruenderzeit);
    const auto apply = [&](EditKind kind) {
        Result<MadeFrom> edited = ApplyEdit(kind, from);
        EXPECT_TRUE(edited);
        return edited ? std::move(edited).value() : from;
    };

    EXPECT_EQ(apply(EditKind::Seed).mSettings.mSeed, 2U);
    EXPECT_EQ(apply(EditKind::FirstPhase).mSettings.mPhases.front().mMainBuildings, 140);
    EXPECT_EQ(apply(EditKind::LastPhase).mSettings.mPhases.back().mMainBuildings, 910);

    const std::string nothing = apply(EditKind::Nothing).mRuleFiles.at(gruenderzeit);
    EXPECT_TRUE(nothing.starts_with("# ")) << nothing.substr(0, 80);
    EXPECT_TRUE(nothing.ends_with(text));
    EXPECT_EQ(nothing.find('\n'), nothing.size() - text.size() - 1);

    EXPECT_EQ(SliderValue(apply(EditKind::Streets).mRuleFiles.at(gruenderzeit), "tenement_block"),
              SliderValue(text, "tenement_block") + 10.0);
    EXPECT_EQ(SliderValue(apply(EditKind::Lots).mRuleFiles.at(gruenderzeit), "tenement_width"),
              SliderValue(text, "tenement_width") + 0.5);
    EXPECT_EQ(SliderValue(apply(EditKind::Placement).mRuleFiles.at(gruenderzeit), "rear_share"),
              SliderValue(text, "rear_share") + 5.0);

    // Another colour in the case without a condition of the walls of the tenements, and nowhere
    // else.
    const std::string buildings = apply(EditKind::Buildings).mRuleFiles.at(gruenderzeit);
    ASSERT_EQ(buildings.size(), text.size());
    const auto differs = std::ranges::mismatch(buildings, text);
    const std::size_t place = static_cast<std::size_t>(differs.in1 - buildings.begin());
    EXPECT_GT(place, text.find("[tenements.buildings]"));
    EXPECT_LT(place, text.find("[tenements.amenities]"));
    EXPECT_EQ(buildings.substr(place - 5, 10), "25%: white");
}

TEST(BenchEdits, ReportAnEditThatFindsNothingToChange) {
    const MadeFrom from = MadeFromOf(Find("town_1030"), 1);
    const std::size_t gruenderzeit = GruenderzeitIndex(from);
    const auto failsWithOutOfRange = [](EditKind kind, const MadeFrom& start) {
        const Result<MadeFrom> edited = ApplyEdit(kind, start);
        return !edited && edited.error().mCode == ErrorCode::OutOfRange &&
               edited.error().mMessage.find("has to follow") != std::string::npos;
    };

    // A Slider at its most already.
    MadeFrom atMost = from;
    const Result<std::string> moved =
        MoveSlider(atMost.mRuleFiles.at(gruenderzeit), "tenement_block", 1000.0);
    ASSERT_TRUE(moved);
    atMost.mRuleFiles.at(gruenderzeit) = moved.value();
    EXPECT_TRUE(failsWithOutOfRange(EditKind::Streets, atMost));
    EXPECT_FALSE(failsWithOutOfRange(EditKind::Lots, atMost));

    // A Slider that the Rule File lacks.
    MadeFrom withoutSlider = from;
    std::string& text = withoutSlider.mRuleFiles.at(gruenderzeit);
    const std::size_t line = text.find("\nrear_share ");
    ASSERT_NE(line, std::string::npos);
    text.erase(line + 1, text.find('\n', line + 1) - line);
    // Its uses too, so that the Rule File is still valid.
    for (std::size_t use = text.find("rear_share: yes"); use != std::string::npos;
         use = text.find("rear_share: yes")) {
        text.replace(use, 15, "50%: yes");
    }
    ASSERT_TRUE(DescribeRuleFile(text)) << DescribeRuleFile(text).error().mMessage;
    EXPECT_TRUE(failsWithOutOfRange(EditKind::Placement, withoutSlider));

    // No colour where the edit looks for it.
    MadeFrom withoutColour = from;
    std::string& colours = withoutColour.mRuleFiles.at(gruenderzeit);
    const std::size_t colour = colours.find("25%: ochre");
    ASSERT_NE(colour, std::string::npos);
    colours.replace(colour, 10, "25%: olive");
    EXPECT_TRUE(failsWithOutOfRange(EditKind::Buildings, withoutColour));

    // The colour only outside the wall_colour of [tenements.buildings]: after its list, and in the
    // wall_colour of the rows.
    MadeFrom colourElsewhere = from;
    std::string& elsewhere = colourElsewhere.mRuleFiles.at(gruenderzeit);
    elsewhere.replace(elsewhere.find("25%: ochre"), 10, "25%: white");
    const std::size_t afterList = elsewhere.find("\n]\n", elsewhere.find("\nwall_colour = [\n"));
    ASSERT_NE(afterList, std::string::npos);
    elsewhere.insert(afterList + 3, "# 25%: ochre\n");
    const std::size_t rows =
        elsewhere.find("\nwall_colour = [\n", elsewhere.find("\n[rows.buildings]\n"));
    ASSERT_NE(rows, std::string::npos);
    elsewhere.insert(elsewhere.find("\n]\n", rows), "\n  # 25%: ochre");
    ASSERT_TRUE(CheckRuleFile(elsewhere)) << CheckRuleFile(elsewhere).error().mMessage;
    EXPECT_TRUE(failsWithOutOfRange(EditKind::Buildings, colourElsewhere));

    // No Rule File of the Gründerzeit, and no Phase.
    MadeFrom withoutGruenderzeit = from;
    withoutGruenderzeit.mRuleFiles.erase(withoutGruenderzeit.mRuleFiles.begin() +
                                         static_cast<std::ptrdiff_t>(gruenderzeit));
    EXPECT_TRUE(failsWithOutOfRange(EditKind::Nothing, withoutGruenderzeit));
    MadeFrom withoutPhase = from;
    withoutPhase.mSettings.mPhases.clear();
    EXPECT_TRUE(failsWithOutOfRange(EditKind::FirstPhase, withoutPhase));
    EXPECT_TRUE(failsWithOutOfRange(EditKind::LastPhase, withoutPhase));
}

} // namespace
} // namespace CityGrammar::Bench
