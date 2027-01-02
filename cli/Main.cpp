#include "Generate.hpp"
#include "Messages.hpp"
#include "PresetCommands.hpp"
#include "RuleFileCommands.hpp"

#include <CityGrammar/SettlementSettings.hpp>

#include <CLI/CLI.hpp>

#include <cstdio>
#include <cstdlib>
#include <exception>
#include <format>
#include <iostream>
#include <optional>
#include <string>

namespace {

using CityGrammar::Cli::kProgramName;

/// Reads the arguments and answers them. Returns the exit code: 0 for help, the version and a
/// command that did its work; 1, after a message on stderr, for a mistake in the arguments, the
/// settings, a Rule File or a Settlement File.
int RunTool(int argc, char** argv) {
    CLI::App app{"Generates Settlements from rules that differ by Era.", kProgramName};
    app.set_version_flag("--version", std::string{kProgramName} + " " + CITY_GRAMMAR_VERSION);
    // On Windows, the arguments come in the system's code page; CLI11 reads them again as UTF-8.
    argv = app.ensure_utf8(argv);

    CityGrammar::Cli::GenerateOptions options;
    CLI::App* generate = app.add_subcommand(
        "generate", "Makes a Settlement, prints a table of its Phases and writes the files asked "
                    "for: its Settlement File, its Plan, its Map and its GLB file. Any file name "
                    "works: the option says what the file is.");
    CLI::Option* era = generate->add_option("--era", options.mEra,
                                            "The Era of a Settlement of one Phase, such as "
                                            "Pre-industrial or Gründerzeit.");
    CLI::Option* mainBuildings =
        generate->add_option("--main-buildings", options.mMainBuildings,
                             "How many Main Buildings a Settlement of one Phase asks "
                             "for: at least 20.");
    CLI::Option* phase =
        generate
            ->add_option("--phase", options.mPhases,
                         std::format("A Phase, in place of --era and --main-buildings, as "
                                     "\"Era:Main Buildings[:District Kind[:Rank]]\", such as "
                                     "\"Pre-industrial:130:grown_town:small_town\". The Ranks are "
                                     "{}. It may stand several times, oldest Phase first, for a "
                                     "Settlement of several Phases, such as --phase "
                                     "Pre-industrial:130:grown_town:small_town --phase "
                                     "Gründerzeit:900. The first Phase may be of any Era.",
                                     CityGrammar::Cli::RankWordList()))
            ->excludes(era)
            ->excludes(mainBuildings);
    CLI::Option* seed =
        generate
            ->add_option("--seed", options.mSeed, "The seed that every random value comes from.")
            ->capture_default_str();
    CLI::Option* borough = generate->add_flag(
        "--borough", options.mBorough, "The Settlement is a Borough, a piece of a larger city.");
    std::string riverText;
    CLI::Option* river =
        generate
            ->add_option("--river", riverText,
                         std::format("The Settlement has a river, alone or with values separated "
                                     "by commas, in any order, such as "
                                     "side=west,distance=280,width=50: side, the side of the "
                                     "Centre where its middle lies, north, east, south or west; "
                                     "distance, from the Centre to its middle, {} to {} m; width, "
                                     "the width of the water, {} to {} m. The program chooses "
                                     "each that is left out. Only a Settlement of one Phase of the "
                                     "Era Pre-industrial can have a river yet, which no street "
                                     "crosses.",
                                     CityGrammar::kLeastLineDistanceM,
                                     CityGrammar::kMostLineDistanceM,
                                     CityGrammar::kLeastWaterWidthM, CityGrammar::kMostWaterWidthM))
            ->expected(0, 1);
    std::string railwayText;
    CLI::Option* railway =
        generate
            ->add_option("--railway", railwayText,
                         std::format("The Settlement has a railway, alone or with values "
                                     "separated by a comma, in any order, such as "
                                     "side=east,distance=430: side, the side of the Centre where "
                                     "its middle lies, north, east, south or west; distance, from "
                                     "the Centre to its middle, {} to {} m. The program chooses "
                                     "each that is left out. A Settlement with a railway can't be "
                                     "made yet.",
                                     CityGrammar::kLeastLineDistanceM,
                                     CityGrammar::kMostLineDistanceM))
            ->expected(0, 1);
    CLI::Option* rules = generate->add_option(
        "--rules", options.mRules, "A Rule File in place of the built-in one for its Era.");
    CityGrammar::Cli::ExportOptions& exports = options.mExports;
    generate->add_option("--svg", exports.mSvg,
                         "Writes the Plan to this file as an SVG, such as town.svg, with the "
                         "values that say how the Settlement was made in it.");
    generate->add_option("--png", exports.mPng,
                         "Writes the Plan to this file as a PNG, such as town.png, with the "
                         "values that say how the Settlement was made in it.");
    generate->add_option("--map", exports.mMap,
                         "Writes the Map to this file, an HTML file to print, such as town.html.");
    generate->add_option(
        "--glb", exports.mGlb,
        "Writes the Settlement in 3D to this file as a GLB file, such as town.glb.");
    generate->add_option("--style", exports.mStyle,
                         "The style of the Plan and of the Map: coloured, black_plan or by_era. "
                         "Default: coloured.");
    generate->add_flag("--no-scale-bar", exports.mNoScaleBar,
                       "Leaves the scale bar out of --svg and --png. Default: with a scale bar.");
    generate->add_flag("--no-surroundings", exports.mNoSurroundings,
                       "Leaves the Surroundings of a Borough, the pale streets, Blocks and "
                       "buildings beyond its edge, out of --svg, --png, --map and --glb. It does "
                       "nothing for a Settlement that isn't a Borough, and isn't saved in the "
                       "Settlement File. Default: with the Surroundings.");
    generate->add_option("--title", exports.mTitle,
                         "The title of the Map. Default: the kind of place, such as Village or "
                         "Borough.");
    generate->add_option("--paper", exports.mPaper,
                         "The paper of the Map, always landscape: A4, A3, A2, A1 or A0. Default: "
                         "A3.");
    generate->add_option("--detail", exports.mDetail,
                         "How much each building of the GLB file shows: simpler, walls_and_roofs "
                         "or full. Default: simpler.");
    // Gone, and hidden from the help: the tool only says what took its place.
    generate->add_option("--plan", exports.mPlan)->group("");
    generate->add_option("--save", options.mSave,
                         "Writes the Settlement File to this file, such as town.citygrammar, with "
                         "the --rules file in it unless it is the built-in one.");
    CLI::Option* open =
        generate
            ->add_option("--open", options.mOpen,
                         "Makes the Settlement of this Settlement File, in place of --era, "
                         "--main-buildings, --phase, --seed, --borough, --river, --railway and "
                         "--rules. Its Rule Files "
                         "take the place of the built-in ones for their Eras.")
            ->excludes(era)
            ->excludes(mainBuildings)
            ->excludes(phase)
            ->excludes(seed)
            ->excludes(borough)
            ->excludes(river)
            ->excludes(railway)
            ->excludes(rules);
    generate
        ->add_option("--preset", options.mPreset,
                     "Makes the Settlement of this Preset, by its title in capital or small "
                     "letters, such as \"Small town\", in place of --era, --main-buildings, "
                     "--phase, --seed, --borough, --river and --railway. `city-grammar presets` "
                     "lists them. It goes with --rules, --save and the exports, and --save writes "
                     "its settings as an ordinary Settlement File.")
        ->excludes(era)
        ->excludes(mainBuildings)
        ->excludes(phase)
        ->excludes(seed)
        ->excludes(borough)
        ->excludes(river)
        ->excludes(railway)
        ->excludes(open);

    CLI::App* presets = app.add_subcommand(
        "presets", "Lists the Presets, ready-made Settlements to start from: the title of each, "
                   "and how many Main Buildings its Phases ask for together. `city-grammar "
                   "generate --preset \"Small town\"` makes one.");

    std::optional<std::string> ruleFileEra;
    CLI::App* printRules = app.add_subcommand(
        "rules", "Lists the Eras whose Rule Files ship, or prints the Rule File of one, to start "
                 "a Rule File of your own from.");
    printRules->add_option("era", ruleFileEra,
                           "The Era, as in the file or as its file name without the ending, such "
                           "as gruenderzeit, in capital or small letters.");

    std::string checkPath;
    CLI::App* check = app.add_subcommand(
        "check", "Reads a Rule File and says whether a Settlement can be made with it.");
    check->add_option("file", checkPath, "The Rule File, such as my_era.toml.")->required();

    try {
        app.parse(argc, argv);
    } catch (const CLI::ParseError& error) {
        // Help and the version come as ParseErrors too, and exit with 0. Every other one is a
        // mistake in the settings, such as a --seed that is no number, and exits with 1 as the
        // mistakes that the tool finds itself do, not with CLI11's own code for it.
        return app.exit(error) == EXIT_SUCCESS ? EXIT_SUCCESS : EXIT_FAILURE;
    }
    if (generate->parsed()) {
        // An option with no value gives an empty text, so only its count says whether it stood.
        if (river->count() > 0) {
            options.mRiver = riverText;
        }
        if (railway->count() > 0) {
            options.mRailway = railwayText;
        }
        return CityGrammar::Cli::Generate(options);
    }
    if (presets->parsed()) {
        return CityGrammar::Cli::PrintPresets();
    }
    if (printRules->parsed()) {
        return CityGrammar::Cli::PrintRules(ruleFileEra);
    }
    if (check->parsed()) {
        return CityGrammar::Cli::CheckRules(checkPath);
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
