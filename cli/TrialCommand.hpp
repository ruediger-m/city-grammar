#pragma once

#include <CityGrammar/SettlementSettings.hpp>

#include <string>
#include <string_view>

// The part of the command `check` that tries a Rule File out on six Settlements.

namespace CityGrammar::Cli {

/// The options of `city-grammar generate` that make the Settlement of `settings` with the Rule File
/// at `path`, such as `--seed 2 --phase Pre-industrial:130:grown_town:small_town --phase
/// 1950s:300:housing --rules my_era.toml`. A value with a space or a sign that a shell reads is put
/// in quotes, for PowerShell on Windows and for a POSIX shell elsewhere.
[[nodiscard]] std::string GenerateArguments(const SettlementSettings& settings,
                                            std::string_view path);

/// Makes the six Settlements of TryRuleFile with the Rule File `text`, read from `path`, which
/// CheckRuleFile accepts, and prints, while it goes, a line for each with the options of
/// GenerateArguments, then how many Main Buildings each Phase made of those it asked for, and
/// "passed", or why it couldn't be made, or what is wrong with it, at most five sentences and how
/// many more there are. Then the District Kinds left out, the hints, and how many of the six
/// passed. Returns the exit code: 0 when all passed, hints or not, and 1 when one couldn't be made
/// or a check found a mistake.
[[nodiscard]] int PrintTrial(std::string_view text, std::string_view path);

} // namespace CityGrammar::Cli
