#pragma once

#include <CityGrammar/Result.hpp>

#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace CityGrammar {

/// A Rule File that ships with the library, built into it as text, so that a host needs no folder
/// of Rule Files beside it.
struct BuiltInRuleFile {
    /// The Era it builds, as its line `era = "..."` says, such as "Pre-industrial".
    std::string_view mEra = {};
    /// Its whole text, byte for byte that of its file in rules/, in UTF-8.
    std::string_view mText = {};
    /// The name of its file in rules/ without the ending, such as "gruenderzeit".
    std::string_view mFileName = {};
};

/// The Rule Files in rules/, one for each file, in the order of their file names. The texts stay
/// valid as long as the program runs.
[[nodiscard]] std::span<const BuiltInRuleFile> BuiltInRuleFiles() noexcept;

/// The prompt that has an AI agent write a Rule File, with the guide to Rule Files and the Rule
/// File of the Pre-industrial Era in it: the text of docs/rule-file-prompt.md, built into the
/// library, in UTF-8 and with LF line ends on every system. A host may offer it to copy. The text
/// stays valid as long as the program runs.
[[nodiscard]] std::string_view RuleFilePrompt() noexcept;

/// What CheckRuleFile learns of a Rule File with which a Settlement can be made.
struct CheckedRuleFile {
    /// The Era it builds, as its line `era = "..."` says, such as "Pre-industrial".
    std::string mEra = {};
    /// The names of its District Kinds, in the order in which they first stand in the file.
    std::vector<std::string> mDistrictKinds = {};
};

/// Checks the text of a Rule File, in UTF-8, which the host has read from its file: first that it
/// follows the Rule File language, then that it is complete, so that a Settlement can be made with
/// it. Complete means that it has District Kinds, one of which belongs somewhere, and that each has
/// its `streets` and `lots` with a technique and the values that the technique needs, `storeys`, a
/// rule `Lot` in `placement`, and how many Main Buildings fit. It works out no value: what only
/// goes wrong with certain facts, such as a width of 0 at one Rank, still comes up while a
/// Settlement is made.
///
/// Returns its Era and the names of its District Kinds. Returns ErrorCode::RuleFileInvalid for the
/// first mistake, with its line and column, counted from 1, and its key path, such as
/// "village.lots.leftover": a mistake in the language wins over one in completeness. A missing
/// value of a technique has the line and column of its `technique` and the key path of the value,
/// such as "village.streets.lane". Anything else that a District Kind misses has those of the
/// District Kind's name, and missing District Kinds line 1, column 1.
[[nodiscard]] Result<CheckedRuleFile> CheckRuleFile(std::string_view text) noexcept;

} // namespace CityGrammar
