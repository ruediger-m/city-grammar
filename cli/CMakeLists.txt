# The command-line tool. Its program is city-grammar, the name the library's target already has, so
# the target is city-grammar-cli. It links city-grammar, never city-grammar-internal: the tool sees
# only the public headers (ADR 0002).
add_executable(
    city-grammar-cli
    Files.cpp
    Files.hpp
    Exports.cpp
    Exports.hpp
    Generate.cpp
    Generate.hpp
    Main.cpp
    Messages.cpp
    Messages.hpp
    PresetCommands.cpp
    PresetCommands.hpp
    RuleFileCommands.cpp
    RuleFileCommands.hpp
    TrialCommand.cpp
    TrialCommand.hpp
    Words.cpp
    Words.hpp
)
# The program's name is set here once, and the tool signs its output with it. The version is set
# once, in the project() call of the root CMakeLists.txt.
set(programName city-grammar)
set_target_properties(city-grammar-cli PROPERTIES OUTPUT_NAME ${programName})
target_compile_definitions(
    city-grammar-cli PRIVATE CITY_GRAMMAR_PROGRAM_NAME="${programName}"
                             CITY_GRAMMAR_VERSION="${PROJECT_VERSION}"
)
city_grammar_compiler_settings(city-grammar-cli)

# CLI11 reads the arguments. Only Main.cpp includes it.
find_package(CLI11 CONFIG REQUIRED)
target_link_libraries(city-grammar-cli PRIVATE city-grammar CLI11::CLI11)
