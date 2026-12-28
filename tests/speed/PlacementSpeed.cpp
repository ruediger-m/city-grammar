// Says how long Placement takes on one thread: for each of the four Rule Files of the Eras, it
// makes 5,000 random Lots and Blocks with tests/unit/Placement/RandomLots.hpp, each in a Layout of
// its own, places them with PlaceDistrict and no executor, and prints the time that took, without
// the time to make the Lots. Not a test: run it by hand, best with the preset `linux`, which builds
// with optimisation.
//
//     out/build/linux/tests/city-grammar-placement-speed

#include "Layout/Layout.hpp"
#include "Placement/DistrictPlacement.hpp"
#include "Placement/Placement.hpp"
#include "Rules/RuleFile.hpp"
#include "unit/Placement/RandomLots.hpp"

#include <CityGrammar/Result.hpp>

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <format>
#include <fstream>
#include <iostream>
#include <iterator>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace {

using CityGrammar::Result;
using CityGrammar::Detail::Layout;
using CityGrammar::Detail::PlaceDistrict;
using CityGrammar::Detail::PlacementSettings;
using CityGrammar::Detail::ReadRuleFile;
using CityGrammar::Detail::RuleFile;

constexpr std::uint64_t kSeed = 20'261'228;
constexpr std::uint64_t kLots = 5'000;

RuleFile ReadRules(std::string_view name) {
    const std::string path = std::string(CITY_GRAMMAR_TEST_RULES "/") + std::string(name);
    std::ifstream in(path, std::ios::binary);
    if (!in.good()) {
        throw std::runtime_error("Can't read " + path);
    }
    const std::string text{std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
    Result<RuleFile> read = ReadRuleFile(text);
    if (!read.has_value()) {
        throw std::runtime_error(std::string(name) + ": " + read.error().mMessage);
    }
    return std::move(read.value());
}

// Places kLots random Lots with `file` and prints how long that took.
void Time(std::string_view name) {
    const RuleFile file = ReadRules(name);
    const std::vector<std::string> kinds = RandomLots::PlacedKinds(file);
    if (kinds.empty()) {
        throw std::runtime_error(std::string(name) + " has no Placement rules");
    }
    std::vector<Layout> layouts;
    std::vector<PlacementSettings> settings;
    layouts.reserve(kLots);
    settings.reserve(kLots);
    for (std::uint64_t index = 0; index < kLots; ++index) {
        layouts.push_back(
            RandomLots::MakeRandomLot(kSeed, index, file.mEra, kinds[index % kinds.size()]));
        settings.push_back(RandomLots::RandomSettings(kSeed, index));
    }

    std::size_t buildings = 0;
    const auto start = std::chrono::steady_clock::now();
    for (std::size_t i = 0; i < layouts.size(); ++i) {
        const Result<void> placed =
            PlaceDistrict(layouts[i], 0, std::span(&file, 1), settings[i], nullptr);
        if (!placed.has_value()) {
            throw std::runtime_error(
                std::format("{}, Lot {}: {}", name, i, placed.error().mMessage));
        }
        buildings += layouts[i].mFootprints.size();
    }
    const auto end = std::chrono::steady_clock::now();
    const double seconds = std::chrono::duration<double>(end - start).count();
    std::cout << std::format("{:<20} {} Lots, {} buildings: {:.3f} s\n", name, kLots, buildings,
                             seconds);
}

} // namespace

int main() {
    try {
        for (const std::string_view name :
             {"pre_industrial.toml", "gruenderzeit.toml", "contemporary.toml", "example.toml"}) {
            Time(name);
        }
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    } catch (...) {
        std::cerr << "Unknown error\n";
        return 1;
    }
}
