#include <CLI/CLI.hpp>

#include <cstdio>
#include <cstdlib>
#include <exception>
#include <iostream>
#include <string>

namespace {

/// The name the tool signs its output with: the program's own, from cli/CMakeLists.txt.
constexpr const char* kProgramName = CITY_GRAMMAR_PROGRAM_NAME;

/// Reads the arguments and answers them. Returns the exit code: 0 for help and the version, and
/// CLI11's code for an argument it does not know, after an error on stderr that names it.
int RunTool(int argc, char** argv) {
    CLI::App app{"Generates Settlements from rules that differ by Era.", kProgramName};
    app.set_version_flag("--version", std::string{kProgramName} + " " + CITY_GRAMMAR_VERSION);
    // On Windows, the arguments come in the system's code page; CLI11 reads them again as UTF-8.
    argv = app.ensure_utf8(argv);
    // The tool has no command yet, so without arguments it says what it can do.
    if (argc <= 1) {
        std::cout << app.help();
        return EXIT_SUCCESS;
    }
    try {
        app.parse(argc, argv);
    } catch (const CLI::ParseError& error) {
        // Help and the version come as ParseErrors too, and exit with 0.
        return app.exit(error);
    }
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
