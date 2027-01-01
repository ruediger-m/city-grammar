#include "Rules/Utf8.hpp"

#include <CityGrammar/RuleFiles.hpp>

#include <gtest/gtest.h>

#include <algorithm>
#include <cstddef>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <string_view>

// The prompt that has an AI agent write a Rule File, built into the library from
// docs/rule-file-prompt.md.

using CityGrammar::BuiltInRuleFile;
using CityGrammar::BuiltInRuleFiles;
using CityGrammar::RuleFilePrompt;
using CityGrammar::Detail::DecodeUtf8;

namespace {

// `bytes` with each CR LF as LF, as the library builds the prompt in.
std::string WithLfLineEnds(std::string_view bytes) {
    std::string text;
    for (std::size_t i = 0; i < bytes.size(); ++i) {
        if (bytes[i] != '\r' || i + 1 == bytes.size() || bytes[i + 1] != '\n') {
            text += bytes[i];
        }
    }
    return text;
}

// The text of the file `name` in docs/, with each CR LF as LF.
std::string DocsFileWithLfLineEnds(std::string_view name) {
    const std::filesystem::path path = std::filesystem::path(CITY_GRAMMAR_DOCS) / name;
    std::ifstream file(path, std::ios::binary);
    EXPECT_TRUE(file.good()) << path;
    return WithLfLineEnds(
        std::string{std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()});
}

} // namespace

TEST(RuleFilePrompt, IsTheFileInDocsWithLfLineEndsToTheLastByte) {
    const std::string file = DocsFileWithLfLineEnds("rule-file-prompt.md");
    ASSERT_FALSE(file.empty());
    EXPECT_EQ(RuleFilePrompt().size(), file.size());
    EXPECT_TRUE(RuleFilePrompt() == file);
}

TEST(RuleFilePrompt, HasNoCarriageReturnAndNoZeroByteAndIsValidUtf8) {
    const std::string_view prompt = RuleFilePrompt();
    // Longer than a string literal may be in some compilers, which is why it is built in as bytes.
    EXPECT_GT(prompt.size(), 70'000U);
    EXPECT_EQ(prompt.find('\r'), std::string_view::npos);
    EXPECT_EQ(prompt.find('\0'), std::string_view::npos);
    EXPECT_TRUE(DecodeUtf8(prompt).mValid);
}

TEST(RuleFilePrompt, HasEveryHeadingOfTheGuideTwoLevelsLower) {
    const std::string_view prompt = RuleFilePrompt();
    ASSERT_NE(prompt.find("\n## The guide to Rule Files\n"), std::string_view::npos);
    const std::string guide = DocsFileWithLfLineEnds("rule-files.md");
    std::size_t headings = 0;
    bool inBlock = false;
    std::size_t start = 0;
    while (start < guide.size()) {
        const std::size_t end = std::min(guide.find('\n', start), guide.size());
        const std::string_view line = std::string_view(guide).substr(start, end - start);
        if (line.starts_with("```")) {
            inBlock = !inBlock;
        } else if (!inBlock && line.starts_with('#')) {
            SCOPED_TRACE(line);
            EXPECT_NE(prompt.find("\n##" + std::string(line) + "\n"), std::string_view::npos);
            ++headings;
        }
        start = end + 1;
    }
    EXPECT_GE(headings, 10U);
}

TEST(RuleFilePrompt, HasTheRuleFileOfThePreIndustrialEraInATomlBlock) {
    const auto preIndustrial =
        std::ranges::find(BuiltInRuleFiles(), "Pre-industrial", &BuiltInRuleFile::mEra);
    ASSERT_NE(preIndustrial, BuiltInRuleFiles().end());
    // The Rule File is built in byte for byte, so on a checkout with Windows line ends its text
    // has CR LF where the prompt has LF.
    const std::string block = "\n```toml\n" + WithLfLineEnds(preIndustrial->mText);
    EXPECT_NE(RuleFilePrompt().find(block), std::string_view::npos);
}
