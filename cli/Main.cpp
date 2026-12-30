#include <CityGrammar/Executor.hpp>
#include <CityGrammar/Log.hpp>
#include <CityGrammar/Plan.hpp>
#include <CityGrammar/Result.hpp>
#include <CityGrammar/RuleFiles.hpp>
#include <CityGrammar/Settlement.hpp>
#include <CityGrammar/SettlementSettings.hpp>

#include <CLI/CLI.hpp>

#include <algorithm>
#include <array>
#include <charconv>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <exception>
#include <filesystem>
#include <format>
#include <fstream>
#include <iostream>
#include <iterator>
#include <optional>
#include <span>
#include <sstream>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

namespace {

using CityGrammar::Error;
using CityGrammar::Result;
using CityGrammar::Unexpected;

/// The name the tool signs its output with: the program's own, from cli/CMakeLists.txt.
constexpr const char* kProgramName = CITY_GRAMMAR_PROGRAM_NAME;

/// The words of the fact `rank`, in the order of Rank, as SettlementSettings.hpp lists them.
constexpr std::array<std::string_view, 4> kRankWords = {"village", "small_town",
                                                        "middle_sized_town", "big_city"};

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

/// What the command `generate` was asked for, as the arguments spell it.
struct GenerateOptions {
    std::string mEra;
    std::optional<std::int64_t> mMainBuildings;
    std::vector<std::string> mPhases;
    std::uint64_t mSeed = 0;
    bool mBorough = false;
    std::string mRules;
    std::string mPlan;
};

/// What the Plan is written as, from the ending of its file name.
enum class PlanFormat : std::uint8_t { Png, Svg };

/// A mistake in the settings, which the tool prints and ends with 1.
Unexpected SettingsMistake(std::string message) {
    return Unexpected(
        Error{.mCode = CityGrammar::ErrorCode::OutOfRange, .mMessage = std::move(message)});
}

/// The path of a file the arguments name. CLI11 has made the arguments UTF-8 (ensure_utf8), and
/// on Windows a path made from a plain string would read them in the system's code page.
std::filesystem::path PathOf(std::string_view utf8) {
    return {std::u8string(utf8.begin(), utf8.end())};
}

/// The word's Rank, or none when it isn't one of the words of the fact `rank`.
std::optional<CityGrammar::Rank> RankOfWord(std::string_view word) {
    const auto* found = std::ranges::find(kRankWords, word);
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

/// The whole text of the file at `path`, byte for byte.
Result<std::string> ReadFile(const std::string& path) {
    std::ifstream file(PathOf(path), std::ios::binary);
    // peek() turns an error in reading, such as of a folder, into badbit. An empty file is a Rule
    // File with mistakes, which MakeSettlement names, though `text << file.rdbuf()` fails for it.
    const bool empty = file.peek() == std::ifstream::traits_type::eof();
    std::ostringstream text;
    if (!empty) {
        text << file.rdbuf();
    }
    if (!file.is_open() || file.bad() || !text) {
        return SettingsMistake(std::format("--rules \"{}\": the file can't be read.", path));
    }
    return std::move(text).str();
}

/// Writes `bytes` into the file at `path`, replacing what was there.
Result<void> WriteFile(const std::string& path, std::span<const std::uint8_t> bytes) {
    std::ofstream file(PathOf(path), std::ios::binary | std::ios::trunc);
    file.write(reinterpret_cast<const char*>(bytes.data()),
               static_cast<std::streamsize>(bytes.size()));
    file.close();
    if (!file) {
        return Unexpected(
            Error{.mCode = CityGrammar::ErrorCode::FileWriteFailed,
                  .mMessage = std::format("--plan \"{}\": the file can't be written.", path)});
    }
    return {};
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

/// Writes the library's warnings, and errors, to stderr, signed with the tool's name.
class StderrLogSink final : public CityGrammar::LogSink {
public:
    [[nodiscard]] CityGrammar::LogLevel HighestLevel() const noexcept override {
        return CityGrammar::LogLevel::Warning;
    }

    void Write(const CityGrammar::LogRecord& record) noexcept override {
        const std::string_view level = CityGrammar::ToString(record.mLevel);
        std::fprintf(stderr, "%s: %.*s: %.*s\n", kProgramName, static_cast<int>(level.size()),
                     level.data(), static_cast<int>(record.mMessage.size()),
                     record.mMessage.data());
    }
};

/// Prints `error` on stderr, with the file, line and column it is at, or its key path, and
/// returns the exit code 1. `rulesPath` is the --rules file, or empty without one; then a mistake
/// in a Rule File, which only a built-in one with a bug could have, keeps the name MakeSettlement
/// gives it.
int PrintError(const Error& error, std::string_view rulesPath) {
    std::string where;
    std::string message = error.mMessage;
    if (error.mCode == CityGrammar::ErrorCode::RuleFileInvalid && !rulesPath.empty()) {
        // Only the --rules file can have a mistake: it is the first Rule File, and MakeSettlement
        // names it by its place, which says nothing to a person who gave its path.
        constexpr std::string_view kFirstRuleFile = "Rule File 0: ";
        if (message.starts_with(kFirstRuleFile)) {
            message.erase(0, kFirstRuleFile.size());
        }
        where = std::format("{}:{}:{}: ", rulesPath, error.mLine, error.mColumn);
        if (!error.mKeyPath.empty()) {
            where += error.mKeyPath + ": ";
        }
    } else if (!error.mKeyPath.empty()) {
        where = error.mKeyPath + ": ";
    }
    std::cerr << kProgramName << ": " << where << message << '\n';
    return EXIT_FAILURE;
}

/// Makes the Settlement that `options` ask for, prints the table of its Phases and writes its
/// Plan. Returns the exit code: 0 when it is made, and 1 after a message on stderr for a mistake
/// in the settings or in the Rule File, or a Plan that can't be written.
int Generate(const GenerateOptions& options) {
    const auto fail = [&](const Error& error) {
        return PrintError(error, options.mRules);
    };
    Result<CityGrammar::SettlementSettings> settings = ReadSettings(options);
    if (!settings) {
        return fail(settings.error());
    }
    std::optional<PlanFormat> planFormat;
    if (!options.mPlan.empty()) {
        // Before the work, so that a wrong ending doesn't cost a Settlement.
        const Result<PlanFormat> format = PlanFormatOf(options.mPlan);
        if (!format) {
            return fail(format.error());
        }
        planFormat = *format;
    }
    std::string rules;
    std::vector<std::string_view> ruleFiles;
    if (!options.mRules.empty()) {
        Result<std::string> text = ReadFile(options.mRules);
        if (!text) {
            return fail(text.error());
        }
        rules = std::move(text).value();
        // MakeSettlement builds each Era with the first Rule File for it, so the --rules file
        // stands before the built-in one of its Era.
        ruleFiles.push_back(rules);
    }
    for (const CityGrammar::BuiltInRuleFile& file : CityGrammar::BuiltInRuleFiles()) {
        ruleFiles.push_back(file.mText);
    }

    CityGrammar::ThreadPool pool;
    StderrLogSink logSink;
    const Result<CityGrammar::Settlement> settlement =
        CityGrammar::MakeSettlement(settings.value(), ruleFiles, &pool, &logSink);
    if (!settlement) {
        return fail(settlement.error());
    }
    std::cout << PhaseTable(settlement->Phases()) << std::flush;
    if (planFormat) {
        const Result<std::vector<std::uint8_t>> bytes =
            EncodePlan(settlement.value(), *planFormat, pool, logSink);
        if (!bytes) {
            return fail(bytes.error());
        }
        if (const Result<void> written = WriteFile(options.mPlan, bytes.value()); !written) {
            return fail(written.error());
        }
    }
    return EXIT_SUCCESS;
}

/// Reads the arguments and answers them. Returns the exit code: 0 for help, the version and a
/// Settlement made; 1, after a message on stderr, for a mistake in the arguments, the settings or a
/// Rule File.
int RunTool(int argc, char** argv) {
    CLI::App app{"Generates Settlements from rules that differ by Era.", kProgramName};
    app.set_version_flag("--version", std::string{kProgramName} + " " + CITY_GRAMMAR_VERSION);
    // On Windows, the arguments come in the system's code page; CLI11 reads them again as UTF-8.
    argv = app.ensure_utf8(argv);

    GenerateOptions options;
    CLI::App* generate = app.add_subcommand(
        "generate", "Makes a Settlement, prints a table of its Phases and writes its Plan.");
    CLI::Option* era = generate->add_option("--era", options.mEra,
                                            "The Era of the one Phase, such as Pre-industrial.");
    CLI::Option* mainBuildings =
        generate->add_option("--main-buildings", options.mMainBuildings,
                             "How many Main Buildings the one Phase asks for: at least 20.");
    generate
        ->add_option("--phase", options.mPhases,
                     std::format("A Phase, in place of --era and --main-buildings, as "
                                 "\"Era:Main Buildings[:District Kind[:Rank]]\", such as "
                                 "\"Pre-industrial:130:grown_town:small_town\". The Ranks are "
                                 "{}. It may stand several times, oldest Phase first.",
                                 RankWordList()))
        ->excludes(era)
        ->excludes(mainBuildings);
    generate->add_option("--seed", options.mSeed, "The seed that every random value comes from.")
        ->capture_default_str();
    generate->add_flag("--borough", options.mBorough,
                       "The Settlement is a Borough, a piece of a larger city.");
    generate->add_option("--rules", options.mRules,
                         "A Rule File in place of the built-in one for its Era.");
    generate->add_option("--plan", options.mPlan,
                         "Writes the Plan to this file, a .png or a .svg.");

    try {
        app.parse(argc, argv);
    } catch (const CLI::ParseError& error) {
        // Help and the version come as ParseErrors too, and exit with 0. Every other one is a
        // mistake in the settings, such as a --seed that is no number, and exits with 1 as the
        // mistakes that the tool finds itself do, not with CLI11's own code for it.
        return app.exit(error) == EXIT_SUCCESS ? EXIT_SUCCESS : EXIT_FAILURE;
    }
    if (generate->parsed()) {
        return Generate(options);
    }
    // Without a command, such as without any argument, CLI11 would end without a word.
    std::cout << app.help();
    return EXIT_SUCCESS;
}

} // namespace

int main(int argc, char** argv) {
    // CLI11 and the standard library may throw, and an exception that left main would end in
    // std::terminate without a word.
    try {
        return RunTool(argc, argv);
    } catch (const std::exception& error) {
        std::fprintf(stderr, "%s: %s\n", kProgramName, error.what());
    } catch (...) {
        std::fprintf(stderr, "%s: unknown error\n", kProgramName);
    }
    return EXIT_FAILURE;
}
