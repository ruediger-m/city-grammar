#include "Generate.hpp"

#include "Exports.hpp"
#include "Files.hpp"
#include "Messages.hpp"
#include "PresetCommands.hpp"
#include "Words.hpp"

#include <CityGrammar/Executor.hpp>
#include <CityGrammar/Log.hpp>
#include <CityGrammar/Result.hpp>
#include <CityGrammar/RuleFiles.hpp>
#include <CityGrammar/Settlement.hpp>
#include <CityGrammar/SettlementFile.hpp>
#include <CityGrammar/SettlementSettings.hpp>

#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <format>
#include <iostream>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

namespace CityGrammar::Cli {

namespace {

/// The words of the fact `rank`, in the order of Rank, as SettlementSettings.hpp lists them.
constexpr std::array<std::string_view, 4> kRankWords = {"village", "small_town",
                                                        "middle_sized_town", "big_city"};

} // namespace

std::string RankWordList() {
    return SentenceList(std::vector<std::string>(kRankWords.begin(), kRankWords.end()));
}

namespace {

/// The word's Rank, or none when it isn't one of the words of the fact `rank`.
std::optional<CityGrammar::Rank> RankOfWord(std::string_view word) {
    const auto found = std::ranges::find(kRankWords, word);
    if (found == kRankWords.end()) {
        return std::nullopt;
    }
    return static_cast<CityGrammar::Rank>(found - kRankWords.begin());
}

/// The word of the fact `rank` for `rank`.
std::string_view RankWord(CityGrammar::Rank rank) {
    const auto index = static_cast<std::size_t>(rank);
    return index < kRankWords.size() ? kRankWords.at(index) : "unknown";
}

/// The whole number that is all of `text`, or none.
std::optional<std::int64_t> WholeNumber(std::string_view text) {
    std::int64_t number = 0;
    const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), number);
    if (error != std::errc{} || end != text.data() + text.size() || text.empty()) {
        return std::nullopt;
    }
    return number;
}

/// Splits `text` at each colon.
std::vector<std::string_view> SplitAtColons(std::string_view text) {
    std::vector<std::string_view> parts;
    for (std::size_t start = 0;;) {
        const std::size_t colon = text.find(':', start);
        parts.push_back(text.substr(start, colon - start));
        if (colon == std::string_view::npos) {
            return parts;
        }
        start = colon + 1;
    }
}

/// The settings of one Phase from the text of a `--phase`: the Era and the Main Buildings, then,
/// optionally, the District Kind and the Rank, separated by colons. An empty District Kind leaves
/// the choice to the Rule File, as no District Kind does.
Result<CityGrammar::PhaseSettings> ReadPhase(std::string_view text) {
    const std::vector<std::string_view> parts = SplitAtColons(text);
    const auto mistake = [&](std::string_view why) {
        return SettingsMistake(std::format("--phase \"{}\": {} It takes "
                                           "\"Era:Main Buildings[:District Kind[:Rank]]\".",
                                           text, why));
    };
    if (parts.size() < 2 || parts.size() > 4) {
        return mistake("it has to have two to four parts.");
    }
    CityGrammar::PhaseSettings phase{.mEra = std::string(parts[0])};
    if (phase.mEra.empty()) {
        return mistake("the Era is missing.");
    }
    const std::optional<std::int64_t> mainBuildings = WholeNumber(parts[1]);
    if (!mainBuildings) {
        return mistake(std::format("\"{}\" is not a whole number of Main Buildings.", parts[1]));
    }
    phase.mMainBuildings = *mainBuildings;
    if (parts.size() > 2 && !parts[2].empty()) {
        phase.mDistrictKind = std::string(parts[2]);
    }
    if (parts.size() > 3) {
        phase.mRank = RankOfWord(parts[3]);
        if (!phase.mRank) {
            return mistake(
                std::format("\"{}\" is not a Rank: the Ranks are {}.", parts[3], RankWordList()));
        }
    }
    return phase;
}

/// The words of the sides of the Centre, in the order of CompassSide, as SettlementSettings.hpp
/// lists them.
constexpr std::array<std::string_view, 4> kSideWords = {"north", "east", "south", "west"};

/// The values of a --river or a --railway: those that stand in its text.
struct LineOptionValues {
    std::optional<CityGrammar::CompassSide> mSide;
    std::optional<double> mDistanceM;
    std::optional<double> mWidthM;
};

/// The finite number that is all of `text`, whole or with decimals, or none.
std::optional<double> Number(std::string_view text) {
    double number = 0.0;
    const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), number);
    if (error != std::errc{} || end != text.data() + text.size() || text.empty() ||
        !std::isfinite(number)) {
        return std::nullopt;
    }
    return number;
}

/// The values in the text of the option `option`, --river or --railway: names and values joined by
/// `=` and separated by commas, in any order, each name at most once. `width` stands only for
/// --river, as `withWidth` says.
Result<LineOptionValues> ReadLine(std::string_view option, std::string_view text, bool withWidth) {
    const std::string takes =
        withWidth ? std::format("side=north|east|south|west, distance=metres from {} to {} and "
                                "width=metres from {} to {}, separated by commas, each of them or "
                                "none, such as side=west,distance=280,width=50",
                                kLeastLineDistanceM, kMostLineDistanceM, kLeastWaterWidthM,
                                kMostWaterWidthM)
                  : std::format("side=north|east|south|west and distance=metres from {} to {}, "
                                "separated by a comma, each of them or none, such as "
                                "side=east,distance=430",
                                kLeastLineDistanceM, kMostLineDistanceM);
    const auto mistake = [&](std::string_view why) {
        return SettingsMistake(std::format("{} \"{}\": {} It takes {}.", option, text, why, takes));
    };
    LineOptionValues values;
    if (text.empty()) {
        return values;
    }
    std::vector<std::string_view> seen;
    for (std::size_t start = 0;;) {
        const std::size_t comma = text.find(',', start);
        const std::string_view part = text.substr(start, comma - start);
        const std::size_t equals = part.find('=');
        if (equals == std::string_view::npos) {
            return mistake(std::format("\"{}\" has no \"=\" between a name and its value.", part));
        }
        const std::string_view name = part.substr(0, equals);
        const std::string_view value = part.substr(equals + 1);
        if (name != "side" && name != "distance" && (name != "width" || !withWidth)) {
            return mistake(std::format("there is no value called \"{}\".", name));
        }
        if (std::ranges::find(seen, name) != seen.end()) {
            return mistake(std::format("\"{}\" stands twice.", name));
        }
        seen.push_back(name);
        if (name == "side") {
            const auto found = std::ranges::find(kSideWords, value);
            if (found == kSideWords.end()) {
                return mistake(std::format("there is no side \"{}\".", value));
            }
            values.mSide = static_cast<CityGrammar::CompassSide>(found - kSideWords.begin());
        } else {
            const std::optional<double> metres = Number(value);
            if (!metres) {
                return mistake(
                    std::format("the {} \"{}\" is not a number of metres.", name, value));
            }
            (name == "distance" ? values.mDistanceM : values.mWidthM) = metres;
        }
        if (comma == std::string_view::npos) {
            return values;
        }
        start = comma + 1;
    }
}

/// Adds the river and the railway of `options`, each if it is asked for, to `settings`.
Result<void> ReadLines(const GenerateOptions& options, CityGrammar::SettlementSettings& settings) {
    if (options.mRiver) {
        const Result<LineOptionValues> river = ReadLine("--river", *options.mRiver, true);
        if (!river) {
            return Unexpected(river.error());
        }
        settings.mRiver = CityGrammar::RiverSettings{
            .mSide = river->mSide, .mDistanceM = river->mDistanceM, .mWidthM = river->mWidthM};
    }
    if (options.mRailway) {
        const Result<LineOptionValues> railway = ReadLine("--railway", *options.mRailway, false);
        if (!railway) {
            return Unexpected(railway.error());
        }
        settings.mRailway = CityGrammar::RailwaySettings{.mSide = railway->mSide,
                                                         .mDistanceM = railway->mDistanceM};
    }
    return {};
}

/// The settings of the Settlement that `options` ask for.
Result<CityGrammar::SettlementSettings> ReadSettings(const GenerateOptions& options) {
    CityGrammar::SettlementSettings settings{.mSeed = options.mSeed, .mBorough = options.mBorough};
    if (Result<void> lines = ReadLines(options, settings); !lines) {
        return Unexpected(std::move(lines).error());
    }
    if (options.mPhases.empty()) {
        if (options.mEra.empty() || !options.mMainBuildings) {
            return SettingsMistake("generate needs --era and --main-buildings, or --phase.");
        }
        settings.mPhases.push_back(
            {.mEra = options.mEra, .mMainBuildings = *options.mMainBuildings});
        return settings;
    }
    for (const std::string& text : options.mPhases) {
        Result<CityGrammar::PhaseSettings> phase = ReadPhase(text);
        if (!phase) {
            return Unexpected(std::move(phase).error());
        }
        settings.mPhases.push_back(std::move(phase).value());
    }
    return settings;
}

/// The number of characters that a terminal shows for UTF-8 `text`, such as "Gründerzeit": every
/// byte that doesn't continue a character.
std::size_t ShownWidth(std::string_view text) {
    return static_cast<std::size_t>(std::ranges::count_if(
        text, [](char byte) { return (static_cast<unsigned char>(byte) & 0xC0U) != 0x80U; }));
}

/// The table of the Settlement's Phases: for each, its Era, District Kinds and Rank, and the Main
/// Buildings it asked for and made. Each column is as wide as its widest cell.
std::string PhaseTable(std::span<const CityGrammar::SettlementPhase> phases) {
    std::vector<std::array<std::string, 6>> rows;
    rows.push_back({"Phase", "Era", "District Kinds", "Rank", "Asked", "Made"});
    for (std::size_t i = 0; i < phases.size(); ++i) {
        const CityGrammar::SettlementPhase& phase = phases[i];
        std::string kinds;
        for (const std::string& kind : phase.mDistrictKinds) {
            kinds += (kinds.empty() ? "" : ", ") + kind;
        }
        rows.push_back(
            {std::to_string(i + 1), phase.mEra, kinds, std::string(RankWord(phase.mRank)),
             std::to_string(phase.mMainBuildingsAsked), std::to_string(phase.mMainBuildingsMade)});
    }
    std::array<std::size_t, 6> widths{};
    for (const auto& row : rows) {
        for (std::size_t column = 0; column < row.size(); ++column) {
            widths.at(column) = std::max(widths.at(column), ShownWidth(row.at(column)));
        }
    }
    std::string table;
    for (const auto& row : rows) {
        std::string line;
        for (std::size_t column = 0; column < row.size(); ++column) {
            const std::string& cell = row.at(column);
            const std::string padding(widths.at(column) - ShownWidth(cell), ' ');
            // Text stands on the left, numbers on the right, as their headings do.
            const bool rightAligned = column == 0 || column >= 4;
            line += (column == 0 ? "" : "  ") + (rightAligned ? padding + cell : cell + padding);
        }
        line.erase(line.find_last_not_of(' ') + 1);
        table += line + '\n';
    }
    return table;
}

/// Where a Settlement comes from: its settings and the Rule Files that take the place of the
/// built-in ones for their Eras.
struct Source {
    SettlementSettings mSettings = {};
    std::vector<RuleFileText> mRuleFiles = {};
};

/// The Settlement File of --open, read, or the settings or the Preset of `options`, with its
/// --rules file.
Result<Source> ReadSource(const GenerateOptions& options) {
    if (!options.mOpen.empty()) {
        Result<std::string> text = ReadFile(options.mOpen, "--open");
        if (!text) {
            return Unexpected(std::move(text).error());
        }
        Result<SettlementFile> file = ReadSettlementFile(text.value());
        if (!file) {
            return Unexpected(std::move(file).error());
        }
        return Source{.mSettings = std::move(file->mSettings),
                      .mRuleFiles = std::move(file->mRuleFiles)};
    }
    Result<SettlementSettings> settings =
        options.mPreset.empty() ? ReadSettings(options) : SettingsOfPreset(options.mPreset);
    if (!settings) {
        return Unexpected(std::move(settings).error());
    }
    Source source{.mSettings = std::move(settings).value()};
    if (!options.mRules.empty()) {
        Result<std::string> text = ReadFile(options.mRules, "--rules");
        if (!text) {
            return Unexpected(std::move(text).error());
        }
        std::string era;
        if (!options.mSave.empty()) {
            // The Settlement File keeps the Rule File with its Era, and keeps none that a
            // Settlement can't be made with.
            Result<CheckedRuleFile> checked = CheckRuleFile(text.value());
            if (!checked) {
                return Unexpected(std::move(checked).error());
            }
            era = std::move(checked->mEra);
        }
        source.mRuleFiles.push_back({.mEra = std::move(era), .mText = std::move(text).value()});
    }
    return source;
}

/// Prints `error` on stderr, with the file, line and column it is at, or its key path, and
/// returns the exit code 1. A mistake in a Rule File or a Settlement File names the file by the
/// path that `options` give it, and one in a Rule File of the Settlement File names its Era.
/// `ruleFiles` are the Rule Files of the source, which stood first among those MakeSettlement got.
int PrintGenerateError(const Error& error, const GenerateOptions& options,
                       std::span<const RuleFileText> ruleFiles) {
    // Without --open, it is a mistake in a Preset, which only a bug can give: its message names it.
    if (error.mCode == ErrorCode::SettlementFileInvalid && !options.mOpen.empty()) {
        return PrintError(error, PlaceInFile(options.mOpen, error));
    }
    if (error.mCode != ErrorCode::RuleFileInvalid) {
        return PrintError(error);
    }
    if (!error.mRuleFile) {
        // CheckRuleFile's mistake in the --rules file, which --save checks first.
        return PrintError(error, PlaceInFile(options.mRules, error));
    }
    const std::uint32_t place = *error.mRuleFile;
    if (place >= ruleFiles.size()) {
        // A built-in Rule File, which only a bug can give a mistake: it is named by its place.
        return PrintError(error, std::format("{}Rule File {}: ", KeyPathOf(error), place));
    }
    if (options.mOpen.empty()) {
        return PrintError(error, PlaceInFile(options.mRules, error));
    }
    const std::string where = std::format(
        "{}: the Rule File of the Era \"{}\" in it, at line {}, column {}, counted "
        "within that Rule File: {}",
        options.mOpen, ruleFiles[place].mEra, error.mLine, error.mColumn, KeyPathOf(error));
    return PrintError(error, where);
}

} // namespace

int Generate(const GenerateOptions& options) {
    std::vector<RuleFileText> ruleFiles;
    const auto fail = [&](const Error& error) {
        return PrintGenerateError(error, options, ruleFiles);
    };
    // Before the work, so that a mistake in them doesn't cost a Settlement.
    const Result<Exports> exports =
        ReadExports(options.mExports,
                    {.mSave = options.mSave, .mOpen = options.mOpen, .mRules = options.mRules});
    if (!exports) {
        return fail(exports.error());
    }
    Result<Source> source = ReadSource(options);
    if (!source) {
        return fail(source.error());
    }
    ruleFiles = std::move(source->mRuleFiles);
    // MakeSettlement builds each Era with the first Rule File for it, so those of the source
    // stand before the built-in ones.
    std::vector<std::string_view> texts;
    for (const RuleFileText& file : ruleFiles) {
        texts.push_back(file.mText);
    }
    for (const BuiltInRuleFile& file : BuiltInRuleFiles()) {
        texts.push_back(file.mText);
    }

    ThreadPool pool;
    StderrLogSink logSink;
    const Result<Settlement> settlement = MakeSettlement(source->mSettings, texts, &pool, &logSink);
    if (!settlement) {
        return fail(settlement.error());
    }
    std::cout << PhaseTable(settlement->Phases()) << std::flush;
    // Every file is made before any is written, so that one that can't be made leaves none behind.
    std::string settlementFile;
    if (!options.mSave.empty()) {
        Result<std::string> text = WriteSettlementFile(
            SettlementFile{.mSettings = source->mSettings, .mRuleFiles = ruleFiles});
        if (!text) {
            return fail(text.error());
        }
        settlementFile = std::move(text).value();
    }
    const Result<std::vector<MadeExport>> made =
        MakeExports(options.mExports, *exports, settlement.value(), pool, logSink);
    if (!made) {
        return fail(made.error());
    }
    if (!options.mSave.empty()) {
        if (const Result<void> written = WriteFile(options.mSave, "--save", settlementFile);
            !written) {
            return fail(written.error());
        }
    }
    if (const Result<void> written = WriteExports(*made); !written) {
        return fail(written.error());
    }
    return EXIT_SUCCESS;
}

} // namespace CityGrammar::Cli
