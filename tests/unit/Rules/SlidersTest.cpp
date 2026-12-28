#include "Rules/Sliders.hpp"

#include "RuleFileChecks.hpp"
#include "Rules/RuleFile.hpp"

#include <CityGrammar/Result.hpp>

#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <charconv>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <format>
#include <iostream>
#include <limits>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

using CityGrammar::ErrorCode;
using CityGrammar::Result;
using CityGrammar::Detail::AsksAboutRegion;
using CityGrammar::Detail::DistrictKindsUsing;
using CityGrammar::Detail::MoveSlider;
using CityGrammar::Detail::ReadRuleFile;
using CityGrammar::Detail::RuleFile;
using CityGrammar::Detail::SliderDefinition;
using RuleFileChecks::ReadTestRules;

namespace {

constexpr std::array<std::string_view, 6> kTestFiles = {"amenities.toml",    "buildings.toml",
                                                        "contemporary.toml", "example.toml",
                                                        "gruenderzeit.toml", "pre_industrial.toml"};

// A Rule File with the Sliders `sliders`, written below `[sliders]`, and then `rest`.
std::string FileWith(std::string_view sliders, std::string_view rest = "") {
    return std::format("format = 1\nera = \"Test\"\n\n[sliders]\n{}\n{}", sliders, rest);
}

// `text` read. Fails the test when it can't be read.
std::optional<RuleFile> Read(const std::string& text) {
    Result<RuleFile> read = ReadRuleFile(text);
    EXPECT_TRUE(read.has_value()) << (read.has_value() ? "" : read.error().mMessage) << "\n"
                                  << text;
    if (!read.has_value()) {
        return std::nullopt;
    }
    return std::move(read).value();
}

// `text` with the Slider `name` moved to `value`. Fails the test when that fails.
std::string Moved(const std::string& text, std::string_view name, double value) {
    const Result<std::string> moved = MoveSlider(text, name, value);
    EXPECT_TRUE(moved.has_value()) << (moved.has_value() ? "" : moved.error().mMessage);
    return moved.has_value() ? *moved : text;
}

// What stands in `after` where `before` differs from it, after their common start and before
// their common end, and the same part of `before`.
struct Difference {
    std::string mBefore;
    std::string mAfter;
    std::size_t mStart = 0;
};

Difference DifferenceOf(std::string_view before, std::string_view after) {
    std::size_t start = 0;
    while (start < before.size() && start < after.size() && before[start] == after[start]) {
        ++start;
    }
    std::size_t end = 0;
    while (end < before.size() - start && end < after.size() - start &&
           before[before.size() - 1 - end] == after[after.size() - 1 - end]) {
        ++end;
    }
    return {.mBefore = std::string(before.substr(start, before.size() - start - end)),
            .mAfter = std::string(after.substr(start, after.size() - start - end)),
            .mStart = start};
}

bool IsNumberPart(char c) {
    return std::string_view("0123456789._+-").find(c) != std::string_view::npos;
}

// The number that a moved Slider `name` of `text` is written as: the word after `value = ` in the
// text of the moved file, at the place where the old number stood.
std::string WrittenNumber(const std::string& before, const std::string& after) {
    const Difference difference = DifferenceOf(before, after);
    // The difference may start or end inside the number, where both texts have the same digits.
    std::size_t start = difference.mStart;
    while (start > 0 && IsNumberPart(after[start - 1])) {
        --start;
    }
    std::size_t end = start;
    while (end < after.size() && IsNumberPart(after[end])) {
        ++end;
    }
    return after.substr(start, end - start);
}

// The number that a Slider `{ value = <min>, min = <min>, <limits>, unit = "m", label = "S" }` is
// written as when it is moved to `wanted`.
std::string SnappedText(std::string_view min, std::string_view limits, double wanted) {
    const std::string before = FileWith(std::format(
        "s = {{ value = {0}, min = {0}, {1}, unit = \"m\", label = \"S\" }}", min, limits));
    const std::string after = Moved(before, "s", wanted);
    constexpr std::string_view kValue = "value = ";
    const std::size_t start = after.find(kValue) + kValue.size();
    return after.substr(start, after.find(',', start) - start);
}

// Whether `text` is written as a person would write a number: digits, maybe a point with digits
// after it, no zeros at the end of those, no exponent.
bool IsPlain(std::string_view text) {
    if (text.empty() ||
        !std::ranges::all_of(text, [](char c) { return (c >= '0' && c <= '9') || c == '.'; })) {
        return false;
    }
    const std::size_t point = text.find('.');
    if (point == std::string_view::npos) {
        return true;
    }
    return point > 0 && point + 1 < text.size() && text.back() != '0' &&
           text.find('.', point + 1) == std::string_view::npos;
}

// How many decimals `text` has.
std::size_t DecimalsIn(std::string_view text) {
    const std::size_t point = text.find('.');
    return point == std::string_view::npos ? 0 : text.size() - point - 1;
}

// Checks that `after` is `before` read with the Slider `slider` at `value`, and everything else
// the same.
void ExpectOnlyValueChanged(const RuleFile& before, const RuleFile& after, std::size_t slider,
                            double value) {
    EXPECT_EQ(after.mEra, before.mEra);
    ASSERT_EQ(after.mSliders.size(), before.mSliders.size());
    for (std::size_t i = 0; i < before.mSliders.size(); ++i) {
        const SliderDefinition& old = before.mSliders[i];
        const SliderDefinition& now = after.mSliders[i];
        EXPECT_EQ(now.mName, old.mName);
        EXPECT_EQ(now.mValue, i == slider ? value : old.mValue) << old.mName;
        EXPECT_EQ(now.mMin, old.mMin);
        EXPECT_EQ(now.mMax, old.mMax);
        EXPECT_EQ(now.mStep, old.mStep);
        EXPECT_EQ(now.mUnit, old.mUnit);
        EXPECT_EQ(now.mLabel, old.mLabel);
        EXPECT_EQ(now.mPosition.mLine, old.mPosition.mLine);
        EXPECT_EQ(now.mPosition.mColumn, old.mPosition.mColumn);
        EXPECT_EQ(now.mValuePosition.mLine, old.mValuePosition.mLine);
        EXPECT_EQ(now.mValuePosition.mColumn, old.mValuePosition.mColumn);
    }
    ASSERT_EQ(after.mDistrictKinds.size(), before.mDistrictKinds.size());
    for (std::size_t i = 0; i < before.mDistrictKinds.size(); ++i) {
        EXPECT_EQ(after.mDistrictKinds[i].mName, before.mDistrictKinds[i].mName);
        EXPECT_EQ(after.mDistrictKinds[i].mBasedOn, before.mDistrictKinds[i].mBasedOn);
        EXPECT_EQ(after.mDistrictKinds[i].mPlacementRules.size(),
                  before.mDistrictKinds[i].mPlacementRules.size());
        EXPECT_EQ(after.mDistrictKinds[i].mBuildingsRules.size(),
                  before.mDistrictKinds[i].mBuildingsRules.size());
    }
}

// The names of the District Kinds of `file` that use its Slider `name`.
std::vector<std::string> UsersOf(const RuleFile& file, std::string_view name) {
    const auto slider = std::ranges::find(file.mSliders, name, &SliderDefinition::mName);
    EXPECT_NE(slider, file.mSliders.end()) << name;
    if (slider == file.mSliders.end()) {
        return {};
    }
    std::vector<std::string> names;
    for (const std::size_t kind :
         DistrictKindsUsing(file, static_cast<std::size_t>(slider - file.mSliders.begin()))) {
        names.push_back(file.mDistrictKinds.at(kind).mName);
    }
    return names;
}

using Names = std::vector<std::string>;

} // namespace

// ---- Moving a Slider ----------------------------------------------------------------------------

TEST(MoveSlider, SetsEveryAllowedValueOfEveryTestFileAndChangesOnlyItsNumber) {
    std::size_t checked = 0;
    for (const std::string_view name : kTestFiles) {
        const std::string text = ReadTestRules(name);
        const std::optional<RuleFile> before = Read(text);
        ASSERT_TRUE(before.has_value()) << name;
        for (std::size_t s = 0; s < before->mSliders.size(); ++s) {
            const SliderDefinition& slider = before->mSliders[s];
            std::set<std::string> written;
            for (double k = 0.0;; k += 1.0) {
                const double wanted = std::min(slider.mMin + (k * slider.mStep), slider.mMax);
                const std::string after = Moved(text, slider.mName, wanted);
                const std::optional<RuleFile> read = Read(after);
                ASSERT_TRUE(read.has_value()) << name << " " << slider.mName << " " << wanted;
                const double value = read->mSliders[s].mValue;
                EXPECT_NEAR(value, wanted, slider.mStep / 1000.0) << name << " " << slider.mName;
                ExpectOnlyValueChanged(*before, *read, s, value);
                if (value == slider.mValue) {
                    EXPECT_EQ(after, text);
                } else {
                    const Difference difference = DifferenceOf(text, after);
                    const std::string number = WrittenNumber(text, after);
                    EXPECT_TRUE(IsPlain(number))
                        << name << " " << slider.mName << ": " << difference.mAfter;
                    // The file reads as the number it shows, exactly.
                    double shown = 0.0;
                    const std::from_chars_result parsed =
                        std::from_chars(number.data(), number.data() + number.size(), shown);
                    EXPECT_EQ(parsed.ptr, number.data() + number.size()) << number;
                    EXPECT_EQ(value, shown) << name << " " << slider.mName << ": " << number;
                    // Only digits and a point change.
                    for (const std::string& part : {difference.mBefore, difference.mAfter}) {
                        EXPECT_TRUE(std::ranges::all_of(part, [](char c) {
                            return (c >= '0' && c <= '9') || c == '.' || c == '_';
                        })) << part;
                    }
                }
                written.insert(WrittenNumber(text, after));
                ++checked;
                if (wanted >= slider.mMax) {
                    break;
                }
            }
            // Each allowed value is its own.
            EXPECT_EQ(written.size(), static_cast<std::size_t>(std::floor(
                                          (slider.mMax - slider.mMin) / slider.mStep + 1e-9)) +
                                          1)
                << name << " " << slider.mName;
        }
    }
    // lot_width twice with 63 values each, rear_share twice and joined_share once with 21 each.
    EXPECT_EQ(checked, (2 * 63) + (3 * 21));
}

TEST(MoveSlider, SnapsToTheNearerOfTwoSteps) {
    EXPECT_EQ(SnappedText("0", "max = 100, step = 5", 12), "10");
    EXPECT_EQ(SnappedText("0", "max = 100, step = 5", 13), "15");
    EXPECT_EQ(SnappedText("9", "max = 40, step = 0.5", 17.74), "17.5");
    EXPECT_EQ(SnappedText("9", "max = 40, step = 0.5", 17.76), "18");
}

TEST(MoveSlider, SnapsHalfWayToTheHigherStep) {
    EXPECT_EQ(SnappedText("0", "max = 100, step = 5", 12.5), "15");
    EXPECT_EQ(SnappedText("0", "max = 10, step = 0.5", 1.25), "1.5");
    EXPECT_EQ(SnappedText("1", "max = 10, step = 2", 4), "5");
    // Half-way in decimals, although the doubles of these are a little below or above it.
    for (const auto& [wanted, expected] :
         std::to_array<std::pair<double, std::string_view>>({{0.15, "0.2"},
                                                             {0.35, "0.4"},
                                                             {0.45, "0.5"},
                                                             {0.85, "0.9"},
                                                             {0.95, "1"},
                                                             {0.1499, "0.1"},
                                                             {0.1501, "0.2"}})) {
        EXPECT_EQ(SnappedText("0", "max = 1, step = 0.1", wanted), expected) << wanted;
    }
    // Half-way between the last step and a max that is no whole number of steps above min.
    EXPECT_EQ(SnappedText("0", "max = 0.25, step = 0.1", 0.225), "0.25");
    EXPECT_EQ(SnappedText("0", "max = 0.25, step = 0.1", 0.2249), "0.2");
}

TEST(MoveSlider, SnapsBelowMinToMin) {
    EXPECT_EQ(SnappedText("10", "max = 100, step = 5", 3), "10");
    EXPECT_EQ(SnappedText("10", "max = 100, step = 5", -1000), "10");
}

TEST(MoveSlider, SnapsAboveMaxToMax) {
    EXPECT_EQ(SnappedText("10", "max = 100, step = 5", 101), "100");
    EXPECT_EQ(SnappedText("10", "max = 100, step = 5", 1e300), "100");
}

TEST(MoveSlider, SnapsToAMaxThatIsNoWholeNumberOfStepsAboveMin) {
    // The steps are 0, 5 and 10, then max is 13.
    const std::string_view limits = "max = 13, step = 5";
    EXPECT_EQ(SnappedText("0", limits, 11), "10");
    EXPECT_EQ(SnappedText("0", limits, 11.5), "13");
    EXPECT_EQ(SnappedText("0", limits, 12), "13");
    EXPECT_EQ(SnappedText("0", limits, 13), "13");
    EXPECT_EQ(SnappedText("0", limits, 14), "13");
    EXPECT_EQ(SnappedText("0.5", "max = 2.25, step = 1", 2.0), "2.25");
    EXPECT_EQ(SnappedText("0.5", "max = 2.25, step = 1", 1.8), "1.5");
}

TEST(MoveSlider, WritesAllEightyOneValuesOfATenthStepWithOneDecimalAtMost) {
    const std::string before =
        FileWith(R"(s = { value = 8.7, min = 6, max = 14, step = 0.1, unit = "m", label = "S" })");
    std::set<std::string> written;
    for (int k = 0; k <= 80; ++k) {
        const double wanted = 6.0 + (k * 0.1);
        const std::string after = Moved(before, "s", wanted);
        const std::string number = after == before ? "8.7" : WrittenNumber(before, after);
        EXPECT_TRUE(IsPlain(number)) << number;
        EXPECT_LE(DecimalsIn(number), 1U) << number;
        // A person writes 6 + k tenths so.
        const std::string expected = std::format("{}", (60 + k) / 10.0);
        EXPECT_EQ(number, expected) << k;
        const std::optional<RuleFile> read = Read(after);
        ASSERT_TRUE(read.has_value());
        EXPECT_EQ(read->mSliders[0].mValue, (60 + k) / 10.0);
        written.insert(number);
    }
    EXPECT_EQ(written.size(), 81U);
}

TEST(MoveSlider, GivesTheOldTextBackWhenMovedBack) {
    std::size_t checked = 0;
    for (const std::string_view name : kTestFiles) {
        const std::string text = ReadTestRules(name);
        const std::optional<RuleFile> file = Read(text);
        ASSERT_TRUE(file.has_value());
        for (const SliderDefinition& slider : file->mSliders) {
            for (const double other : {slider.mMin, slider.mMax}) {
                if (other == slider.mValue) {
                    continue;
                }
                const std::string moved = Moved(text, slider.mName, other);
                EXPECT_NE(moved, text);
                EXPECT_EQ(Moved(moved, slider.mName, slider.mValue), text) << name;
                ++checked;
            }
        }
    }
    // Five Sliders, each to min and to max.
    EXPECT_EQ(checked, 10U);
}

TEST(MoveSlider, LeavesTheTextAsItIsWhenTheFileHasTheValueWrittenAnotherWay) {
    for (const std::string_view number : {"50", "50.0", "5_0", "+50", "5e1", "0x32", "50.000"}) {
        const std::string text = FileWith(std::format(
            R"(s = {{ value = {}, min = 0, max = 100, step = 5, unit = "%", label = "S" }})",
            number));
        EXPECT_EQ(Moved(text, "s", 50), text) << number;
        EXPECT_EQ(Moved(text, "s", 51), text) << number;
        const std::string moved = Moved(text, "s", 55);
        std::string expected = text;
        expected.replace(text.find(number), number.size(), "55");
        EXPECT_EQ(moved, expected) << number;
    }
}

TEST(MoveSlider, FindsTheSliderWhicheverWayTomlWritesIt) {
    const std::vector<std::string> files = {
        // A table in one line.
        FileWith(
            R"(width = { value = 18, min = 9, max = 40, step = 0.5, unit = "m", label = "W" })"),
        // A table over several lines.
        std::string(
            "format = 1\nera = \"Test\"\n\n[sliders.width]\nlabel = \"W\"\nunit = \"m\"\n") +
            "value = 18 # metres\nmin = 9\nmax = 40\nstep = 0.5\n",
        // Dotted keys below `[sliders]`.
        FileWith("width.min = 9\nwidth.value = 18\nwidth.max = 40\nwidth.step = 0.5\n"
                 "width.unit = \"m\"\nwidth.label = \"W\""),
        // Dotted keys from the top.
        std::string("format = 1\nera = \"Test\"\nsliders.width.value=18\nsliders.width.min = 9\n") +
            "sliders.width.max = 40\nsliders.width.step = 0.5\nsliders.width.unit = \"m\"\n"
            "sliders.width.label = \"W\"\n",
        // A name in quotes.
        FileWith(
            R"("width" = { label = "W", value =18, min = 9, max = 40, step = 0.5, unit = "m" })"),
        FileWith(R"('width' = {value=18,min=9,max=40,step=0.5,unit="m",label="W"})"),
        // A table in a table.
        std::string(
            "format = 1\nera = \"Test\"\nsliders = { width = { value = 18, min = 9, max = 40, ") +
            "step = 0.5, unit = \"m\", label = \"W\" } }\n",
    };
    for (const std::string& text : files) {
        const std::string moved = Moved(text, "width", 22.5);
        const Difference difference = DifferenceOf(text, moved);
        EXPECT_EQ(difference.mBefore, "18") << text;
        EXPECT_EQ(difference.mAfter, "22.5") << text;
        const std::optional<RuleFile> read = Read(moved);
        ASSERT_TRUE(read.has_value());
        EXPECT_EQ(read->mSliders[0].mValue, 22.5);
    }
}

TEST(MoveSlider, KeepsLineEndsOfBothKinds) {
    const std::string unix =
        FileWith("a = { value = 5, min = 0, max = 10, step = 1, unit = \"m\", label = \"A\" }\n"
                 "b = { value = 5, min = 0, max = 10, step = 1, unit = \"m\", label = \"B\" }\n",
                 "# The end\n");
    std::string windows;
    for (const char c : unix) {
        if (c == '\n') {
            windows += '\r';
        }
        windows += c;
    }
    for (const std::string& text : {unix, windows}) {
        const std::string moved = Moved(text, "b", 7);
        std::string expected = text;
        expected.replace(text.rfind("value = 5") + 8, 1, "7");
        EXPECT_EQ(moved, expected);
    }
}

TEST(MoveSlider, KeepsAByteOrderMark) {
    const std::string text =
        "\xEF\xBB\xBF" + FileWith(R"(s = { value = 5, min = 0, max = 10, step = 1, unit = "m", )"
                                  R"(label = "S" })");
    std::string expected = text;
    expected.replace(text.find("value = 5") + 8, 1, "6");
    EXPECT_EQ(Moved(text, "s", 6), expected);

    // In the first line, where toml++ starts to count columns after the mark.
    const std::string first =
        "\xEF\xBB\xBF"
        "sliders.s = { value = 5, min = 0, max = 10, step = 1, unit = \"m\", label = \"S\" }\n"
        "format = 1\nera = \"Test\"\n";
    std::string firstExpected = first;
    firstExpected.replace(first.find("value = 5") + 8, 1, "6");
    EXPECT_EQ(Moved(first, "s", 6), firstExpected);
}

TEST(MoveSlider, CountsLettersOfSeveralBytesBeforeTheNumberAsOne) {
    const std::string text = FileWith(
        R"(s = { label = "Grünfläche über Straße", value = 5, min = 0, max = 10, step = 1, )"
        R"(unit = "m" })");
    std::string expected = text;
    expected.replace(text.find("value = 5") + 8, 1, "6");
    EXPECT_EQ(Moved(text, "s", 6), expected);
}

TEST(MoveSlider, LeavesACommentThatLooksLikeTheSliderAlone) {
    const std::string text =
        FileWith("# s = { value = 5, min = 0, max = 10, step = 1, unit = \"m\", label = \"S\" }\n"
                 "s = { value = 5, min = 0, max = 10, step = 1, unit = \"m\", label = \"S\" }"
                 " # value = 5\n");
    std::string expected = text;
    const std::size_t real = text.find("\ns = ") + 1;
    expected.replace(text.find("value = 5", real) + 8, 1, "6");
    EXPECT_EQ(Moved(text, "s", 6), expected);
}

TEST(MoveSlider, ReturnsTheMistakeOfTheTextAsReadRuleFileDoes) {
    for (const std::string& text :
         {std::string("format = 1\nera = \"Test\"\n[sliders\n"),
          FileWith(
              R"(s = { value = 50, min = 0, max = 10, step = 1, unit = "m", label = "S" })")}) {
        const Result<RuleFile> read = ReadRuleFile(text);
        ASSERT_FALSE(read.has_value());
        const Result<std::string> moved = MoveSlider(text, "s", 5);
        ASSERT_FALSE(moved.has_value());
        EXPECT_EQ(moved.error().mCode, read.error().mCode);
        EXPECT_EQ(moved.error().mMessage, read.error().mMessage);
        EXPECT_EQ(moved.error().mKeyPath, read.error().mKeyPath);
        EXPECT_EQ(moved.error().mLine, read.error().mLine);
        EXPECT_EQ(moved.error().mColumn, read.error().mColumn);
    }
}

TEST(MoveSlider, ReturnsOutOfRangeForANameThatNoSliderHas) {
    const std::string text = ReadTestRules("example.toml");
    const Result<std::string> similar = MoveSlider(text, "lot_widht", 20);
    ASSERT_FALSE(similar.has_value());
    EXPECT_EQ(similar.error().mCode, ErrorCode::OutOfRange);
    EXPECT_EQ(similar.error().mMessage, "no Slider called `lot_widht`. Did you mean `lot_width`?");

    const Result<std::string> other = MoveSlider(text, "storeys", 20);
    ASSERT_FALSE(other.has_value());
    EXPECT_EQ(other.error().mCode, ErrorCode::OutOfRange);
    EXPECT_EQ(other.error().mMessage, "no Slider called `storeys`");
}

TEST(MoveSlider, ReturnsOutOfRangeForAValueThatIsNoFiniteNumber) {
    const std::string text = ReadTestRules("example.toml");
    for (const double value :
         {std::numeric_limits<double>::quiet_NaN(), std::numeric_limits<double>::infinity(),
          -std::numeric_limits<double>::infinity()}) {
        const Result<std::string> moved = MoveSlider(text, "lot_width", value);
        ASSERT_FALSE(moved.has_value());
        EXPECT_EQ(moved.error().mCode, ErrorCode::OutOfRange);
    }
}

TEST(MoveSlider, MovesASliderOfGruenderzeitQuickly) {
    // The pull request says how long it takes in a Release build. A test can't hold every build to
    // that, so it only prints the time.
    const std::string text = ReadTestRules("gruenderzeit.toml");
    constexpr int kMoves = 100;
    const auto start = std::chrono::steady_clock::now();
    for (int i = 0; i < kMoves; ++i) {
        const Result<std::string> moved = MoveSlider(text, "rear_share", (i % 21) * 5.0);
        ASSERT_TRUE(moved.has_value());
    }
    const auto spent =
        std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start) /
        kMoves;
    std::cout << std::format("Moving a Slider in gruenderzeit.toml takes {:.3f} ms\n",
                             spent.count());
}

// ---- Where a Slider belongs ---------------------------------------------------------------------

TEST(DistrictKindsUsing, FindsTheSlidersOfTheTestFiles) {
    const std::optional<RuleFile> example = Read(ReadTestRules("example.toml"));
    ASSERT_TRUE(example.has_value());
    // `rows` replaces `lots` and `Yard`, which use them.
    EXPECT_EQ(UsersOf(*example, "lot_width"), Names{"tenements"});
    EXPECT_EQ(UsersOf(*example, "rear_share"), Names{"tenements"});

    const std::optional<RuleFile> amenities = Read(ReadTestRules("amenities.toml"));
    ASSERT_TRUE(amenities.has_value());
    EXPECT_EQ(UsersOf(*amenities, "lot_width"), (Names{"tenements", "rows"}));

    // Through the choice `rear_building`.
    const std::optional<RuleFile> gruenderzeit = Read(ReadTestRules("gruenderzeit.toml"));
    ASSERT_TRUE(gruenderzeit.has_value());
    EXPECT_EQ(UsersOf(*gruenderzeit, "rear_share"), Names{"tenements"});

    // Through the choice `joined`.
    const std::optional<RuleFile> preIndustrial = Read(ReadTestRules("pre_industrial.toml"));
    ASSERT_TRUE(preIndustrial.has_value());
    EXPECT_EQ(UsersOf(*preIndustrial, "joined_share"), Names{"village"});
}

namespace {

// Each District Kind names the Slider `s`, in metres, or `p`, in percent, in one place. Those
// called `no_…` name it only where it doesn't count.
constexpr std::string_view kPlaces = R"(
format = 1
era = "Test"

[sliders]
s = { value = 10, min = 0, max = 20, step = 1, unit = "m", label = "S" }
p = { value = 50, min = 0, max = 100, step = 5, unit = "%", label = "P" }
unused = { value = 50, min = 0, max = 100, step = 5, unit = "%", label = "U" }

[belongs_when]
belongs = [{ when = "s > 10", share = 50 }]

[streets_name]
streets = { technique = "grid", width = "s" }

[lots_calculation]
lots = { technique = "strips", width = "s * 2" }

[lots_case]
lots = { technique = "strips", width = [{ when = "p > 10", do = 18 }, { do = 20 }] }

[amenity_when.amenities]
square = { where = "main_street", when = "s > 10" }

[amenity_size.amenities]
square = { where = "main_street", width = "s + 10" }

[amenity_tower.amenities]
church = { where = "square", tower_top = "p: spire | rest: onion" }

[storeys_chance.placement]
storeys = [{ chance = "p", do = 3 }, { do = 2 }]

[storeys_at_most.placement]
storeys_at_most = "s / 3"

[roof_shares.placement]
roof = "p: gabled | rest: hipped"

[roof_pitch_when.placement]
roof_pitch = [{ when = "s > 10", do = 1 }, { do = 0.5 }]

[wall_colour.buildings]
wall_colour = "p: cream | rest: ochre"

[window_width.buildings]
window_width = "s / 10"

[lot_cut.placement]
Lot = "back { s: Front | rest: Green }"

[lot_when.placement]
Lot = [{ when = "s > 10", do = "Front" }, { do = "Green" }]

[lot_chance.placement]
Lot = [{ chance = "p", do = "Front" }, { do = "Green" }]

[rule_through_rules.placement]
Yard = "Court"
Lot = "back { 10: Front | rest: Yard }"
Court = "back { s: Garage | rest: Green }"

[rule_choice.choices]
c = { per = "lot", from = "p: yes | rest: no" }
[rule_choice.placement]
Lot = [{ when = "c is yes", do = "Front" }, { do = "Green" }]

[side_choice.choices]
side = { per = "lot", from = "p: left | rest: right" }
[side_choice.placement]
Lot = "across from side { 10: Front | rest: Green }"

[choice_in_value.choices]
w = { per = "district", from = "p: 10 | rest: 12" }
[choice_in_value]
streets = { technique = "grid", width = "w" }

[street_wall.buildings]
StreetWall = "across { s: Window | rest: Plain }"

[courtyard_wall.buildings]
CourtyardWall = "across { s: Window | rest: Plain }"

[gable.buildings]
Gable = "across { s: Window | rest: Plain }"

[street_roof.buildings]
StreetRoof = "across { s: Window | rest: Plain }"

[courtyard_roof.buildings]
CourtyardRoof = [{ when = "s > 3", do = "Plain" }]

[building_through_rules.buildings]
StreetWall = "up { 4: Ground | rest: Plain }"
Ground = "across { s: Door | rest: Plain }"

[circle.placement]
Lot = "Yard"
Yard = [{ when = "lot.corner", do = "Lot" }, { do = "Court" }]
Court = [{ when = "lot.corner", do = "Yard" }, { do = "back { s: Front | rest: Green }" }]

[base]
belongs = [{ when = "s > 10", share = 50 }]
[taken_over]
based_on = "base"

[no_rule_unreached.placement]
Lot = "Front"
Stray = "back { s: Front | rest: Green }"
[no_rule_unreached.buildings]
Floor = "across { s: Window | rest: Plain }"

[no_choice_unnamed.choices]
c = { per = "lot", from = "p: yes | rest: no" }
[no_choice_unnamed.placement]
Lot = "Front"

[no_choice_in_unreached_rule.choices]
c = { per = "lot", from = "p: yes | rest: no" }
[no_choice_in_unreached_rule.placement]
Lot = "Front"
Stray = [{ when = "c is yes", do = "Front" }, { do = "Green" }]

[no_replaced_base]
belongs = [{ when = "s > 10", share = 50 }]
[no_replaced]
based_on = "no_replaced_base"
belongs = [{ when = "rank is village", share = 50 }]
)";

} // namespace

TEST(DistrictKindsUsing, FindsASliderInEachPlaceThatCounts) {
    const std::optional<RuleFile> file = Read(std::string(kPlaces));
    ASSERT_TRUE(file.has_value());
    EXPECT_EQ(UsersOf(*file, "s"), (Names{"belongs_when",
                                          "streets_name",
                                          "lots_calculation",
                                          "amenity_when",
                                          "amenity_size",
                                          "storeys_at_most",
                                          "roof_pitch_when",
                                          "window_width",
                                          "lot_cut",
                                          "lot_when",
                                          "rule_through_rules",
                                          "street_wall",
                                          "courtyard_wall",
                                          "gable",
                                          "street_roof",
                                          "courtyard_roof",
                                          "building_through_rules",
                                          "circle",
                                          "base",
                                          "taken_over",
                                          "no_replaced_base"}));
    EXPECT_EQ(UsersOf(*file, "p"),
              (Names{"lots_case", "amenity_tower", "storeys_chance", "roof_shares", "wall_colour",
                     "lot_chance", "rule_choice", "side_choice", "choice_in_value"}));
    EXPECT_EQ(UsersOf(*file, "unused"), Names{});
}

// ---- Whether a rule asks about the Region -------------------------------------------------------

TEST(AsksAboutRegion, SaysYesWhenSomethingThatCountsAsksAboutIt) {
    const std::optional<RuleFile> file =
        Read(FileWith("", "[town]\nbelongs = [{ when = \"region is north\", share = 50 }]\n"));
    ASSERT_TRUE(file.has_value());
    EXPECT_TRUE(AsksAboutRegion(*file));

    const std::optional<RuleFile> rule = Read(
        FileWith("", "[town.placement]\nLot = [{ when = \"not region is north\", do = \"Front\" }, "
                     "{ do = \"Green\" }]\n"));
    ASSERT_TRUE(rule.has_value());
    EXPECT_TRUE(AsksAboutRegion(*rule));
}

TEST(AsksAboutRegion, SaysNoWhenNothingAsksAboutIt) {
    for (const std::string_view name : kTestFiles) {
        const std::optional<RuleFile> file = Read(ReadTestRules(name));
        ASSERT_TRUE(file.has_value());
        EXPECT_FALSE(AsksAboutRegion(*file)) << name;
    }
}

TEST(AsksAboutRegion, SaysNoWhenOnlyARuleThatNothingReachesAsksAboutIt) {
    const std::optional<RuleFile> file = Read(FileWith(
        "", "[town.placement]\nLot = \"Front\"\nStray = [{ when = \"region is north\", do = "
            "\"Front\" }, { do = \"Green\" }]\n"));
    ASSERT_TRUE(file.has_value());
    EXPECT_FALSE(AsksAboutRegion(*file));
}
