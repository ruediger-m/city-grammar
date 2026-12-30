#include "Rules/Colours.hpp"
#include "Rules/Facts.hpp"
#include "Rules/Notation.hpp"
#include "Rules/RuleFile.hpp"
#include "Rules/Sliders.hpp"
#include "Rules/Tokens.hpp"

#include <CityGrammar/Result.hpp>
#include <CityGrammar/RuleFiles.hpp>

#include <gtest/gtest.h>

#include <algorithm>
#include <cstddef>
#include <format>
#include <fstream>
#include <iterator>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

// The guide to Rule Files, docs/rule-files.md: it has every name that a Rule File can use, as code
// in backticks, no name in the first column of a table that the program doesn't know, examples
// that the program reads as they say, and a first change that works on the file that ships.
//
// A block of the guide marked `toml` is a whole Rule File, unless an HTML comment on the line
// before it says which part of a file it is, such as `<!-- in: placement -->`: then it goes into
// the frame of that part (Frame). A block that shows a mistake says so in the same comment, with
// the message: `<!-- in: placement; mistake: the message -->`, and the line after the block shows
// the message to the reader as `Message: the message`.

using CityGrammar::BuiltInRuleFile;
using CityGrammar::BuiltInRuleFiles;
using CityGrammar::Result;
using CityGrammar::Detail::AmenityNames;
using CityGrammar::Detail::CasesOf;
using CityGrammar::Detail::Colours;
using CityGrammar::Detail::DistrictKind;
using CityGrammar::Detail::Fact;
using CityGrammar::Detail::Facts;
using CityGrammar::Detail::KeysAndWords;
using CityGrammar::Detail::KeysOrWords;
using CityGrammar::Detail::KeywordNames;
using CityGrammar::Detail::NamedColour;
using CityGrammar::Detail::PlainWord;
using CityGrammar::Detail::ReadRuleFile;
using CityGrammar::Detail::RoofNames;
using CityGrammar::Detail::RuleFile;
using CityGrammar::Detail::Section;
using CityGrammar::Detail::Shape;
using CityGrammar::Detail::Shapes;
using CityGrammar::Detail::SideWords;
using CityGrammar::Detail::StartRules;
using CityGrammar::Detail::Technique;
using CityGrammar::Detail::TechniqueValue;
using CityGrammar::Detail::TowerTopNames;

namespace {

constexpr std::string_view kGuide = "docs/rule-files.md";

// The text of the file at `path`, with its line ends as LF, so that a checkout with CRLF reads the
// same.
std::string TextOf(const std::string& path) {
    std::ifstream file(path, std::ios::binary);
    EXPECT_TRUE(file.good()) << path;
    std::string text{std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
    std::erase(text, '\r');
    return text;
}

std::string GuideText() {
    return TextOf(CITY_GRAMMAR_DOCS "/rule-files.md");
}

std::string_view Trimmed(std::string_view text) {
    const std::size_t first = text.find_first_not_of(" \t");
    if (first == std::string_view::npos) {
        return {};
    }
    const std::size_t last = text.find_last_not_of(" \t");
    return text.substr(first, last - first + 1);
}

// The texts between pairs of backticks in `line`.
std::vector<std::string> CodeSpansOf(std::string_view line) {
    std::vector<std::string> spans;
    std::size_t at = 0;
    while (true) {
        const std::size_t open = line.find('`', at);
        if (open == std::string_view::npos) {
            break;
        }
        const std::size_t close = line.find('`', open + 1);
        if (close == std::string_view::npos) {
            break;
        }
        spans.emplace_back(line.substr(open + 1, close - open - 1));
        at = close + 1;
    }
    return spans;
}

// A fenced block of code in the guide.
struct Block {
    // What follows the opening fence, such as "toml".
    std::string mLanguage = {};
    // Its lines, each with its line end.
    std::string mText = {};
    // The line of the guide where its text starts, counted from 1.
    std::size_t mLine = 0;
    // The text of the HTML comment on the line before its fence, without `<!--` and `-->`, or
    // empty.
    std::string mComment = {};
    // The first line after its closing fence that isn't empty.
    std::string mAfter = {};
};

// A name in backticks in the first column of a table.
struct TableName {
    std::string mName = {};
    std::size_t mLine = 0;
};

// What the checks need of the guide.
struct Guide {
    // The texts in backticks outside blocks and HTML comments, which the reader sees as code.
    std::set<std::string> mCodeSpans = {};
    std::vector<TableName> mFirstColumn = {};
    std::vector<Block> mBlocks = {};
    // The lines of the section "A first change", without its heading.
    std::vector<std::string> mFirstChange = {};
};

bool IsComment(std::string_view line) {
    return line.starts_with("<!--") && line.ends_with("-->");
}

// Whether `line` separates the head of a table from its rows, such as "|---|---|".
bool IsTableSeparator(std::string_view line) {
    return line.starts_with('|') && line.find('-') != std::string_view::npos &&
           line.find_first_not_of("|-: ") == std::string_view::npos;
}

Guide Parse(std::string_view text) {
    std::vector<std::string_view> lines;
    for (std::size_t start = 0; start < text.size();) {
        const std::size_t end = text.find('\n', start);
        const std::size_t stop = end == std::string_view::npos ? text.size() : end;
        lines.push_back(text.substr(start, stop - start));
        start = stop + 1;
    }
    Guide guide;
    bool inTableRows = false;
    std::string_view section;
    for (std::size_t i = 0; i < lines.size(); ++i) {
        const std::string_view line = lines[i];
        if (line.starts_with("```")) {
            Block block{.mLanguage = std::string(Trimmed(line.substr(3))), .mLine = i + 2};
            if (i > 0 && IsComment(Trimmed(lines[i - 1]))) {
                const std::string_view comment = Trimmed(lines[i - 1]);
                block.mComment = Trimmed(comment.substr(4, comment.size() - 7));
            }
            std::size_t j = i + 1;
            for (; j < lines.size() && !lines[j].starts_with("```"); ++j) {
                block.mText += std::string(lines[j]) + "\n";
            }
            for (std::size_t k = j + 1; k < lines.size(); ++k) {
                if (!Trimmed(lines[k]).empty()) {
                    block.mAfter = lines[k];
                    break;
                }
            }
            guide.mBlocks.push_back(std::move(block));
            i = j;
            inTableRows = false;
            continue;
        }
        if (line.starts_with("## ")) {
            section = line.substr(3);
        } else if (section == "A first change") {
            guide.mFirstChange.emplace_back(line);
        }
        if (IsComment(Trimmed(line))) {
            continue;
        }
        for (std::string& span : CodeSpansOf(line)) {
            guide.mCodeSpans.insert(std::move(span));
        }
        if (IsTableSeparator(line)) {
            inTableRows = true;
            continue;
        }
        if (!line.starts_with('|')) {
            inTableRows = false;
            continue;
        }
        if (inTableRows) {
            const std::size_t end = line.find('|', 1);
            for (std::string& span : CodeSpansOf(line.substr(1, end - 1))) {
                guide.mFirstColumn.push_back({.mName = std::move(span), .mLine = i + 1});
            }
        }
    }
    return guide;
}

// A name that the guide must have, what it is, and where in the guide it belongs.
struct Wanted {
    std::string mName = {};
    std::string mWhat = {};
    std::string mWhere = {};
};

// Adds each of `names` to `wanted`.
template <class Names>
void AddAll(std::vector<Wanted>& wanted, const Names& names, std::string_view what,
            std::string_view where) {
    for (const auto& name : names) {
        wanted.push_back(
            {.mName = std::string(name), .mWhat = std::string(what), .mWhere = std::string(where)});
    }
}

// The techniques of `streets` and `lots` in the Rule Files that ship, and their values. The code
// has no list of them yet, so they come from what those files use.
void AddTechniques(std::vector<Wanted>& wanted) {
    for (const BuiltInRuleFile& builtIn : BuiltInRuleFiles()) {
        const Result<RuleFile> file = ReadRuleFile(builtIn.mText);
        if (!file.has_value()) {
            ADD_FAILURE() << builtIn.mEra << ": " << file.error().mMessage;
            continue;
        }
        for (const DistrictKind& kind : file.value().mDistrictKinds) {
            for (const auto& [technique, section] :
                 {std::pair{&kind.mStreets, "streets"}, std::pair{&kind.mLots, "lots"}}) {
                if (!technique->has_value()) {
                    continue;
                }
                const std::optional<std::string_view> name =
                    PlainWord(CasesOf(**technique, "technique"));
                const std::string of =
                    name.has_value() ? std::format("`{}`", *name) : std::format("`{}`", section);
                if (name.has_value()) {
                    wanted.push_back(
                        {.mName = std::string(*name),
                         .mWhat = std::format("a technique of `{}` in {}", section, builtIn.mEra),
                         .mWhere = "the table of techniques in \"Tables of names\""});
                }
                for (const TechniqueValue& value : (*technique)->mValues) {
                    wanted.push_back({.mName = value.mKey,
                                      .mWhat = std::format("a value of {} in {}", of, builtIn.mEra),
                                      .mWhere =
                                          "the table of the values of techniques in \"Tables of "
                                          "names\""});
                }
            }
        }
    }
}

// Every name that a Rule File can use, from the code and, for techniques, the Rule Files that ship.
std::vector<Wanted> WantedNames() {
    std::vector<Wanted> wanted;
    for (const Fact& fact : Facts()) {
        wanted.push_back({.mName = std::string(fact.mName),
                          .mWhat = "a fact",
                          .mWhere = "the table of facts in \"Tables of names\""});
        AddAll(wanted, fact.mWords, std::format("a word of the fact `{}`", fact.mName),
               std::format("the row of `{}` in the table of facts", fact.mName));
    }
    std::vector<std::string_view> shapes;
    std::ranges::transform(Shapes(), std::back_inserter(shapes), &Shape::mName);
    AddAll(wanted, shapes, "a Shape", "the table of Shapes in \"Tables of names\"");
    std::vector<std::string_view> colours;
    std::ranges::transform(Colours(), std::back_inserter(colours), &NamedColour::mName);
    AddAll(wanted, colours, "a colour", "a table of colours in \"Tables of names\", with its hex");
    AddAll(wanted, AmenityNames(), "an Amenity", "the table of Amenities in \"Tables of names\"");
    AddAll(wanted, RoofNames(), "a roof", "the table of roofs in \"Tables of names\"");
    AddAll(wanted, TowerTopNames(), "a tower top",
           "the table of tower tops in \"Tables of names\"");
    AddAll(wanted, KeywordNames(), "a word of the notation",
           "\"Words of the notation\" in \"Tables of names\", and \"The notation of the rules\"");
    AddAll(wanted, SideWords(), "a side after `from`",
           "\"`from` and a side\" in \"The notation of the rules\"");
    AddAll(wanted, StartRules(Section::Placement), "the rule that Placement starts from",
           "the part about `placement` in \"How a file is built up\"");
    AddAll(wanted, StartRules(Section::Buildings), "a rule that Buildings starts from",
           "the part about `buildings` in \"How a file is built up\"");
    for (const KeysOrWords& list : KeysAndWords()) {
        AddAll(wanted, list.mNames, std::format("a name of {}", list.mWhere),
               "its part of \"How a file is built up\", or its table in \"Tables of names\"");
    }
    AddTechniques(wanted);
    return wanted;
}

// What the guide lacks of WantedNames(), each as a message that says where it belongs.
std::vector<std::string> MissingNames(const Guide& guide) {
    std::vector<std::string> missing;
    std::set<std::string> said;
    for (const Wanted& name : WantedNames()) {
        if (!guide.mCodeSpans.contains(name.mName) && said.insert(name.mName).second) {
            missing.push_back(std::format("{} lacks `{}`, {}. Add it in backticks to {}.", kGuide,
                                          name.mName, name.mWhat, name.mWhere));
        }
    }
    return missing;
}

// The names in the first column of the guide's tables that the program doesn't know. A name of
// several words, such as `at least`, is known when each of its words is.
std::vector<std::string> UnknownNames(const Guide& guide) {
    std::set<std::string> known;
    for (const Wanted& name : WantedNames()) {
        known.insert(name.mName);
    }
    std::vector<std::string> unknown;
    for (const TableName& name : guide.mFirstColumn) {
        bool allKnown = true;
        std::size_t start = 0;
        while (start <= name.mName.size()) {
            const std::size_t end = std::min(name.mName.find(' ', start), name.mName.size());
            allKnown = allKnown && known.contains(name.mName.substr(start, end - start));
            start = end + 1;
        }
        if (!allKnown) {
            unknown.push_back(std::format("{}:{}: `{}` stands in the first column of a table, but "
                                          "the program knows no such name. Take it out, or spell "
                                          "it as the code does.",
                                          kGuide, name.mLine, name.mName));
        }
    }
    return unknown;
}

constexpr std::string_view kTop = R"(format = 1
era = "Example"

[sliders]
rear_share = { value = 50, min = 0, max = 100, step = 5, unit = "%", label = "Rear buildings" }
lot_width  = { value = 18, min = 12, max = 30, step = 0.5, unit = "m", label = "Lot width" }
)";

constexpr std::string_view kChoices = R"(
[example.choices]
use        = { per = "lot", from = "80%: farm | 20%: cottage" }
house_side = { per = "lot", from = "50%: left | 50%: right" }
floors     = { per = "lot", from = "50%: 3 | 50%: 4" }
width      = { per = "building", from = "50%: 10 | 50%: 12" }
shutters   = { per = "building", from = "45%: yes | 55%: no" }
)";

// The text that a block of the part `frame` goes into, before the block, or none for a frame the
// test doesn't know. The frames of the sections have the Sliders `rear_share` and `lot_width` and
// the choices of kChoices, which their examples may use.
std::optional<std::string> Frame(std::string_view frame) {
    if (frame.empty()) {
        return std::string();
    }
    if (frame == "sliders") {
        return std::string(kTop);
    }
    if (frame == "district_kind") {
        return std::format("{}\n[example]\n", kTop);
    }
    if (frame == "choices") {
        return std::format("{}\n[example.choices]\n", kTop);
    }
    for (const std::string_view section :
         {"streets", "lots", "placement", "buildings", "amenities"}) {
        if (frame == section) {
            return std::format("{}{}\n[example.{}]\n", kTop, kChoices, section);
        }
    }
    return std::nullopt;
}

// The part of the file and the message of a block's comment, such as "placement" and the message
// in `in: placement; mistake: the message`.
struct Marks {
    std::string mIn = {};
    std::optional<std::string> mMistake = {};
};

Marks MarksOf(std::string_view comment) {
    Marks marks;
    constexpr std::string_view kIn = "in: ";
    constexpr std::string_view kMistake = "mistake: ";
    const std::size_t mistake = comment.find(kMistake);
    if (mistake != std::string_view::npos) {
        marks.mMistake = std::string(comment.substr(mistake + kMistake.size()));
        comment = comment.substr(0, mistake);
    }
    if (comment.starts_with(kIn)) {
        marks.mIn = Trimmed(comment.substr(kIn.size()));
        if (marks.mIn.ends_with(';')) {
            marks.mIn.pop_back();
        }
    }
    return marks;
}

std::size_t LinesIn(std::string_view text) {
    return static_cast<std::size_t>(std::ranges::count(text, '\n'));
}

// What is wrong with the blocks of the guide marked `toml`: one that the program doesn't read as
// its comment says. Sets `checked` to how many it read.
std::vector<std::string> WrongExamples(const Guide& guide, std::size_t& checked) {
    std::vector<std::string> wrong;
    checked = 0;
    for (const Block& block : guide.mBlocks) {
        if (block.mLanguage != "toml") {
            continue;
        }
        const Marks marks = MarksOf(block.mComment);
        const std::optional<std::string> frame = Frame(marks.mIn);
        if (!frame.has_value()) {
            wrong.push_back(
                std::format("{}:{}: no frame called `{}`", kGuide, block.mLine, marks.mIn));
            continue;
        }
        ++checked;
        const Result<RuleFile> read = ReadRuleFile(*frame + block.mText);
        if (!marks.mMistake.has_value()) {
            if (!read.has_value()) {
                const std::size_t line = block.mLine +
                                         static_cast<std::size_t>(read.error().mLine) -
                                         LinesIn(*frame) - 1;
                wrong.push_back(std::format("{}:{}: the example has a mistake at its key `{}`: {}",
                                            kGuide, line, read.error().mKeyPath,
                                            read.error().mMessage));
            }
            continue;
        }
        if (read.has_value()) {
            wrong.push_back(std::format("{}:{}: the example of a mistake reads without one", kGuide,
                                        block.mLine));
        } else if (read.error().mMessage != *marks.mMistake) {
            wrong.push_back(
                std::format("{}:{}: the program says\n  {}\nwhere the comment says\n  {}", kGuide,
                            block.mLine, read.error().mMessage, *marks.mMistake));
        }
        if (block.mAfter != "Message: " + *marks.mMistake) {
            wrong.push_back(std::format("{}:{}: the line after the example of a mistake must be "
                                        "\"Message: {}\"",
                                        kGuide, block.mLine, *marks.mMistake));
        }
    }
    return wrong;
}

// Replaces every `from` in `text` by `to`.
std::string ReplacedAll(std::string text, std::string_view from, std::string_view to) {
    for (std::size_t at = text.find(from); at != std::string::npos;
         at = text.find(from, at + to.size())) {
        text.replace(at, from.size(), to);
    }
    return text;
}

bool AnyMentions(const std::vector<std::string>& messages, std::string_view text) {
    return std::ranges::any_of(messages, [text](const std::string& message) {
        return message.find(text) != std::string::npos;
    });
}

} // namespace

TEST(RuleFileGuide, HasEveryNameThatARuleFileCanUse) {
    const Guide guide = Parse(GuideText());
    // The names come from the code, so a list that comes back empty would pass unseen.
    EXPECT_GT(WantedNames().size(), 300U);
    for (const std::string& missing : MissingNames(guide)) {
        ADD_FAILURE() << missing;
    }
}

TEST(RuleFileGuide, MissesANameOfEachKindWhenItIsTakenOut) {
    const std::string text = GuideText();
    ASSERT_TRUE(MissingNames(Parse(text)).empty());
    // A fact, a word of a fact, a Shape, a colour, keys of RuleFile.cpp, an Amenity, a keyword, a
    // side, a rule to start from, a technique and one of its values.
    for (const std::string_view name :
         {"lot.corner", "middle_sized_town", "Gateway", "anthracite", "window_sill", "tower_top",
          "rain_basin", "repeat", "paired_side", "CourtyardRoof", "whole_block", "row_distance"}) {
        SCOPED_TRACE(name);
        const std::string copy =
            ReplacedAll(text, std::format("`{}`", name), std::format("'{}'", name));
        EXPECT_TRUE(AnyMentions(MissingNames(Parse(copy)), std::format("lacks `{}`", name)));
    }
}

TEST(RuleFileGuide, HasNoNameInATableThatTheProgramDoesNotKnow) {
    const Guide guide = Parse(GuideText());
    EXPECT_GT(guide.mFirstColumn.size(), 150U);
    for (const std::string& unknown : UnknownNames(guide)) {
        ADD_FAILURE() << unknown;
    }
}

TEST(RuleFileGuide, FindsANameInATableThatTheProgramDoesNotKnow) {
    std::string text = GuideText();
    ASSERT_TRUE(UnknownNames(Parse(text)).empty());
    const std::string row = "| `building.storeys` |";
    const std::size_t at = text.find(row);
    ASSERT_NE(at, std::string::npos);
    text.insert(at, "| `building.colour` | Gone. | words | Buildings |\n");
    EXPECT_TRUE(AnyMentions(UnknownNames(Parse(text)), "`building.colour`"));
    EXPECT_TRUE(
        AnyMentions(UnknownNames(Parse("| A | B |\n|---|---|\n| `at most` | C |\n")), "`at most`"));
}

TEST(RuleFileGuide, HasExamplesThatTheProgramReadsAsTheySay) {
    const Guide guide = Parse(GuideText());
    std::size_t checked = 0;
    for (const std::string& wrong : WrongExamples(guide, checked)) {
        ADD_FAILURE() << wrong;
    }
    std::size_t mistakes = 0;
    for (const Block& block : guide.mBlocks) {
        mistakes += block.mLanguage == "toml" && MarksOf(block.mComment).mMistake.has_value();
    }
    EXPECT_GT(checked, 30U);
    // The section of mistakes has at least eight.
    EXPECT_GE(mistakes, 8U);
}

TEST(RuleFileGuide, FindsAnExampleThatIsWrongOrSaysTheWrongMessage) {
    std::size_t checked = 0;
    const auto wrongOf = [&checked](std::string_view text) {
        return WrongExamples(Parse(text), checked);
    };
    EXPECT_TRUE(wrongOf("<!-- in: placement -->\n```toml\nLot = \"Front\"\n```\n").empty());
    EXPECT_TRUE(AnyMentions(wrongOf("<!-- in: placement -->\n```toml\nLot = \"Frnt\"\n```\n"),
                            "no shape called `Frnt`"));
    EXPECT_TRUE(AnyMentions(wrongOf("<!-- in: placement; mistake: no shape called `Frnt` -->\n"
                                    "```toml\nLot = \"Front\"\n```\n"),
                            "reads without one"));
    EXPECT_TRUE(AnyMentions(wrongOf("<!-- in: placement; mistake: something else -->\n"
                                    "```toml\nLot = \"Frnt\"\n```\n\nMessage: something else\n"),
                            "the program says"));
    EXPECT_TRUE(AnyMentions(wrongOf("<!-- in: placement; mistake: no shape called `Frnt`. Did you "
                                    "mean `Front`? -->\n```toml\nLot = \"Frnt\"\n```\n"),
                            "the line after the example"));
    EXPECT_TRUE(AnyMentions(wrongOf("<!-- in: nowhere -->\n```toml\nLot = 1\n```\n"),
                            "no frame called `nowhere`"));
}

TEST(RuleFileGuide, MakesItsFirstChangeInTheFileThatShips) {
    const Guide guide = Parse(GuideText());
    std::string file;
    std::vector<std::string> lines;
    std::size_t steps = 0;
    for (const std::string& line : guide.mFirstChange) {
        steps += line.size() > 2 && line[0] >= '1' && line[0] <= '9' && line[1] == '.';
        for (const std::string& span : CodeSpansOf(line)) {
            if (span.ends_with(".toml") && file.empty()) {
                file = span;
            } else if (span.find(" = ") != std::string::npos) {
                lines.push_back(span);
            }
        }
    }
    EXPECT_LE(steps, 5U);
    ASSERT_TRUE(file.starts_with("rules/")) << file;
    ASSERT_EQ(lines.size(), 2U) << "the first change has the line before and the line after it";
    const std::string text = TextOf(std::string(CITY_GRAMMAR_RULES "/") + file.substr(6));
    ASSERT_TRUE(ReadRuleFile(text).has_value());
    const std::string before = "\n" + lines[0] + "\n";
    const std::size_t at = text.find(before);
    ASSERT_NE(at, std::string::npos) << "no line " << lines[0] << " in " << file;
    EXPECT_EQ(text.find(before, at + 1), std::string::npos) << lines[0] << " stands twice";
    std::string changed = text;
    changed.replace(at, before.size(), "\n" + lines[1] + "\n");
    const Result<RuleFile> read = ReadRuleFile(changed);
    ASSERT_TRUE(read.has_value()) << read.error().mMessage << " at line " << read.error().mLine;
    EXPECT_NE(changed, text);
}
