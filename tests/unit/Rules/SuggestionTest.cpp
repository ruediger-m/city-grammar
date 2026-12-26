#include "Rules/Suggestion.hpp"

#include "Rules/Utf8.hpp"

#include <gtest/gtest.h>

#include <array>
#include <cstddef>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

using CityGrammar::Detail::CodePoints;
using CityGrammar::Detail::DecodeUtf8;
using CityGrammar::Detail::EditDistance;
using CityGrammar::Detail::SuggestName;

TEST(DecodeUtf8, CountsCodePointsNotBytes) {
    const CodePoints decoded = DecodeUtf8("Frönt");
    EXPECT_TRUE(decoded.mValid);
    EXPECT_EQ(decoded.mCodePoints, (std::vector<char32_t>{U'F', U'r', U'ö', U'n', U't'}));
    EXPECT_EQ(decoded.mByteOffsets, (std::vector<std::size_t>{0, 1, 2, 4, 5, 6}));
}

TEST(DecodeUtf8, StopsAtTheFirstByteThatIsNotUtf8) {
    // A lead byte without its continuation, a lone continuation byte, an overlong form of `/`, a
    // surrogate, and a value above U+10FFFF.
    for (const std::string_view bad :
         {std::string_view("ab\xC3"), std::string_view("ab\x80"), std::string_view("ab\xC0\xAF"),
          std::string_view("ab\xED\xA0\x80"), std::string_view("ab\xF4\x90\x80\x80")}) {
        const CodePoints decoded = DecodeUtf8(bad);
        EXPECT_FALSE(decoded.mValid) << bad.size();
        EXPECT_EQ(decoded.mCodePoints.size(), 2U);
        EXPECT_EQ(decoded.mByteOffsets.back(), 2U);
    }
    const CodePoints largest = DecodeUtf8("\xF4\x8F\xBF\xBF");
    EXPECT_TRUE(largest.mValid);
    EXPECT_EQ(largest.mCodePoints, std::vector<char32_t>{U'\U0010FFFF'});
}

TEST(EditDistance, CountsEditsAndSwapsOfNeighbours) {
    EXPECT_EQ(EditDistance("Yard", "Yard", 2), 0U);
    EXPECT_EQ(EditDistance("Yrad", "Yard", 2), 1U);
    EXPECT_EQ(EditDistance("street.widht", "street.width", 2), 1U);
    EXPECT_EQ(EditDistance("Front", "Frönt", 2), 1U);
    EXPECT_EQ(EditDistance("Gren", "Green", 2), 1U);
    EXPECT_EQ(EditDistance("Grean", "Green", 2), 1U);
    EXPECT_EQ(EditDistance("ca", "abc", 3), 3U);
    // Beyond the limit, every distance is the limit plus 1.
    EXPECT_EQ(EditDistance("Garage", "Green", 2), 3U);
    EXPECT_EQ(EditDistance("a", "abcdef", 2), 3U);
}

TEST(EditDistance, StaysFastForLongTexts) {
    const std::string first(100'000, 'a');
    std::string second = first;
    second[50'000] = 'b';
    EXPECT_EQ(EditDistance(first, second, 2), 1U);
}

TEST(SuggestName, SuggestsTheNearestCandidate) {
    const std::array<std::string_view, 3> candidates = {"Front", "Yard", "Green"};
    EXPECT_EQ(SuggestName("Yrad", candidates), "Yard");
    EXPECT_EQ(SuggestName("Gren", candidates), "Green");
    EXPECT_EQ(SuggestName("Courtyard", candidates), std::nullopt);
}

TEST(SuggestName, BreaksTiesByTheFirstInByteOrder) {
    const std::array<std::string_view, 3> candidates = {"cart", "bart", "dart"};
    EXPECT_EQ(SuggestName("art", candidates), "bart");
    const std::array<std::string_view, 2> nearer = {"bart", "tart"};
    EXPECT_EQ(SuggestName("tar", nearer), "tart");
}

TEST(SuggestName, NeedsADistanceOfAtMostTwoAndLessThanTheNameLength) {
    const std::array<std::string_view, 1> abcde = {"abcde"};
    EXPECT_EQ(SuggestName("abc", abcde), "abcde");
    EXPECT_EQ(SuggestName("ab", abcde), std::nullopt);
    // Distance 2 from a name of 2 code points: everything could be replaced.
    const std::array<std::string_view, 1> xy = {"xy"};
    EXPECT_EQ(SuggestName("ab", xy), std::nullopt);
    const std::array<std::string_view, 1> ay = {"ay"};
    EXPECT_EQ(SuggestName("ab", ay), "ay");
    // The length is counted in code points: "ö" alone is one, and so has no suggestion at 1.
    const std::array<std::string_view, 1> o = {"o"};
    EXPECT_EQ(SuggestName("ö", o), std::nullopt);
    EXPECT_EQ(SuggestName("öa", std::array<std::string_view, 1>{"oa"}), "oa");
}
