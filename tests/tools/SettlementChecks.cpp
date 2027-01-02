// Runs the eight checks over the 2,000 Settlements of the nightly run (NightlyList.hpp), as many at
// once as the computer has threads, and returns 1 when one fails that
// tests/settlements/nightly-known-mistakes.txt doesn't name. Not a test:
// city-grammar-settlement-checks [--set n] [--only name] [--save folder] [--summary file].
//
// It prints a line for each Settlement as it is done, with each failure and each Phase whose Main
// Buildings stray further from those asked for than AllowedStray lets them, and a summary at the
// end.
//   --set n          checks set n, 2,000 other Settlements for each n. The known mistakes are those
//                    of set 0, which it takes without this option, as the nightly run does.
//   --only name      checks only the Settlement of this name, such as village-seed-1001.
//   --save folder    writes the Settlement File of each new mistake, or of the one of --only, into
//                    this folder, which has to exist. `city-grammar generate --open` makes the same
//                    Settlement from it.
//   --summary file   writes the summary into this file too, in Markdown.

#include "Layout/Layout.hpp"
#include "Rules/RuleFile.hpp"
#include "unit/Settlement/NightlyList.hpp"
#include "unit/Settlement/SettlementList.hpp"

#include <CityGrammar/Executor.hpp>
#include <CityGrammar/Result.hpp>
#include <CityGrammar/SettlementFile.hpp>

#include <algorithm>
#include <charconv>
#include <chrono>
#include <cstddef>
#include <cstdlib>
#include <exception>
#include <filesystem>
#include <format>
#include <fstream>
#include <iostream>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

namespace {

using SettlementList::Checked;
using SettlementList::Checker;
using SettlementList::Nightly;
using SettlementList::NightlyResult;

constexpr std::string_view kUsage = "usage: city-grammar-settlement-checks [--set n] [--only name] "
                                    "[--save folder] [--summary file]\n";

struct Options {
    std::size_t mSet = 0;
    std::optional<std::string> mOnly = std::nullopt;
    std::optional<std::filesystem::path> mSave = std::nullopt;
    std::optional<std::filesystem::path> mSummary = std::nullopt;
};

// The most sets that --set may count, far more than anyone will check.
constexpr std::size_t kMostSets = 1'000;

// The options in `arguments`, or none when they aren't those of kUsage.
std::optional<Options> ReadOptions(const std::vector<std::string_view>& arguments) {
    if (arguments.size() % 2 != 0) {
        return std::nullopt;
    }
    Options options;
    for (std::size_t i = 0; i < arguments.size(); i += 2) {
        const std::string_view name = arguments[i];
        const std::string_view value = arguments[i + 1];
        if (name == "--set") {
            const auto [end, error] =
                std::from_chars(value.data(), value.data() + value.size(), options.mSet);
            if (error != std::errc{} || end != value.data() + value.size() ||
                options.mSet >= kMostSets) {
                return std::nullopt;
            }
        } else if (name == "--only") {
            options.mOnly = value;
        } else if (name == "--save") {
            options.mSave = value;
        } else if (name == "--summary") {
            options.mSummary = value;
        } else {
            return std::nullopt;
        }
    }
    return options;
}

// Makes `nightly` and runs the eight checks on it. `strays` gets a line for each Phase that strays
// too far, unless its Sliders stand at random positions, which may change the numbers.
NightlyResult CheckOne(const Nightly& nightly, std::vector<std::string>& strays) {
    NightlyResult result{.mNightly = nightly};
    const CityGrammar::Result<std::vector<std::string>> files =
        SettlementList::RuleFilesOf(nightly);
    if (!files.has_value()) {
        result.mFailures.push_back("not made: " + files.error().mMessage);
        return result;
    }
    const std::vector<std::string_view> texts(files->begin(), files->end());
    Checker checker(texts);
    if (!checker.Ready()) {
        result.mFailures.push_back("not checked: " + checker.Error());
        return result;
    }
    Checked checked = checker.Check(nightly.mListed.mSettings);
    result.mFailures = std::move(checked.mFailures);
    if (checked.mLayout.has_value()) {
        for (const CityGrammar::Detail::Phase& phase : checked.mLayout->mPhases) {
            result.mPhases.push_back(
                {.mAsked = phase.mMainBuildingsAsked, .mMade = phase.mMainBuildingsMade});
        }
        if (!nightly.mSliders) {
            strays = SettlementList::StraysTooFar(*checked.mLayout);
        }
    }
    return result;
}

// Checks every Settlement of `list` and prints a line for each, in the order they are done.
std::vector<NightlyResult> CheckAll(const std::vector<Nightly>& list) {
    std::vector<NightlyResult> results(list.size());
    std::mutex printing;
    CityGrammar::ThreadPool pool;
    // Each Settlement has the pools of its own Checker, so check 7 still compares a Layout of one
    // thread with one of several.
    pool.Run(list.size(), [&](std::size_t i) {
        const auto start = std::chrono::steady_clock::now();
        std::vector<std::string> strays;
        NightlyResult result{.mNightly = list[i]};
        try {
            result = CheckOne(list[i], strays);
        } catch (const std::exception& error) {
            result.mFailures.push_back(std::format("not checked: {}", error.what()));
        }
        const std::chrono::duration<double> taken = std::chrono::steady_clock::now() - start;
        const SettlementList::Listed& listed = list[i].mListed;
        std::string text =
            std::format("{} {:.1f} s: {} ({}{})\n", result.mFailures.empty() ? "passed" : "FAILED",
                        taken.count(), listed.mName, SettlementList::Describe(listed.mSettings),
                        list[i].mSliders ? ", Sliders at random" : "");
        for (const std::string& failure : result.mFailures) {
            text += std::format("  {}\n", failure);
        }
        for (const std::string& stray : strays) {
            text += std::format("  {}\n", stray);
        }
        results[i] = std::move(result);
        const std::lock_guard lock(printing);
        std::cout << text << std::flush;
    });
    return results;
}

// Writes `text` into the file `path`, and says so on the error stream when that fails.
bool WriteText(const std::filesystem::path& path, std::string_view text) {
    std::ofstream file(path, std::ios::binary);
    file << text;
    file.close();
    if (!file) {
        std::cerr << "can't write " << path.string() << "\n";
        return false;
    }
    return true;
}

// Writes the Settlement File of `nightly` into `folder`, and says so when that fails.
bool SaveSettlement(const Nightly& nightly, const std::filesystem::path& folder) {
    const CityGrammar::Result<std::vector<std::string>> texts =
        SettlementList::RuleFilesOf(nightly);
    if (!texts.has_value()) {
        std::cerr << texts.error().mMessage << "\n";
        return false;
    }
    CityGrammar::SettlementFile file{.mSettings = nightly.mListed.mSettings};
    for (const std::string& text : *texts) {
        const CityGrammar::Result<CityGrammar::Detail::RuleFile> read =
            CityGrammar::Detail::ReadRuleFile(text);
        if (!read.has_value()) {
            std::cerr << read.error().mMessage << "\n";
            return false;
        }
        file.mRuleFiles.push_back({.mEra = read->mEra, .mText = text});
    }
    const CityGrammar::Result<std::string> written = CityGrammar::WriteSettlementFile(file);
    if (!written.has_value()) {
        std::cerr << written.error().mMessage << "\n";
        return false;
    }
    return WriteText(folder / (nightly.mListed.mName + ".citygrammar"), *written);
}

int Run(const Options& options) {
    constexpr std::string_view kKnownMistakes =
        CITY_GRAMMAR_TEST_SETTLEMENTS "/nightly-known-mistakes.txt";
    std::string error = std::format("can't open {}", kKnownMistakes);
    std::ifstream file(std::string(kKnownMistakes), std::ios::binary);
    const std::optional<SettlementList::KnownMistakes> known =
        file.good() ? SettlementList::ReadKnownMistakes(file, error) : std::nullopt;
    if (!known.has_value()) {
        std::cerr << error << "\n";
        return EXIT_FAILURE;
    }
    std::vector<Nightly> list = SettlementList::NightlyList(options.mSet);
    if (options.mOnly.has_value()) {
        std::erase_if(
            list, [&](const Nightly& nightly) { return nightly.mListed.mName != *options.mOnly; });
        if (list.empty()) {
            std::cerr << std::format("no Settlement of set {} is called {}\n", options.mSet,
                                     *options.mOnly);
            return EXIT_FAILURE;
        }
    }
    const std::vector<NightlyResult> results = CheckAll(list);
    const SettlementList::Verdict verdict = SettlementList::Judge(results, *known);
    bool written = true;
    if (options.mSave.has_value() && options.mOnly.has_value()) {
        written = SaveSettlement(list.front(), *options.mSave);
    } else if (options.mSave.has_value()) {
        for (const NightlyResult* result : verdict.mNew) {
            written = SaveSettlement(result->mNightly, *options.mSave) && written;
        }
    }
    const std::string summary = SettlementList::SummaryOf(results, *known);
    std::cout << "\n" << summary;
    if (options.mSummary.has_value()) {
        written = WriteText(*options.mSummary, summary) && written;
    }
    return verdict.mNew.empty() && written ? EXIT_SUCCESS : EXIT_FAILURE;
}

} // namespace

int main(int argc, char** argv) {
    try {
        const std::optional<Options> options =
            ReadOptions(std::vector<std::string_view>(argv + 1, argv + argc));
        if (!options.has_value()) {
            std::cerr << kUsage;
            return EXIT_FAILURE;
        }
        return Run(*options);
    } catch (const std::exception& error) {
        std::cerr << "city-grammar-settlement-checks: " << error.what() << "\n";
    } catch (...) {
        std::cerr << "city-grammar-settlement-checks: an unknown exception\n";
    }
    return EXIT_FAILURE;
}
