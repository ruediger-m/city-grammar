#pragma once

#include "Rules/CompleteRuleFile.hpp"
#include "Rules/RuleFile.hpp"
#include "Rules/Sliders.hpp"

#include <charconv>
#include <cstddef>
#include <format>
#include <map>
#include <optional>
#include <regex>
#include <set>
#include <string>
#include <string_view>
#include <vector>

// Edits of a Rule File, one line at a time: each number, each share, each Slider and each word of
// a key changed, for the tests of what an edit keeps (#396).

namespace CityGrammar::Testing {

/// The lines of `text`, without their line ends.
inline std::vector<std::string> LinesOf(std::string_view text) {
    std::vector<std::string> lines;
    std::size_t start = 0;
    while (start <= text.size()) {
        const std::size_t end = text.find('\n', start);
        if (end == std::string_view::npos) {
            lines.emplace_back(text.substr(start));
            break;
        }
        lines.emplace_back(text.substr(start, end - start));
        start = end + 1;
    }
    return lines;
}

/// `lines` joined by line ends again.
inline std::string Joined(const std::vector<std::string>& lines) {
    std::string text;
    for (std::size_t i = 0; i < lines.size(); ++i) {
        text += lines[i];
        if (i + 1 < lines.size()) {
            text += '\n';
        }
    }
    return text;
}

/// The part of `line` before a comment: before the first `#` outside quotes.
inline std::string_view CodeOf(std::string_view line) {
    bool quoted = false;
    for (std::size_t i = 0; i < line.size(); ++i) {
        if (line[i] == '"') {
            quoted = !quoted;
        } else if (line[i] == '#' && !quoted) {
            return line.substr(0, i);
        }
    }
    return line;
}

/// The key of `line`, the name before its first `=`, if it has one.
inline std::optional<std::string> KeyOf(std::string_view line) {
    static const std::regex kKey(R"(^\s*([A-Za-z_][A-Za-z0-9_]*)\s*=)");
    std::match_results<std::string_view::const_iterator> match;
    if (!std::regex_search(line.begin(), line.end(), match, kKey)) {
        return std::nullopt;
    }
    return match[1].str();
}

/// The words that a key stands with in some Rule Files, as `key = "word"`, by key, each once.
using Vocabulary = std::map<std::string, std::set<std::string>>;

/// The words of `texts`, as Vocabulary says.
inline Vocabulary VocabularyOf(const std::vector<std::string>& texts) {
    static const std::regex kWord(R"(([A-Za-z_][A-Za-z0-9_]*)\s*=\s*"([A-Za-z_][A-Za-z0-9_]*)\")");
    Vocabulary words;
    for (const std::string& text : texts) {
        for (const std::string& line : LinesOf(text)) {
            const std::string code(CodeOf(line));
            for (auto it = std::sregex_iterator(code.begin(), code.end(), kWord);
                 it != std::sregex_iterator(); ++it) {
                words[(*it)[1].str()].insert((*it)[2].str());
            }
        }
    }
    return words;
}

/// A number as a Rule File writes it, without zeros at the end.
inline std::string NumberText(double number) {
    std::string text = std::format("{:.2f}", number);
    while (text.back() == '0') {
        text.pop_back();
    }
    if (text.back() == '.') {
        text.pop_back();
    }
    return text;
}

/// The texts that line `index` of `text` can be edited into, best first: each with the line
/// changed and the rest as it was. A line of `[sliders]` moves its Slider by a step; a line with
/// shares moves 5 percent from one to the next; one with a number changes its first number; one
/// with a word of a key takes another word that the key stands with in `words`; any other text of
/// a key becomes one case with the chance 100. Comments, empty lines and the headers of tables
/// give none, and so does a line without any of these.
inline std::vector<std::string> EditsOfLine(const std::string& text, std::size_t index,
                                            const Vocabulary& words) {
    std::vector<std::string> lines = LinesOf(text);
    const std::string line = lines[index];
    const std::string code(CodeOf(line));
    const std::size_t first = code.find_first_not_of(" \t");
    if (first == std::string::npos || code[first] == '[') {
        return {};
    }
    std::vector<std::string> edits;
    const auto with = [&](const std::string& changed) {
        std::vector<std::string> copy = lines;
        copy[index] = changed + line.substr(code.size());
        edits.push_back(Joined(copy));
    };
    // The table the line stands in.
    std::string table;
    for (std::size_t i = index + 1; i-- > 0;) {
        const std::size_t at = lines[i].find_first_not_of(" \t");
        if (at != std::string::npos && lines[i][at] == '[' && lines[i][at + 1] != '[') {
            table = lines[i].substr(at);
            break;
        }
    }
    const std::optional<std::string> key = KeyOf(code);
    if (table.starts_with("[sliders]") && key.has_value()) {
        const Result<Detail::RuleFile> file = Detail::ReadRuleFile(text);
        if (file.has_value()) {
            for (const Detail::SliderDefinition& slider : file->mSliders) {
                if (slider.mName != *key) {
                    continue;
                }
                const double up = slider.mValue + slider.mStep;
                const double value = up <= slider.mMax ? up : slider.mValue - slider.mStep;
                Result<std::string> moved = Detail::MoveSlider(text, slider.mName, value);
                if (moved.has_value()) {
                    edits.push_back(std::move(moved).value());
                }
            }
        }
        return edits;
    }
    static const std::regex kShares(R"((\d+(?:\.\d+)?)%:([^|"]*)\|\s*(\d+(?:\.\d+)?)%)");
    std::smatch shares;
    if (std::regex_search(code, shares, kShares)) {
        const double a = std::stod(shares[1].str());
        const double b = std::stod(shares[3].str());
        const double move = b >= 5.0 ? 5.0 : -5.0;
        if (a + move >= 0.0 && b - move >= 0.0) {
            std::string changed = code;
            changed.replace(static_cast<std::size_t>(shares.position(0)),
                            static_cast<std::size_t>(shares.length(0)),
                            NumberText(a + move) + "%:" + shares[2].str() + "| " +
                                NumberText(b - move) + "%");
            with(changed);
            return edits;
        }
    }
    static const std::regex kNumber(R"((^|[^A-Za-z0-9_.])(\d+(?:\.\d+)?)(?![A-Za-z0-9_.]))");
    std::smatch number;
    if (std::regex_search(code, number, kNumber)) {
        const std::string found = number[2].str();
        const double value = std::stod(found);
        const bool whole = found.find('.') == std::string::npos;
        std::vector<double> candidates =
            whole ? std::vector<double>{value + 1.0, value - 1.0, value * 2.0, value / 2.0}
                  : std::vector<double>{value * 1.1, value * 0.9, value + 0.5, value - 0.05};
        for (const double candidate : candidates) {
            if (candidate < 0.0 || NumberText(candidate) == found) {
                continue;
            }
            std::string changed = code;
            changed.replace(static_cast<std::size_t>(number.position(2)), found.size(),
                            NumberText(candidate));
            with(changed);
        }
        return edits;
    }
    static const std::regex kWord(R"(([A-Za-z_][A-Za-z0-9_]*)\s*=\s*"([A-Za-z_][A-Za-z0-9_]*)\")");
    std::smatch word;
    if (std::regex_search(code, word, kWord)) {
        const auto known = words.find(word[1].str());
        if (known != words.end()) {
            for (const std::string& other : known->second) {
                if (other == word[2].str()) {
                    continue;
                }
                std::string changed = code;
                changed.replace(static_cast<std::size_t>(word.position(2)),
                                static_cast<std::size_t>(word.length(2)), other);
                with(changed);
            }
        }
    }
    // Any other text of a key, such as a rule that names only rules and shapes, becomes one case
    // that always applies: the same rule, written otherwise.
    static const std::regex kText(R"(^(\s*[A-Za-z_][A-Za-z0-9_]*\s*=\s*)(".*")\s*$)");
    std::smatch quoted;
    if (edits.empty() && std::regex_search(code, quoted, kText)) {
        with(quoted[1].str() + "[ { chance = 100, do = " + quoted[2].str() + " } ]");
    }
    return edits;
}

/// Whether a Settlement can be made with `text`: it reads and is complete.
inline bool Usable(const std::string& text) {
    const Result<Detail::RuleFile> file = Detail::ReadRuleFile(text);
    return file.has_value() && Detail::CheckComplete(file.value()).has_value();
}

/// The edit of line `index` of `text`: the first of EditsOfLine that is Usable, else the first of
/// them, which makes a mistake; none when the line has none.
inline std::optional<std::string> EditOfLine(const std::string& text, std::size_t index,
                                             const Vocabulary& words) {
    const std::vector<std::string> edits = EditsOfLine(text, index, words);
    for (const std::string& edit : edits) {
        if (Usable(edit)) {
            return edit;
        }
    }
    if (edits.empty()) {
        return std::nullopt;
    }
    return edits.front();
}

} // namespace CityGrammar::Testing
