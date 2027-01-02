#include "Basics/Hash.hpp"
#include "Layout/LayoutHash.hpp"
#include "Settlement/SettlementAccess.hpp"
#include "unit/Settlement/Edits.hpp"
#include "unit/Settlement/RuleFileEdits.hpp"

#include <CityGrammar/Executor.hpp>
#include <CityGrammar/Result.hpp>
#include <CityGrammar/Settlement.hpp>
#include <CityGrammar/SettlementSettings.hpp>

#include <gtest/gtest.h>

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <utility>
#include <vector>

// An edit keeps the streets and Blocks that it does not change (#396), and comes to the same as
// from scratch after any edit of the Rule Files that ship: each of their numbers, shares, Sliders
// and words of keys changed in turn, and sixty random edits in a row.

using CityGrammar::ErrorCode;
using CityGrammar::SettlementSettings;
using CityGrammar::ThreadPool;
using CityGrammar::Detail::Hash;
using CityGrammar::Detail::LayoutDifferences;
using CityGrammar::Detail::LayoutOf;
using CityGrammar::Detail::StreamId;
using CityGrammar::Testing::EditOfLine;
using CityGrammar::Testing::EditsOfLine;
using CityGrammar::Testing::ExpectSameAsFromScratch;
using CityGrammar::Testing::HalvesKeptOf;
using CityGrammar::Testing::KeptOf;
using CityGrammar::Testing::KeyOf;
using CityGrammar::Testing::LinesOf;
using CityGrammar::Testing::Made;
using CityGrammar::Testing::MakeWith;
using CityGrammar::Testing::ShippedTexts;
using CityGrammar::Testing::Texts;
using CityGrammar::Testing::Vocabulary;
using CityGrammar::Testing::VocabularyOf;

namespace {

// A small Settlement of a Phase of each of the three Eras, so that the tests can make many.
SettlementSettings SmallThreeEras() {
    return {
        .mSeed = 1,
        .mPhases = {{.mEra = "Pre-industrial", .mMainBuildings = 40, .mDistrictKind = "village"},
                    {.mEra = "Gründerzeit", .mMainBuildings = 120},
                    {.mEra = "Contemporary", .mMainBuildings = 100}}};
}

// A line of one of the Rule Files that ship that has an edit (EditsOfLine).
struct LineEdit {
    std::size_t mFile = 0;
    std::size_t mLine = 0;
};

// Every line of the Rule Files that ship that has an edit, file by file, in their order.
const std::vector<LineEdit>& AllLineEdits() {
    static const std::vector<LineEdit> edits = [] {
        const Texts texts = ShippedTexts();
        const Vocabulary words = VocabularyOf(texts);
        std::vector<LineEdit> all;
        for (std::size_t file = 0; file < texts.size(); ++file) {
            const std::size_t lines = LinesOf(texts[file]).size();
            for (std::size_t line = 0; line < lines; ++line) {
                if (!EditsOfLine(texts[file], line, words).empty()) {
                    all.push_back({.mFile = file, .mLine = line});
                }
            }
        }
        return all;
    }();
    return edits;
}

// The parts the edits are checked in, each in a test of its own, so that none takes much longer
// than 30 s in Release.
constexpr std::size_t kParts = 16;

class EveryRuleFileEdit : public testing::TestWithParam<std::size_t> {};

TEST_P(EveryRuleFileEdit, ComesToTheSameAsFromScratch) {
    ThreadPool pool(8);
    const Texts texts = ShippedTexts();
    const Vocabulary words = VocabularyOf(texts);
    const SettlementSettings settings = SmallThreeEras();
    const Made last = MakeWith(settings, texts, nullptr, pool);
    ASSERT_TRUE(last.mSettlement.has_value()) << last.mSettlement.error().mMessage;
    const std::vector<LineEdit>& all = AllLineEdits();
    std::size_t checked = 0;
    std::size_t everyPhaseKept = 0;
    std::size_t halvesKept = 0;
    for (std::size_t i = GetParam(); i < all.size(); i += kParts) {
        const LineEdit& edit = all[i];
        SCOPED_TRACE(testing::Message() << "Rule File " << edit.mFile << ", line " << edit.mLine + 1
                                        << ": " << LinesOf(texts[edit.mFile])[edit.mLine]);
        Texts edited = texts;
        std::optional<std::string> text = EditOfLine(texts[edit.mFile], edit.mLine, words);
        ASSERT_TRUE(text.has_value());
        edited[edit.mFile] = std::move(*text);
        const Made made = MakeWith(settings, edited, &*last.mSettlement, pool);
        ASSERT_NO_FATAL_FAILURE(ExpectSameAsFromScratch(made, settings, edited, pool));
        ++checked;
        if (made.mSettlement.has_value()) {
            everyPhaseKept += KeptOf(made) == settings.mPhases.size() ? 1U : 0U;
            halvesKept += HalvesKeptOf(made).value_or(0);
        }
    }
    EXPECT_GE(checked, all.size() / kParts);
    // Some edits of each part keep everything, and some the streets and Blocks of a Phase.
    EXPECT_GT(everyPhaseKept, 0U);
    EXPECT_GT(halvesKept, 0U);
}

INSTANTIATE_TEST_SUITE_P(Parts, EveryRuleFileEdit, testing::Range<std::size_t>(0, kParts));

// Every line with a key or a value has an edit, but for a key whose cases stand on the lines after
// it, which have their edits, and for a value that is neither a number nor a text, such as
// `belongs = []`.
TEST(EveryRuleFileEdit, EachKeyRuleChoiceAndSliderHasAnEdit) {
    const Texts texts = ShippedTexts();
    const Vocabulary words = VocabularyOf(texts);
    std::size_t withEdit = 0;
    std::size_t withKey = 0;
    for (const std::string& text : texts) {
        const std::vector<std::string> lines = LinesOf(text);
        for (std::size_t line = 0; line < lines.size(); ++line) {
            const std::string code(CityGrammar::Testing::CodeOf(lines[line]));
            const bool hasEdit = !EditsOfLine(text, line, words).empty();
            withEdit += hasEdit ? 1 : 0;
            const std::size_t last = code.find_last_not_of(" \t");
            if (!KeyOf(code).has_value() || last == std::string::npos || code[last] == '[') {
                continue;
            }
            ++withKey;
            if (!hasEdit && code.find_first_of("\"0123456789") != std::string::npos) {
                ADD_FAILURE() << "No edit for: " << lines[line];
            }
        }
    }
    EXPECT_EQ(withEdit, AllLineEdits().size());
    EXPECT_GT(withKey, 350U);
}

// A random edit of `settings` and `texts`, the `index`-th of a row: a line of a Rule File, most
// often of the Gründerzeit or the Contemporary Era, a count, a Phase less or more, the seed, or a
// mistake.
void EditAtRandom(std::uint64_t index, const Vocabulary& words, SettlementSettings& settings,
                  Texts& texts) {
    const auto roll = [index](std::uint64_t what, std::uint64_t of) {
        return Hash(0x396, StreamId::Choice, index, what) % of;
    };
    const std::vector<LineEdit>& all = AllLineEdits();
    switch (roll(0, 12)) {
    case 0:
        settings.mPhases.back().mMainBuildings = 80 + static_cast<std::int64_t>(roll(1, 60));
        break;
    case 1:
        if (settings.mPhases.size() == 3) {
            settings.mPhases.pop_back();
        } else {
            settings.mPhases.push_back(SmallThreeEras().mPhases.back());
        }
        break;
    case 2:
        // Only rarely the seed, which makes everything again.
        settings.mSeed = 1 + roll(1, 2);
        break;
    case 3:
        // A mistake in the settings.
        settings.mPhases.back().mMainBuildings = 5;
        break;
    case 4:
        // A mistake in a Rule File.
        texts[roll(1, texts.size())] += "\n= =\n";
        break;
    default: {
        const LineEdit& edit = all[roll(1, all.size())];
        std::optional<std::string> text = EditOfLine(texts[edit.mFile], edit.mLine, words);
        if (text.has_value()) {
            texts[edit.mFile] = std::move(*text);
        }
        break;
    }
    }
}

TEST(EveryRuleFileEdit, SixtyRandomEditsInARowComeToTheSameAsFromScratch) {
    // The edits come from the lines of the Rule Files, so each change to those draws others. Thirty
    // kept as few as one first half, by chance.
    constexpr std::uint64_t kEdits = 60;
    ThreadPool pool(8);
    SettlementSettings settings = SmallThreeEras();
    Texts texts = ShippedTexts();
    const Vocabulary words = VocabularyOf(texts);
    Made last = MakeWith(settings, texts, nullptr, pool);
    ASSERT_TRUE(last.mSettlement.has_value());
    std::size_t madeCount = 0;
    std::size_t stoppedCount = 0;
    std::size_t mistakeCount = 0;
    std::size_t halvesCount = 0;
    for (std::uint64_t index = 0; index < kEdits; ++index) {
        SCOPED_TRACE(index);
        SettlementSettings nextSettings = settings;
        Texts nextTexts = texts;
        EditAtRandom(index, words, nextSettings, nextTexts);
        // Every third edit is stopped after a few progress calls.
        const std::optional<std::size_t> stopAt =
            index % 3 == 2 ? std::optional<std::size_t>(Hash(0x396, StreamId::Choice, index) % 10)
                           : std::nullopt;
        const CityGrammar::Detail::Layout before = LayoutOf(*last.mSettlement);
        Made made = MakeWith(nextSettings, nextTexts, &*last.mSettlement, pool, stopAt);
        EXPECT_TRUE(LayoutDifferences(LayoutOf(*last.mSettlement), before).empty());
        if (!made.mSettlement.has_value() && made.mSettlement.error().mCode == ErrorCode::Stopped) {
            ASSERT_TRUE(stopAt.has_value());
            ++stoppedCount;
            continue;
        }
        ASSERT_NO_FATAL_FAILURE(ExpectSameAsFromScratch(made, nextSettings, nextTexts, pool));
        if (!made.mSettlement.has_value()) {
            ++mistakeCount;
            continue;
        }
        ++madeCount;
        halvesCount += HalvesKeptOf(made).value_or(0);
        settings = std::move(nextSettings);
        texts = std::move(nextTexts);
        last = std::move(made);
    }
    // The row has all three kinds of ends, and keeps streets and Blocks on the way.
    EXPECT_GE(madeCount, 10U);
    EXPECT_GE(stoppedCount, 3U);
    EXPECT_GE(mistakeCount, 2U);
    EXPECT_GE(halvesCount, 3U);
}

} // namespace
