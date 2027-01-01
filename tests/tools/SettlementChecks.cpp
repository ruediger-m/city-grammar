// Runs the eight checks of the list of 200 Settlements (unit/Settlement/SettlementList.hpp) for a
// range of new seeds, and prints each failure with its seed and settings, for the nightly run. Not
// a test: city-grammar-settlement-checks <first seed> <last seed> [sliders].
//
// For each seed it makes eight Settlements: the four examples of one Phase and the two of several
// Phases of the list with that seed, one of the Gründerzeit alone and one with random settings
// drawn from it. It also prints each Phase whose Main Buildings stray further from those asked for
// than SettlementList::AllowedStray lets them. With `sliders`, a quarter of the Settlements, picked
// by a hash of the seed, get random positions of the Sliders of every Era, the Pre-industrial and
// the Gründerzeit among them, and those only have to pass the eight checks. It ends with a
// summary, and returns 1 when any Settlement fails one of the eight checks. A stray alone doesn't
// count as a failure (SettlementList::Tally).

#include "Layout/Layout.hpp"
#include "unit/Settlement/SettlementList.hpp"

#include <CityGrammar/Result.hpp>
#include <CityGrammar/SettlementSettings.hpp>

#include <algorithm>
#include <charconv>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <exception>
#include <format>
#include <iostream>
#include <optional>
#include <string>
#include <string_view>
#include <system_error>
#include <vector>

namespace {

using SettlementList::Checked;
using SettlementList::Checker;
using SettlementList::Describe;

// The seed that the random settings of the program are drawn from, with each seed as the index:
// another than that of the list, so that the program finds new Settlements.
constexpr std::uint64_t kSeedOfNewSettings = 20'261'231;

// The seed of the random values that pick the Settlements with random Slider positions, and their
// positions. The Rule Files take the seeds after it (WithRandomSlidersOfEveryEra).
constexpr std::uint64_t kSeedOfSliders = 20'261'232;

// The seed that the Settlements of the Gründerzeit alone are drawn from, with each seed as the
// index: another than kSeedOfNewSettings, so that their draws are not those of the random settings,
// and beyond the seeds of the Rule Files after kSeedOfSliders.
constexpr std::uint64_t kSeedOfNewGruenderzeitAlone = 20'261'300;

// One Settlement in four gets random Slider positions.
constexpr std::uint64_t kSliderShare = 4;

// The number in `text`, or none when it is none.
std::optional<std::uint64_t> SeedOf(std::string_view text) {
    std::uint64_t seed = 0;
    const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), seed);
    if (error != std::errc{} || end != text.data() + text.size()) {
        return std::nullopt;
    }
    return seed;
}

// The built-in Rule Files, each with its Sliders moved to random positions, drawn for Settlement
// `index` with a seed of its own for each file; or the error of WithRandomSliders.
CityGrammar::Result<std::vector<std::string>> WithRandomSlidersOfEveryEra(std::uint64_t index) {
    std::vector<std::string> texts;
    const std::vector<std::string_view>& builtIn = SettlementList::BuiltInTexts();
    for (std::size_t file = 0; file < builtIn.size(); ++file) {
        CityGrammar::Result<std::string> moved =
            SettlementList::WithRandomSliders(builtIn[file], kSeedOfSliders + 1 + file, index);
        if (!moved.has_value()) {
            return CityGrammar::Unexpected(moved.error());
        }
        texts.push_back(std::move(moved).value());
    }
    return texts;
}

int Run(std::uint64_t first, std::uint64_t last, bool sliders) {
    Checker builtIn(SettlementList::BuiltInTexts());
    if (!builtIn.Ready()) {
        std::cerr << builtIn.Error() << "\n";
        return EXIT_FAILURE;
    }
    SettlementList::Tally tally;
    std::size_t withSliders = 0;
    for (std::uint64_t seed = first; seed <= last; ++seed) {
        std::vector<CityGrammar::SettlementSettings> all;
        for (const SettlementList::Example& example : SettlementList::kExamples) {
            all.push_back(
                SettlementList::PreIndustrial(seed, example.mDistrictKind, example.mMainBuildings));
        }
        for (const SettlementList::ExampleOfPhases& example : SettlementList::kExamplesOfPhases) {
            all.push_back(SettlementList::OfPhases(example, seed));
        }
        all.push_back(SettlementList::RandomGruenderzeitAlone(kSeedOfNewGruenderzeitAlone, seed));
        all.push_back(SettlementList::RandomSettings(kSeedOfNewSettings, seed));
        for (std::size_t i = 0; i < all.size(); ++i) {
            const CityGrammar::SettlementSettings& settings = all[i];
            std::string label = Describe(settings);
            const std::uint64_t index = (seed * all.size()) + i;
            Checked checked;
            std::vector<std::string> strays;
            if (sliders &&
                SettlementList::RandomValues(kSeedOfSliders, index).NextHash() % kSliderShare ==
                    0) {
                CityGrammar::Result<std::vector<std::string>> moved =
                    WithRandomSlidersOfEveryEra(index);
                if (!moved.has_value()) {
                    std::cerr << moved.error().mMessage << "\n";
                    return EXIT_FAILURE;
                }
                const std::vector<std::string_view> texts(moved->begin(), moved->end());
                Checker checker(texts);
                if (!checker.Ready()) {
                    std::cerr << checker.Error() << "\n";
                    return EXIT_FAILURE;
                }
                label += std::format(", Sliders at random {}", index);
                ++withSliders;
                checked = checker.Check(settings);
            } else {
                checked = builtIn.Check(settings);
                if (checked.mLayout.has_value()) {
                    strays = SettlementList::StraysTooFar(*checked.mLayout);
                }
            }
            tally.Count(checked, !strays.empty());
            for (const std::string& failure : checked.mFailures) {
                std::cout << label << ": " << failure << "\n";
            }
            for (const std::string& stray : strays) {
                std::cout << label << ": " << stray << "\n";
            }
        }
    }
    std::cout << std::format(
        "{} Settlements of the seeds {} to {}, {} with random Sliders: {} "
        "failed the eight checks, {} strayed too far in the Main Buildings of a Phase\n",
        tally.mMade, first, last, withSliders, tally.mFailed, tally.mStrayed);
    return tally.Passed() ? EXIT_SUCCESS : EXIT_FAILURE;
}

} // namespace

int main(int argc, char** argv) {
    try {
        const std::vector<std::string_view> arguments(argv + 1, argv + argc);
        const bool sliders = arguments.size() == 3 && arguments[2] == "sliders";
        const std::optional<std::uint64_t> first =
            arguments.size() >= 2 ? SeedOf(arguments[0]) : std::nullopt;
        const std::optional<std::uint64_t> last =
            arguments.size() >= 2 ? SeedOf(arguments[1]) : std::nullopt;
        if (!first.has_value() || !last.has_value() || *first > *last ||
            (arguments.size() == 3 && !sliders) || arguments.size() > 3) {
            std::cerr << "usage: city-grammar-settlement-checks <first seed> <last seed> "
                         "[sliders]\n";
            return EXIT_FAILURE;
        }
        return Run(*first, *last, sliders);
    } catch (const std::exception& error) {
        std::cerr << "city-grammar-settlement-checks: " << error.what() << "\n";
        return EXIT_FAILURE;
    } catch (...) {
        std::cerr << "city-grammar-settlement-checks: an unknown exception\n";
        return EXIT_FAILURE;
    }
}
