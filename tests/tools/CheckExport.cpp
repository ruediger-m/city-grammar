// Checks a file that the command-line tool wrote, for its tests in tests/cli/CheckTool.cmake, which
// can't read a GLB file or XML themselves:
//
//     city-grammar-check-export glb <file.glb>    the checks of tests/unit/Export/GlbChecks.hpp
//     city-grammar-check-export xml <file.html>   whether it is well-formed XML
//
// Prints what is wrong on stderr and exits with 1, or exits with 0 when nothing is.

#include "unit/Export/GlbChecks.hpp"
#include "unit/Export/XmlTree.hpp"

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <exception>
#include <fstream>
#include <iostream>
#include <iterator>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

namespace {

int Check(std::string_view kind, const std::string& path) {
    std::ifstream in(path, std::ios::binary);
    if (!in) {
        std::cerr << path << ": the file can't be read\n";
        return EXIT_FAILURE;
    }
    const std::vector<std::uint8_t> bytes{std::istreambuf_iterator<char>(in),
                                          std::istreambuf_iterator<char>()};
    if (kind == "glb") {
        const std::vector<std::string> problems = GlbChecks::Problems(bytes);
        for (const std::string& problem : problems) {
            std::cerr << path << ": " << problem << '\n';
        }
        return problems.empty() ? EXIT_SUCCESS : EXIT_FAILURE;
    }
    if (kind == "xml") {
        const std::variant<XmlTree::Element, std::string> read = XmlTree::Read(
            std::string_view(reinterpret_cast<const char*>(bytes.data()), bytes.size()));
        if (const std::string* why = std::get_if<std::string>(&read)) {
            std::cerr << path << ": " << *why << '\n';
            return EXIT_FAILURE;
        }
        return EXIT_SUCCESS;
    }
    std::cerr << "The kind of check is glb or xml, not " << kind << '\n';
    return EXIT_FAILURE;
}

} // namespace

int main(int argc, char** argv) {
    try {
        const std::vector<std::string> arguments(argv, argv + argc);
        if (arguments.size() != 3) {
            std::cerr << "city-grammar-check-export <glb|xml> <file>\n";
            return EXIT_FAILURE;
        }
        return Check(arguments[1], arguments[2]);
    } catch (const std::exception& error) {
        std::fprintf(stderr, "city-grammar-check-export: %s\n", error.what());
    } catch (...) {
        std::fprintf(stderr, "city-grammar-check-export: unknown error\n");
    }
    return EXIT_FAILURE;
}
