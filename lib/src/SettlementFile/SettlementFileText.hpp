#pragma once

#include "SettlementFile/Version.hpp"

#include <CityGrammar/Presets.hpp>
#include <CityGrammar/Result.hpp>
#include <CityGrammar/SettlementFile.hpp>

#include <cstdint>
#include <string>
#include <string_view>

// The text of a Settlement File, written and read as a given version of City Grammar, so that
// tests can be any version. The public WriteSettlementFile and ReadSettlementFile pass this one,
// and Presets() reads each Preset as a Settlement File with a title.
//
// The file is TOML. Its keys stand in this order, each Phase and each Rule File a table of its own:
//
//     format = 1
//     made_with = "0.1.0"
//     seed = 4
//     borough = false
//     region = "centre_and_south"
//
//     [river]
//     side = "west"
//     distance = 280
//     width = 45.5
//
//     [railway]
//
//     [[phases]]
//     era = "Pre-industrial"
//     main_buildings = 130
//     district_kind = "grown_town"
//     rank = "small_town"
//
//     [[rule_files]]
//     era = "Gründerzeit"
//     text = '''
//     format = 1
//     ...'''
//
// `[river]` and `[railway]` stand only for a line that is there, also when they are empty, and each
// of their values only when it is set. A distance or a width is the shortest text that reads back
// as the same number, whole or with decimals. `district_kind` and `rank` stand only when they are
// set. A Rule File's text stands between ''',
// starting on a line of its own, unless that would change it. Then it is an escaped string between
// """, still on lines of its own.

namespace CityGrammar::Detail {

/// The only `format` that this version writes and reads.
inline constexpr std::int64_t kSettlementFileFormat = 1;

/// The text of a Settlement File that keeps `file`, made with `thisVersion`. Returns
/// ErrorCode::OutOfRange as the public WriteSettlementFile says.
[[nodiscard]] Result<std::string> WriteSettlementFile(const SettlementFile& file,
                                                      Version thisVersion) noexcept;

/// Reads the text of a Settlement File as `thisVersion` of City Grammar. Returns
/// ErrorCode::SettlementFileInvalid, with the line and column counted from 1, the column in
/// characters, and the key path with indexes from 0, such as "phases[1].rank":
///
/// - for a file that isn't TOML, or has a key with too many parts;
/// - when the file comes from a version that this one is too old to open: one with a higher first
///   number, or a `format` above kSettlementFileFormat, whatever else it holds, or one with the
///   same first number and later, which has a key or a word this version doesn't know. The message
///   names both versions, unless a file with such a `format` claims to be from this version or an
///   older one. In a file from this version or an older one, an unknown key or word is an ordinary
///   mistake;
/// - for the first other mistake in the file, by line and then column: a missing key, unless an
///   unknown one most likely misspells it, which is reported instead, a value of the wrong type,
///   such as a distance or width of `[river]` or `[railway]` that isn't a finite number, a
///   broken `made_with`, a `format` below kSettlementFileFormat, an unknown key or word, with a
///   suggestion for a misspelt one, a negative seed, no Phase, or two Rule Files for one Era. With
///   a broken `made_with` the reader can't tell which version made the file, so it reports that
///   mistake or an earlier one, never that this version is too old.
[[nodiscard]] Result<SettlementFile> ReadSettlementFile(std::string_view text,
                                                        Version thisVersion) noexcept;

/// Reads the text of a Preset as `thisVersion` of City Grammar: a Settlement File with one more key
/// at its top, `title`, and without `[[rule_files]]`, since a Preset holds no rules. Returns
/// ErrorCode::SettlementFileInvalid as ReadSettlementFile does, and also for a missing `title`,
/// one that isn't a text, is empty or has more than kMostPresetTitleCharacters characters, and
/// for `rule_files`, whose message says why a Preset has none.
[[nodiscard]] Result<Preset> ReadPreset(std::string_view text, Version thisVersion) noexcept;

} // namespace CityGrammar::Detail
