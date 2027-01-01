#pragma once

#include "Exports.hpp"

#include <CityGrammar/SettlementSettings.hpp>

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

// The command `generate`.

namespace CityGrammar::Cli {

/// The words of the fact `rank` as a sentence lists them: "village, small_town, … and big_city".
[[nodiscard]] std::string RankWordList();

/// The word of the fact `rank` for `rank`, such as "small_town", as `--phase` takes it.
[[nodiscard]] std::string_view RankWord(CityGrammar::Rank rank);

/// What the command `generate` was asked for, as the arguments spell it.
struct GenerateOptions {
    /// The Era of the one Phase of --era, or empty.
    std::string mEra;
    /// How many Main Buildings the one Phase of --main-buildings asks for, or none.
    std::optional<std::int64_t> mMainBuildings;
    /// The text of each --phase, as "Era:Main Buildings[:District Kind[:Rank]]", oldest first.
    std::vector<std::string> mPhases;
    /// The seed that every random value comes from.
    std::uint64_t mSeed = 0;
    /// Whether the Settlement is a Borough.
    bool mBorough = false;
    /// The text of --river, such as "side=west,distance=280", maybe empty, or none without a river.
    std::optional<std::string> mRiver;
    /// The text of --railway, such as "side=east", maybe empty, or none without a railway.
    std::optional<std::string> mRailway;
    /// The Rule File to use in place of the built-in one for its Era, or empty.
    std::string mRules;
    /// The files of the exports and how they are made.
    ExportOptions mExports;
    /// The Settlement File to write the Settlement to, or empty.
    std::string mSave;
    /// The Settlement File to make the Settlement from, in place of the settings and --rules, or
    /// empty.
    std::string mOpen;
    /// The title of the Preset to make the Settlement from, in place of the settings, or empty.
    std::string mPreset;
};

/// Makes the Settlement that `options` ask for, prints the table of its Phases, and writes its
/// Settlement File and its exports when asked to. A mistake in the options of the exports is found
/// before the Settlement is made, and every file is made before any is written, so that one that
/// can't be made leaves none behind. Returns the exit code: 0 when it is made, and 1 after a
/// message on stderr for a mistake in the settings or the exports, in a Rule File or in the
/// Settlement File, an export that can't be made, or a file that can't be written.
[[nodiscard]] int Generate(const GenerateOptions& options);

} // namespace CityGrammar::Cli
