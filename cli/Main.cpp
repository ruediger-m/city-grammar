#include "Generate.hpp"
#include "Messages.hpp"
#include "RuleFileCommands.hpp"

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
        "generate", "Makes a Settlement, prints a table of its Phases and writes its Plan.");
    CLI::Option* era = generate->add_option("--era", options.mEra,
                                            "The Era of the one Phase, such as Pre-industrial.");
    CLI::Option* mainBuildings =
        generate->add_option("--main-buildings", options.mMainBuildings,
                             "How many Main Buildings the one Phase asks for: at least 20.");
    CLI::Option* phase =
        generate
            ->add_option("--phase", options.mPhases,
                         std::format("A Phase, in place of --era and --main-buildings, as "
                                     "\"Era:Main Buildings[:District Kind[:Rank]]\", such as "
                                     "\"Pre-industrial:130:grown_town:small_town\". The Ranks are "
                                     "{}. It may stand several times, oldest Phase first.",
                                     CityGrammar::Cli::RankWordList()))
            ->excludes(era)
            ->excludes(mainBuildings);
    CLI::Option* seed =
        generate
            ->add_option("--seed", options.mSeed, "The seed that every random value comes from.")
            ->capture_default_str();
    CLI::Option* borough = generate->add_flag(
        "--borough", options.mBorough, "The Settlement is a Borough, a piece of a larger city.");
    CLI::Option* rules = generate->add_option(
        "--rules", options.mRules, "A Rule File in place of the built-in one for its Era.");
    generate->add_option("--plan", options.mPlan,
                         "Writes the Plan to this file, a .png or a .svg.");
    generate->add_option("--save", options.mSave,
                         "Writes the Settlement File to this file, such as town.citygrammar, with "
                         "the --rules file in it unless it is the built-in one.");
    generate
        ->add_option("--open", options.mOpen,
                     "Makes the Settlement of this Settlement File, in place of --era, "
                     "--main-buildings, --phase, --seed, --borough and --rules. Its Rule Files "
                     "take the place of the built-in ones for their Eras.")
        ->excludes(era)
        ->excludes(mainBuildings)
        ->excludes(phase)
        ->excludes(seed)
        ->excludes(borough)
        ->excludes(rules);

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
        return CityGrammar::Cli::Generate(options);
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
