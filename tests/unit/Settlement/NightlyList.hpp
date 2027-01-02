#pragma once

#include "Basics/Hash.hpp"
#include "Rules/Facts.hpp"
#include "unit/Settlement/SettlementList.hpp"

#include <CityGrammar/SettlementSettings.hpp>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <format>
#include <map>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

// The 2,000 Settlements that the nightly run checks (.github/workflows/nightly.yml), and what it
// says about them. They are those of the list of 200 (SettlementList.hpp) again and again, with
// other seeds, so a group added there is in the nightly run too. The program
// (tests/tools/SettlementChecks.cpp) and its tests (NightlyListTest.cpp) share this header, so it
// needs no GoogleTest.
namespace SettlementList {

/// How many Settlements a nightly run checks: a set of them.
inline constexpr std::size_t kNightlySettlements = 2'000;

/// The seed of the first Settlement of each example in the first set, far beyond those of the list.
inline constexpr std::uint64_t kFirstNightlySeed = 1'001;

/// The seeds that the random settings and those of the Gründerzeit alone are drawn from. They
/// differ from each other and from kSeedOfRandomSettings, so the nightly run draws settings of its
/// own.
inline constexpr std::uint64_t kSeedOfNightlySettings = 20'261'231;
inline constexpr std::uint64_t kSeedOfNightlyGruenderzeit = 20'261'300;

/// One in this many Settlements of each group gets random Slider positions.
inline constexpr std::size_t kSliderShare = 4;

/// The seed of the positions of the Sliders. Each Rule File takes one of its own, from the one
/// after it on.
inline constexpr std::uint64_t kSeedOfNightlySliders = 20'261'232;

/// One Settlement of the nightly run.
struct Nightly {
    /// Its name, which nightly-known-mistakes.txt uses, such as "village-seed-1001", its group and
    /// its settings.
    Listed mListed = {};
    /// Whether the Sliders of every Era stand at random positions (RuleFilesOf).
    bool mSliders = false;
};

/// Settlement `place` of `group`, counted from 0 over all sets, which takes the place of `listed`:
/// with random settings or one of the Gründerzeit alone, new ones drawn for `place`; for any other
/// group, the settings of `listed` with the seed kFirstNightlySeed + `place`. Every
/// kSliderShare-th gets random Slider positions.
[[nodiscard]] inline Nightly NightlyOf(const Listed& listed, std::size_t place) {
    Nightly nightly{.mListed = listed, .mSliders = place % kSliderShare == kSliderShare - 1};
    SettlementSettings& settings = nightly.mListed.mSettings;
    if (listed.mGroup == kRandomGroup) {
        settings = RandomSettings(kSeedOfNightlySettings, place);
        nightly.mListed.mName = std::format("nightly-{}-{}", listed.mGroup, place);
    } else if (listed.mGroup == kGruenderzeitGroup) {
        settings = RandomGruenderzeitAlone(kSeedOfNightlyGruenderzeit, place);
        nightly.mListed.mName = std::format("nightly-{}-{}", listed.mGroup, place);
    } else {
        settings.mSeed = kFirstNightlySeed + place;
        nightly.mListed.mName = std::format("{}-seed-{}", listed.mGroup, settings.mSeed);
    }
    return nightly;
}

/// The Settlements of set `set`, counted from 0: kNightlySettlements of them. The list of 200 is
/// gone through again and again, so its groups keep their shares. The nightly run checks set 0
/// every night, so that it can tell a new mistake from a known one. No two sets share a Settlement.
[[nodiscard]] inline std::vector<Nightly> NightlyList(std::size_t set) {
    std::map<std::string, std::size_t, std::less<>> placesOfGroup;
    for (const Listed& listed : TheList()) {
        placesOfGroup[listed.mGroup] = 0;
    }
    std::vector<Nightly> all;
    for (std::size_t i = 0; i < (set + 1) * kNightlySettlements; ++i) {
        const Listed& listed = TheList()[i % TheList().size()];
        const std::size_t place = placesOfGroup[listed.mGroup]++;
        if (i >= set * kNightlySettlements) {
            all.push_back(NightlyOf(listed, place));
        }
    }
    return all;
}

/// The Rule Files that `nightly` is made with, in the order of BuiltInTexts: the built-in ones, or,
/// with random Slider positions, each of them with its Sliders moved, drawn from its name; or the
/// error of WithRandomSliders.
[[nodiscard]] inline CityGrammar::Result<std::vector<std::string>>
RuleFilesOf(const Nightly& nightly) {
    const std::uint64_t index = CityGrammar::Detail::HashText(nightly.mListed.mName);
    std::vector<std::string> texts;
    for (const std::string_view builtIn : BuiltInTexts()) {
        if (!nightly.mSliders) {
            texts.emplace_back(builtIn);
            continue;
        }
        CityGrammar::Result<std::string> moved =
            WithRandomSliders(builtIn, kSeedOfNightlySliders + 1 + texts.size(), index);
        if (!moved.has_value()) {
            return CityGrammar::Unexpected(moved.error());
        }
        texts.push_back(std::move(moved).value());
    }
    return texts;
}

/// The options of `city-grammar generate` that make the Settlement of `settings`, for a shell such
/// as bash, such as `city-grammar generate --seed 7 --phase Gründerzeit:900 --borough`. The tool
/// has none for the Region, which no built-in Rule File asks for. Random Slider positions need the
/// Settlement File that the program saves.
[[nodiscard]] inline std::string CommandOf(const SettlementSettings& settings) {
    std::string command = std::format("city-grammar generate --seed {}", settings.mSeed);
    for (const PhaseSettings& phase : settings.mPhases) {
        command += std::format(" --phase {}:{}", phase.mEra, phase.mMainBuildings);
        if (phase.mDistrictKind.has_value()) {
            command += ":" + *phase.mDistrictKind;
            if (phase.mRank.has_value()) {
                command += std::format(":{}", CityGrammar::Detail::RankWord(*phase.mRank));
            }
        }
    }
    return settings.mBorough ? command + " --borough" : command;
}

/// The Main Buildings that one Phase asked for and made.
struct AskedAndMade {
    std::int64_t mAsked = 0;
    std::int64_t mMade = 0;
};

/// What the nightly run found in one Settlement.
struct NightlyResult {
    Nightly mNightly = {};
    /// One line for each failure of the eight checks, as Checked has them.
    std::vector<std::string> mFailures = {};
    /// Its Phases, oldest first; empty when it couldn't be made.
    std::vector<AskedAndMade> mPhases = {};
};

/// The Settlements of a run by what the eight checks say about them, against the known mistakes.
struct Verdict {
    std::size_t mPassed = 0;
    /// Those that fail and aren't known to.
    std::vector<const NightlyResult*> mNew = {};
    /// The known mistakes that still fail.
    std::vector<const NightlyResult*> mKnown = {};
    /// The known mistakes that pass now, which count among mPassed too.
    std::vector<const NightlyResult*> mPassAgain = {};
};

/// Sorts `results` by `known`. The pointers point into `results`.
[[nodiscard]] inline Verdict Judge(std::span<const NightlyResult> results,
                                   const KnownMistakes& known) {
    Verdict verdict;
    for (const NightlyResult& result : results) {
        const bool isKnown = known.contains(result.mNightly.mListed.mName);
        if (result.mFailures.empty()) {
            ++verdict.mPassed;
            if (isKnown) {
                verdict.mPassAgain.push_back(&result);
            }
        } else {
            (isKnown ? verdict.mKnown : verdict.mNew).push_back(&result);
        }
    }
    return verdict;
}

/// One of the limits on the number of Main Buildings, as the test over the list of 200 holds them
/// (SettlementStatistics in SettlementListTest.cpp), and what a run measured.
struct StrayLine {
    std::string mWhat = {};
    /// What was measured, such as "12 of 2,800, 0.4 %", and what may be, such as "at most 1 %".
    std::string mMeasured = {};
    std::string mLimit = {};
    bool mWithin = false;
};

/// How many of `of` are over their limit, as a line of StrayLines that allows the share `most`.
[[nodiscard]] inline StrayLine ShareLine(std::string_view what, std::size_t over, std::size_t of,
                                         double most) {
    const double share = of == 0 ? 0.0 : static_cast<double>(over) / static_cast<double>(of);
    return {.mWhat = std::string(what),
            .mMeasured = std::format("{} of {}, {:.1f} %", over, of, 100.0 * share),
            .mLimit = most == 0.0 ? "none" : std::format("at most {:.0f} %", 100.0 * most),
            .mWithin = share <= most};
}

/// The limits on the number of Main Buildings over `results`, each as a line: how many Phases and
/// Settlements stray further than AllowedStray lets them, the furthest stray of a Phase under 500,
/// and the middle stray of each example. Settlements with random Slider positions and those that
/// couldn't be made don't count: Sliders are meant to change the numbers.
[[nodiscard]] inline std::vector<StrayLine> StrayLines(std::span<const NightlyResult> results) {
    std::size_t under500 = 0;
    std::size_t overUnder500 = 0;
    double furthestUnder500 = 0.0;
    std::size_t from500 = 0;
    std::size_t overFrom500 = 0;
    std::size_t settlements = 0;
    std::size_t settlementsOver = 0;
    std::vector<std::pair<std::string, std::vector<double>>> ofExample;
    for (const NightlyResult& result : results) {
        if (result.mNightly.mSliders || result.mPhases.empty()) {
            continue;
        }
        AskedAndMade all;
        for (const AskedAndMade& phase : result.mPhases) {
            const bool over = StraysBeyondLimit(phase.mAsked, phase.mMade);
            if (phase.mAsked < 500) {
                ++under500;
                overUnder500 += over ? 1U : 0U;
                furthestUnder500 =
                    std::max(furthestUnder500, std::abs(Stray(phase.mAsked, phase.mMade)));
            } else {
                ++from500;
                overFrom500 += over ? 1U : 0U;
            }
            all.mAsked += phase.mAsked;
            all.mMade += phase.mMade;
        }
        if (all.mAsked >= 500) {
            ++settlements;
            settlementsOver += StraysBeyondLimit(all.mAsked, all.mMade) ? 1U : 0U;
        }
        const std::string& group = result.mNightly.mListed.mGroup;
        if (group == kRandomGroup || group == kGruenderzeitGroup) {
            continue;
        }
        auto example = std::ranges::find(ofExample, group,
                                         &std::pair<std::string, std::vector<double>>::first);
        if (example == ofExample.end()) {
            example = ofExample.insert(ofExample.end(), {group, {}});
        }
        example->second.push_back(Stray(all.mAsked, all.mMade));
    }
    std::vector<StrayLine> lines = {
        ShareLine("Phases under 500 over their limit", overUnder500, under500,
                  kMostPhasesUnder500OverLimit),
        {.mWhat = "Furthest stray of a Phase under 500",
         .mMeasured = std::format("{:.1f} %", 100.0 * furthestUnder500),
         .mLimit = std::format("at most {:.0f} %", 100.0 * kFurthestStrayUnder500),
         .mWithin = furthestUnder500 <= kFurthestStrayUnder500},
        ShareLine("Phases of 500 or more over their limit", overFrom500, from500, 0.0),
        ShareLine("Settlements of 500 or more in all over their limit", settlementsOver,
                  settlements, 0.0)};
    for (auto& [group, strays] : ofExample) {
        std::ranges::sort(strays);
        const double middle = strays[(strays.size() - 1) / 2];
        lines.push_back({.mWhat = std::format("Middle stray of {}", group),
                         .mMeasured = std::format("{:+.1f} %", 100.0 * middle),
                         .mLimit = std::format("within {:.0f} %", 100.0 * kMiddleStrayWithin),
                         .mWithin = std::abs(middle) <= kMiddleStrayWithin});
    }
    return lines;
}

/// The most failures of one Settlement that the summary shows: one mistake often comes with many.
inline constexpr std::size_t kFailuresShown = 3;

/// The summary of a run over `results` in Markdown, for the page of the run on GitHub: how many
/// Settlements passed, the new mistakes with what makes each again, the known mistakes that pass
/// again, and the limits on the number of Main Buildings.
[[nodiscard]] inline std::string SummaryOf(std::span<const NightlyResult> results,
                                           const KnownMistakes& known) {
    const Verdict verdict = Judge(results, known);
    std::string text =
        std::format("## The eight checks: {}\n\n"
                    "| Settlements | |\n|---|---|\n"
                    "| Checked | {} |\n| Passed | {} |\n| New mistakes | {} |\n"
                    "| Known mistakes that still fail | {} |\n"
                    "| Known mistakes that pass again | {} |\n",
                    verdict.mNew.empty() ? "no new mistake"
                                         : std::format("{} with new mistakes", verdict.mNew.size()),
                    results.size(), verdict.mPassed, verdict.mNew.size(), verdict.mKnown.size(),
                    verdict.mPassAgain.size());
    if (!verdict.mNew.empty()) {
        text += "\n### New mistakes\n\n";
    }
    for (const NightlyResult* result : verdict.mNew) {
        const Listed& listed = result->mNightly.mListed;
        text += std::format("- **{}**: `{}`{}\n", listed.mName, CommandOf(listed.mSettings),
                            result->mNightly.mSliders
                                ? ", with random Slider positions, which only its Settlement File "
                                  "has"
                                : "");
        for (std::size_t i = 0; i < std::min(result->mFailures.size(), kFailuresShown); ++i) {
            text += std::format("  - {}\n", result->mFailures[i]);
        }
        if (result->mFailures.size() > kFailuresShown) {
            text += std::format("  - and {} more\n", result->mFailures.size() - kFailuresShown);
        }
    }
    if (!verdict.mPassAgain.empty()) {
        text += "\n### Known mistakes that pass again\n\nTake their lines out of "
                "`tests/settlements/nightly-known-mistakes.txt`:\n\n";
    }
    for (const NightlyResult* result : verdict.mPassAgain) {
        const std::string& name = result->mNightly.mListed.mName;
        text += std::format("- {} #{}\n", name, known.find(name)->second);
    }
    text += "\n### The number of Main Buildings\n\nOf the Settlements without random Slider "
            "positions. A limit that is missed doesn't make the run fail.\n\n"
            "| | Measured | Limit | |\n|---|---|---|---|\n";
    for (const StrayLine& line : StrayLines(results)) {
        text += std::format("| {} | {} | {} | {} |\n", line.mWhat, line.mMeasured, line.mLimit,
                            line.mWithin ? "within" : "**missed**");
    }
    return text;
}

} // namespace SettlementList
