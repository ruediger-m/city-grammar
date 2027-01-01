#include "TrialCommand.hpp"

#include "Messages.hpp"
#include "Words.hpp"

#include <CityGrammar/Executor.hpp>
#include <CityGrammar/Result.hpp>
#include <CityGrammar/RuleFileTrial.hpp>
#include <CityGrammar/Settlement.hpp>
#include <CityGrammar/SettlementSettings.hpp>

#include <array>
#include <cstddef>
#include <cstdlib>
#include <format>
#include <iostream>
#include <string>
#include <string_view>
#include <vector>

namespace CityGrammar::Cli {

namespace {

/// At most this many sentences of what is wrong with one Settlement are printed.
constexpr std::size_t kMostSentences = 5;

/// The words of the fact `rank`, in the order of Rank.
constexpr std::array<std::string_view, 4> kRankWords = {"village", "small_town",
                                                        "middle_sized_town", "big_city"};

/// `value` as one argument of a shell: as it is, or in double quotes when it is empty or has a
/// space or a sign that a shell reads, with a `"`, `\`, `$` or `` ` `` in it escaped.
std::string ShellWord(std::string_view value) {
    constexpr std::string_view kSpecial = " \t\n\"'\\$`;&|<>()*?![]{}#~";
    if (!value.empty() && value.find_first_of(kSpecial) == std::string_view::npos) {
        return std::string(value);
    }
    std::string quoted = "\"";
    for (const char c : value) {
        if (c == '"' || c == '\\' || c == '$' || c == '`') {
            quoted += '\\';
        }
        quoted += c;
    }
    return quoted + '"';
}

/// What `settlement` found, as the lines below its options, each indented by two spaces: the Main
/// Buildings that each Phase made of those it asked for, when it was made, then "passed", why it
/// couldn't be made or what is wrong with it.
std::string Findings(const TrialSettlement& settlement) {
    if (settlement.mError.has_value()) {
        return std::format("  not made: {}\n", settlement.mError->mMessage);
    }
    std::vector<std::string> counts;
    for (const SettlementPhase& phase : settlement.mPhases) {
        counts.push_back(
            std::format("{} of {}", phase.mMainBuildingsMade, phase.mMainBuildingsAsked));
    }
    std::string lines = std::format("  Main Buildings made: {}\n", SentenceList(counts));
    if (settlement.mMistakes.empty()) {
        return lines + "  passed\n";
    }
    for (std::size_t i = 0; i < settlement.mMistakes.size() && i < kMostSentences; ++i) {
        lines += std::format("  {}\n", settlement.mMistakes[i]);
    }
    if (settlement.mMistakes.size() > kMostSentences) {
        const std::size_t more = settlement.mMistakes.size() - kMostSentences;
        lines += std::format("  and {} more {}\n", more, more == 1 ? "mistake" : "mistakes");
    }
    return lines;
}

} // namespace

std::string GenerateOptions(const SettlementSettings& settings, std::string_view path) {
    std::string options = std::format("--seed {}", settings.mSeed);
    if (settings.mBorough) {
        options += " --borough";
    }
    for (const PhaseSettings& phase : settings.mPhases) {
        std::string text = std::format("{}:{}", phase.mEra, phase.mMainBuildings);
        if (phase.mDistrictKind.has_value() || phase.mRank.has_value()) {
            text += ":" + phase.mDistrictKind.value_or("");
        }
        if (phase.mRank.has_value()) {
            const auto rank = static_cast<std::size_t>(*phase.mRank);
            text += ":" + std::string(rank < kRankWords.size() ? kRankWords.at(rank) : "");
        }
        options += " --phase " + ShellWord(text);
    }
    return options + " --rules " + ShellWord(path);
}

int PrintTrial(std::string_view text, std::string_view path) {
    ThreadPool pool;
    std::size_t count = 0;
    const auto print = [&](const TrialSettlement& settlement) {
        ++count;
        std::cout << std::format("Settlement {} of {}, {}: {}\n{}", count, kTrialSettlements,
                                 settlement.mDistrictKind,
                                 GenerateOptions(settlement.mSettings, path), Findings(settlement))
                  << std::flush;
    };
    const Result<RuleFileTrial> trial = TryRuleFile(text, &pool, nullptr, {}, nullptr, print);
    if (!trial) {
        return PrintError(trial.error());
    }
    std::string end;
    if (!trial->mLeftOut.empty()) {
        end += std::format("Left out, because only the first {} District Kinds get a "
                           "Settlement: {}.\n",
                           kTrialSettlements, SentenceList(trial->mLeftOut));
    }
    std::size_t passed = 0;
    for (std::size_t i = 0; i < trial->mSettlements.size(); ++i) {
        const TrialSettlement& settlement = trial->mSettlements[i];
        passed += settlement.Passed() ? 1U : 0U;
        for (const std::string& hint : settlement.mHints) {
            end += std::format("Hint for Settlement {}: {}\n", i + 1, hint);
        }
    }
    end += std::format("{} of the {} Settlements passed.\n", passed, trial->mSettlements.size());
    std::cout << end << std::flush;
    return passed == trial->mSettlements.size() ? EXIT_SUCCESS : EXIT_FAILURE;
}

} // namespace CityGrammar::Cli
