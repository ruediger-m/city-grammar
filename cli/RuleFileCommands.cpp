#include "RuleFileCommands.hpp"

#include "Files.hpp"
#include "Messages.hpp"
#include "TrialCommand.hpp"
#include "Words.hpp"

#include <CityGrammar/Result.hpp>
#include <CityGrammar/RuleFiles.hpp>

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

/// Lists `files` as a sentence does: "Contemporary (contemporary), … and Pre-industrial
/// (pre_industrial)".
std::string ListOfEras(std::span<const BuiltInRuleFile> files) {
    std::vector<std::string> eras;
    eras.reserve(files.size());
    for (const BuiltInRuleFile& file : files) {
        eras.push_back(std::format("{} ({})", file.mEra, file.mFileName));
    }
    return SentenceList(eras);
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
                             SentenceList(kinds))
              << std::flush;
    return PrintTrial(text.value(), path);
}

} // namespace CityGrammar::Cli
