#pragma once

#include <CityGrammar/Result.hpp>
#include <CityGrammar/SettlementSettings.hpp>

#include <string>
#include <string_view>
#include <vector>

// The Settlement File: a TOML file with the ending `.citygrammar` that keeps what a Settlement is
// made from, its settings and the Rule Files that were changed or added. The host reads and writes
// the file on the disk. The library only handles its text, in UTF-8.

namespace CityGrammar {

/// The text of a Rule File that a Settlement File keeps.
struct RuleFileText {
    /// The Era it builds, as its line `era = "..."` says, such as "Pre-industrial".
    std::string mEra = {};
    /// Its whole text, byte for byte, in UTF-8.
    std::string mText = {};
};

/// What a Settlement File keeps.
struct SettlementFile {
    /// The settings of the Settlement.
    SettlementSettings mSettings = {};
    /// The Rule Files that were changed or added, at most one for each Era. A Rule File that is
    /// the same as the built-in one for its Era is left out of the file.
    std::vector<RuleFileText> mRuleFiles = {};
    /// The version of City Grammar that made the file, such as "0.1.0", as it was read. Writing
    /// ignores it and always writes this version.
    std::string mMadeWith = {};
};

/// The text of a Settlement File that keeps `file`, made with this version of City Grammar. The
/// same `file` gives the same bytes, and lines end with a line feed. Returns ErrorCode::OutOfRange,
/// with a sentence and the key path, such as "phases[1].era", for a seed above
/// 9,223,372,036,854,775,807, a text that isn't valid UTF-8, two Rule Files for one Era, no
/// Phase, or a distance or width of the river or the railway that isn't a finite number, such as
/// "river.width".
[[nodiscard]] Result<std::string> WriteSettlementFile(const SettlementFile& file) noexcept;

/// Reads the text of a Settlement File, which the host has read from its file. It checks the form
/// of the file, not what its values mean: whether an Era exists, a number of Main Buildings, a
/// distance or a width is allowed or a Rule File is right is found when the Settlement is made.
/// Returns ErrorCode::SettlementFileInvalid for the first mistake in the file, with its line,
/// column and key path, and for a file from a version of City Grammar that this one is too old to
/// open.
[[nodiscard]] Result<SettlementFile> ReadSettlementFile(std::string_view text) noexcept;

} // namespace CityGrammar
