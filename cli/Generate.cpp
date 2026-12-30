#include "Generate.hpp"

#include "Files.hpp"
#include "Messages.hpp"

#include <CityGrammar/Executor.hpp>
#include <CityGrammar/Log.hpp>
#include <CityGrammar/Plan.hpp>
#include <CityGrammar/Result.hpp>
#include <CityGrammar/RuleFiles.hpp>
#include <CityGrammar/Settlement.hpp>
#include <CityGrammar/SettlementFile.hpp>
#include <CityGrammar/SettlementSettings.hpp>

#include <algorithm>
#include <array>
#include <charconv>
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

/// The words of the fact `rank` as a sentence lists them: "village, small_town, … and big_city".
std::string RankWordList() {
    std::string list;
    for (std::size_t i = 0; i < kRankWords.size(); ++i) {
        if (i + 1 == kRankWords.size()) {
            list += " and ";
        } else if (i > 0) {
            list += ", ";
        }
        list += kRankWords.at(i);
    }
    return list;
}

namespace {

/// What the Plan is written as, from the ending of its file name.
enum class PlanFormat : std::uint8_t { Png, Svg };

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

/// The settings of the Settlement that `options` ask for.
Result<CityGrammar::SettlementSettings> ReadSettings(const GenerateOptions& options) {
    CityGrammar::SettlementSettings settings{.mSeed = options.mSeed, .mBorough = options.mBorough};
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

/// The format that the ending of the Plan's file name asks for, in any case.
Result<PlanFormat> PlanFormatOf(std::string_view path) {
    std::string ending = PathOf(path).extension().string();
    std::ranges::transform(ending, ending.begin(), [](char letter) {
        return letter >= 'A' && letter <= 'Z' ? static_cast<char>(letter - 'A' + 'a') : letter;
    });
    if (ending == ".png") {
        return PlanFormat::Png;
    }
    if (ending == ".svg") {
        return PlanFormat::Svg;
    }
    return SettingsMistake(std::format("--plan \"{}\": the Plan is written as .png or .svg, so the "
                                       "file name has to end in one of them.",
                                       path));
}

/// The bytes of the Plan of `settlement` as a file of `format`.
Result<std::vector<std::uint8_t>> EncodePlan(const CityGrammar::Settlement& settlement,
                                             PlanFormat format, CityGrammar::Executor& executor,
                                             CityGrammar::LogSink& logSink) {
    const CityGrammar::Plan plan = CityGrammar::MakePlan(settlement, &logSink);
    if (format == PlanFormat::Svg) {
        return CityGrammar::EncodeSvg(plan, CityGrammar::kDefaultPlanSidePx);
    }
    return CityGrammar::EncodePng(
        CityGrammar::RasterisePlan(plan, CityGrammar::kDefaultPlanSidePx, &executor, &logSink));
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

/// The Settlement File of --open, read, or the settings and the --rules file of `options`.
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
    Result<SettlementSettings> settings = ReadSettings(options);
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

/// The place in the list of Rule Files that MakeSettlement names a Rule File with a mistake by, at
/// the start of `message`, such as "Rule File 0: ", taken out of it. None, and `message` stays as
/// it is, when it starts otherwise.
std::optional<std::size_t> TakePlaceOfRuleFile(std::string& message) {
    constexpr std::string_view kStart = "Rule File ";
    if (!message.starts_with(kStart)) {
        return std::nullopt;
    }
    std::size_t place = 0;
    const char* const first = message.data() + kStart.size();
    const char* const last = message.data() + message.size();
    const auto [end, error] = std::from_chars(first, last, place);
    if (error != std::errc{} || std::string_view(end, last).substr(0, 2) != ": ") {
        return std::nullopt;
    }
    message.erase(0, static_cast<std::size_t>(end - message.data()) + 2);
    return place;
}

/// Prints `error` on stderr, with the file, line and column it is at, or its key path, and
/// returns the exit code 1. A mistake in a Rule File or a Settlement File names the file by the
/// path that `options` give it, and one in a Rule File of the Settlement File names its Era.
/// `ruleFiles` are the Rule Files of the source, which stood first among those MakeSettlement got.
int PrintGenerateError(const Error& error, const GenerateOptions& options,
                       std::span<const RuleFileText> ruleFiles) {
    if (error.mCode == ErrorCode::SettlementFileInvalid) {
        return PrintError(error, PlaceInFile(options.mOpen, error));
    }
    if (error.mCode != ErrorCode::RuleFileInvalid) {
        return PrintError(error);
    }
    Error named = error;
    const std::optional<std::size_t> place = TakePlaceOfRuleFile(named.mMessage);
    if (!place) {
        // CheckRuleFile's mistake in the --rules file, which --save checks first.
        return PrintError(error, PlaceInFile(options.mRules, error));
    }
    if (*place >= ruleFiles.size()) {
        // A built-in Rule File, which only a bug can give a mistake: it keeps its name.
        return PrintError(error);
    }
    if (options.mOpen.empty()) {
        return PrintError(named, PlaceInFile(options.mRules, named));
    }
    std::string where =
        std::format("{}: the Rule File of the Era \"{}\" in it, at line {}, column {}, counted "
                    "within that Rule File: ",
                    options.mOpen, ruleFiles[*place].mEra, named.mLine, named.mColumn);
    if (!named.mKeyPath.empty()) {
        where += named.mKeyPath + ": ";
    }
    return PrintError(named, where);
}

} // namespace

int Generate(const GenerateOptions& options) {
    std::vector<RuleFileText> ruleFiles;
    const auto fail = [&](const Error& error) {
        return PrintGenerateError(error, options, ruleFiles);
    };
    std::optional<PlanFormat> planFormat;
    if (!options.mPlan.empty()) {
        // Before the work, so that a wrong ending doesn't cost a Settlement.
        const Result<PlanFormat> format = PlanFormatOf(options.mPlan);
        if (!format) {
            return fail(format.error());
        }
        planFormat = *format;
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
    if (!options.mSave.empty()) {
        const Result<std::string> text = WriteSettlementFile(
            SettlementFile{.mSettings = source->mSettings, .mRuleFiles = ruleFiles});
        if (!text) {
            return fail(text.error());
        }
        if (const Result<void> written = WriteFile(options.mSave, "--save", text.value());
            !written) {
            return fail(written.error());
        }
    }
    if (planFormat) {
        const Result<std::vector<std::uint8_t>> bytes =
            EncodePlan(settlement.value(), *planFormat, pool, logSink);
        if (!bytes) {
            return fail(bytes.error());
        }
        // The bytes of a PNG, written as they are.
        const std::string_view plan(reinterpret_cast<const char*>(bytes->data()), bytes->size());
        if (const Result<void> written = WriteFile(options.mPlan, "--plan", plan); !written) {
            return fail(written.error());
        }
    }
    return EXIT_SUCCESS;
}

} // namespace CityGrammar::Cli
