#include "RuleFileCommands.hpp"

#include "Files.hpp"
#include "Messages.hpp"

#include <CityGrammar/Result.hpp>
#include <CityGrammar/RuleFiles.hpp>

#include <cstddef>
#include <cstdlib>
#include <format>
#include <iostream>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace CityGrammar::Cli {

namespace {

/// `text` in small letters: those of ASCII, and the capital umlauts of an Era such as
/// "GRÜNDERZEIT", whose UTF-8 differs from the small ones' by 0x20 in the second byte.
std::string InSmallLetters(std::string_view text) {
    std::string small(text);
    for (std::size_t i = 0; i < small.size(); ++i) {
        const auto byte = static_cast<unsigned char>(small[i]);
        if (byte >= 'A' && byte <= 'Z') {
            small[i] = static_cast<char>(byte - 'A' + 'a');
        } else if (byte == 0xC3U && i + 1 < small.size()) {
            const auto next = static_cast<unsigned char>(small[i + 1]);
            // Ä, Ö and Ü.
            if (next == 0x84U || next == 0x96U || next == 0x9CU) {
                small[i + 1] = static_cast<char>(next + 0x20U);
            }
            ++i;
        }
    }
    return small;
}

/// Lists `files` as a sentence does: "Contemporary (contemporary), … and Pre-industrial
/// (pre_industrial)".
std::string ListOfEras(std::span<const BuiltInRuleFile> files) {
    std::string list;
    for (std::size_t i = 0; i < files.size(); ++i) {
        if (i > 0) {
            list += i + 1 == files.size() ? " and " : ", ";
        }
        list += std::format("{} ({})", files[i].mEra, files[i].mFileName);
    }
    return list;
}

/// The names of the District Kinds as a sentence lists them: "village, grown_town and green".
std::string ListOfKinds(std::span<const std::string> kinds) {
    std::string list;
    for (std::size_t i = 0; i < kinds.size(); ++i) {
        if (i > 0) {
            list += i + 1 == kinds.size() ? " and " : ", ";
        }
        list += kinds[i];
    }
    return list;
}

} // namespace

int PrintRules(const std::optional<std::string>& era) {
    const std::span<const BuiltInRuleFile> files = BuiltInRuleFiles();
    if (!era) {
        std::string eras;
        for (const BuiltInRuleFile& file : files) {
            eras += std::string(file.mEra) + '\n';
        }
        std::cout << eras << std::flush;
        return EXIT_SUCCESS;
    }
    const std::string wanted = InSmallLetters(*era);
    for (const BuiltInRuleFile& file : files) {
        if (InSmallLetters(file.mEra) == wanted || InSmallLetters(file.mFileName) == wanted) {
            WriteToStdout(file.mText);
            return EXIT_SUCCESS;
        }
    }
    return PrintError(Error{.mCode = ErrorCode::OutOfRange,
                            .mMessage = std::format("rules \"{}\": no Rule File of that Era "
                                                    "ships. Those that do are {}.",
                                                    *era, ListOfEras(files))});
}

int CheckRules(const std::string& path) {
    const Result<std::string> text = ReadFile(path, "check");
    if (!text) {
        return PrintError(text.error());
    }
    const Result<CheckedRuleFile> checked = CheckRuleFile(text.value());
    if (!checked) {
        return PrintError(checked.error(), PlaceInFile(path, checked.error()));
    }
    const std::vector<std::string>& kinds = checked->mDistrictKinds;
    std::cout << std::format("A Settlement can be made with it: the Era {}, with the District "
                             "{} {}.\n",
                             checked->mEra, kinds.size() == 1 ? "Kind" : "Kinds",
                             ListOfKinds(kinds))
              << std::flush;
    return EXIT_SUCCESS;
}

} // namespace CityGrammar::Cli
