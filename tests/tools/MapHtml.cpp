// Writes a Map of the example Layout of tests/unit/Layout/ExampleLayout.hpp as an HTML file, in the
// style and on the paper a person names, to look at in a browser or print. With `full`, its column
// holds a title of 200 characters and ten Phases. Not a test: run it by hand.
//
//     out/build/linux/tests/city-grammar-map map.html coloured A3
//     out/build/linux/tests/city-grammar-map map.html by-era A4 full

#include "Export/Map.hpp"
#include "Plan/DrawLayout.hpp"
#include "unit/Export/ExampleMaps.hpp"
#include "unit/Layout/ExampleLayout.hpp"

#include <CityGrammar/Plan.hpp>
#include <CityGrammar/Result.hpp>

#include <cstdint>
#include <exception>
#include <fstream>
#include <iostream>
#include <optional>
#include <string>
#include <vector>

namespace {

using CityGrammar::Detail::Paper;
using CityGrammar::Detail::PlanStyle;

std::optional<PlanStyle> StyleNamed(const std::string& name) {
    if (name == "coloured") {
        return PlanStyle::Coloured;
    }
    if (name == "black-plan") {
        return PlanStyle::BlackPlan;
    }
    if (name == "by-era") {
        return PlanStyle::ByEra;
    }
    return std::nullopt;
}

std::optional<Paper> PaperNamed(const std::string& name) {
    for (const Paper paper : CityGrammar::Detail::kPapers) {
        if (CityGrammar::Detail::PaperName(paper) == name) {
            return paper;
        }
    }
    return std::nullopt;
}

int Run(const std::string& path, PlanStyle style, Paper paper, bool full) {
    const CityGrammar::Detail::Layout layout = ExampleLayout::Example();
    const CityGrammar::Plan plan = CityGrammar::Detail::DrawLayout(
        layout, nullptr, CityGrammar::Detail::DrawOptions{.mStyle = style, .mScaleBar = false});
    const CityGrammar::Detail::MapContent content =
        full ? ExampleMaps::FullContent(layout, style, paper)
             : ExampleMaps::ShortContent(layout, style, paper);
    const CityGrammar::Result<std::vector<std::uint8_t>> map =
        CityGrammar::Detail::EncodeMap(plan, content);
    if (!map) {
        std::cerr << "Can't make the Map: " << map.error().mMessage << "\n";
        return 1;
    }
    std::ofstream file(path, std::ios::binary);
    file.write(reinterpret_cast<const char*>(map->data()),
               static_cast<std::streamsize>(map->size()));
    if (!file.flush()) {
        std::cerr << "Can't write " << path << "\n";
        return 1;
    }
    std::cout << "Wrote a Map of " << map->size() << " bytes to " << path << "\n";
    return 0;
}

} // namespace

int main(int argc, char** argv) {
    try {
        const std::vector<std::string> arguments(argv, argv + argc);
        const std::optional<PlanStyle> style =
            arguments.size() >= 3 ? StyleNamed(arguments[2]) : std::nullopt;
        const std::optional<Paper> paper =
            arguments.size() >= 4 ? PaperNamed(arguments[3]) : std::nullopt;
        const bool full = arguments.size() == 5 && arguments[4] == "full";
        if (!style || !paper || arguments.size() > 5 || (arguments.size() == 5 && !full)) {
            std::cerr << "Usage: city-grammar-map <file.html> <coloured|black-plan|by-era> "
                         "<A4|A3|A2|A1|A0> [full]\n";
            return 2;
        }
        return Run(arguments[1], *style, *paper, full);
    } catch (const std::exception& error) {
        std::cerr << "Failed: " << error.what() << "\n";
        return 1;
    } catch (...) {
        std::cerr << "Failed\n";
        return 1;
    }
}
