#pragma once

#include <optional>
#include <string>

// The commands `rules` and `check`, about Rule Files.

namespace CityGrammar::Cli {

/// Without `era`, prints the Eras whose Rule Files ship, one on each line. With it, prints the
/// Rule File of that Era to stdout, byte for byte. The Era is written as in the file or as its
/// file name without the ending, such as "gruenderzeit", in capital or small letters. Returns the
/// exit code: 0, or 1 after a message on stderr that lists the Eras for one that has none.
[[nodiscard]] int PrintRules(const std::optional<std::string>& era);

/// Reads the Rule File at `path` and says whether a Settlement can be made with it. With a mistake,
/// it prints the first one on stderr, with its path, line, column and key path, and returns the
/// exit code 1. Without, it prints one line on stdout with its Era and District Kinds, then tries
/// the Rule File out on six Settlements (PrintTrial) and returns the exit code of PrintTrial.
[[nodiscard]] int CheckRules(const std::string& path);

} // namespace CityGrammar::Cli
