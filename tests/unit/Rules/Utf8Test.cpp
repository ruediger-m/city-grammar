#include "Rules/Utf8.hpp"

#include <gtest/gtest.h>

#include <cstddef>
#include <string_view>
#include <vector>

using CityGrammar::Detail::CodePoints;
using CityGrammar::Detail::DecodeUtf8;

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
