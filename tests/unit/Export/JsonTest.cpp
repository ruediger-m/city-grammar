#include "unit/Export/Json.hpp"

#include <gtest/gtest.h>

#include <optional>
#include <string_view>

namespace {

Json::Value Parse(std::string_view text) {
    Json::Parser parser(text);
    std::optional<Json::Value> value = parser.ParseValue();
    EXPECT_TRUE(value.has_value()) << parser.Error();
    return value.value_or(Json::Value{});
}

TEST(Json, ReadsEscapesAndKeepsTheTextOfNumbers) {
    const Json::Value value = Parse(R"({"a":"q\"b\\n\nu\u00fc\ud83c\udfe0","b":[2,2.0,-1e3]})");
    const Json::Value* text = value.Find("a");
    const Json::Value* list = value.Find("b");
    ASSERT_NE(text, nullptr);
    ASSERT_NE(list, nullptr);
    ASSERT_EQ(list->mItems.size(), 3U);
    EXPECT_EQ(text->mText, "q\"b\\n\nu\xc3\xbc\xf0\x9f\x8f\xa0");
    const auto& numbers = list->mItems;
    EXPECT_TRUE(numbers[0].IsWhole());
    EXPECT_FALSE(numbers[1].IsWhole());
    EXPECT_EQ(numbers[2].mNumber, -1000.0);
    EXPECT_EQ(Json::Write(value), R"({"a":"q\"b\\n\u000au)"
                                  "\xc3\xbc\xf0\x9f\x8f\xa0"
                                  R"(","b":[2,2.0,-1e3]})");
}

TEST(Json, RejectsWhatIsNotJson) {
    for (const std::string_view text :
         {"{", R"({"a"})", "[1,]", "01", "1.", "-", "\"\x01\"", R"("\ud800")", "nope", "{1:2}"}) {
        Json::Parser parser(text);
        const std::optional<Json::Value> value = parser.ParseValue();
        EXPECT_TRUE(!value || parser.At() != text.size()) << text;
    }
}

} // namespace
