// Runs the eight checks of the list of 200 Settlements (unit/Settlement/SettlementList.hpp) for a
// range of new seeds, and prints each failure with its seed and settings, for the nightly run. Not
// a test: city-grammar-settlement-checks <first seed> <last seed> [sliders].
//
// For each seed it makes five Settlements: the four examples of the list with that seed, and one
// with random settings drawn from it. It checks that the Main Buildings made stray no more from
// those asked for than SettlementList::AllowedStray lets them. With `sliders`, a quarter of the
// Settlements, picked by a hash of the seed, get random positions of the Sliders of the
// Pre-industrial Era, and those only have to pass the eight checks. It ends with a summary, and
// returns 1 when any Settlement failed.

#include "Layout/Layout.hpp"
#include "unit/Settlement/SettlementList.hpp"

#include <CityGrammar/Result.hpp>
#include <CityGrammar/SettlementSettings.hpp>

#include <algorithm>
#include <charconv>
#include <cmath>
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
constexpr std::uint64_t kSeedOfRandomSettings = 20'261'231;

// The seed of the random values that pick the Settlements with random Slider positions, and their
// positions.
constexpr std::uint64_t kSeedOfSliders = 20'261'232;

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

// The Main Buildings of the Layout's first Phase stray further from those asked for than they may.
std::optional<std::string> StraysTooFar(const CityGrammar::Detail::Layout& layout) {
    const CityGrammar::Detail::Phase& phase = layout.mPhases.front();
    const double asked = static_cast<double>(phase.mMainBuildingsAsked);
    const double stray = (static_cast<double>(phase.mMainBuildingsMade) - asked) / asked;
    if (std::abs(stray) <= SettlementList::AllowedStray(phase.mMainBuildingsAsked)) {
        return std::nullopt;
    }
    return std::format("Main Buildings: {} made of {} asked, {:+.0f} %, more than the {:.0f} % "
                       "allowed",
                       phase.mMainBuildingsMade, phase.mMainBuildingsAsked, 100.0 * stray,
                       100.0 * SettlementList::AllowedStray(phase.mMainBuildingsAsked));
}

int Run(std::uint64_t first, std::uint64_t last, bool sliders) {
    Checker builtIn(SettlementList::BuiltInTexts());
    if (!builtIn.Ready()) {
        std::cerr << builtIn.Error() << "\n";
        return EXIT_FAILURE;
    }
    const std::optional<std::size_t> preIndustrial = SettlementList::PreIndustrialText();
    if (!preIndustrial.has_value()) {
        std::cerr << "no built-in Rule File of the Pre-industrial Era\n";
        return EXIT_FAILURE;
    }
    std::size_t made = 0;
    std::size_t failed = 0;
    std::size_t strayed = 0;
    std::size_t withSliders = 0;
    for (std::uint64_t seed = first; seed <= last; ++seed) {
        std::vector<CityGrammar::SettlementSettings> all;
        for (const SettlementList::Example& example : SettlementList::kExamples) {
            all.push_back(
                SettlementList::PreIndustrial(seed, example.mDistrictKind, example.mMainBuildings));
        }
        all.push_back(SettlementList::RandomSettings(kSeedOfRandomSettings, seed));
        for (std::size_t i = 0; i < all.size(); ++i) {
            const CityGrammar::SettlementSettings& settings = all[i];
            std::string label = Describe(settings);
            std::optional<std::string> movedText;
            const std::uint64_t index = (seed * all.size()) + i;
            if (sliders &&
                SettlementList::RandomValues(kSeedOfSliders, index).NextHash() % kSliderShare ==
                    0) {
                CityGrammar::Result<std::string> moved = SettlementList::WithRandomSliders(
                    SettlementList::BuiltInTexts()[*preIndustrial], kSeedOfSliders + 1, index);
                if (!moved.has_value()) {
                    std::cerr << moved.error().mMessage << "\n";
                    return EXIT_FAILURE;
                }
                movedText = std::move(moved).value();
                label += ", Sliders at random " + std::to_string(index);
                ++withSliders;
            }
            Checked checked;
            if (movedText.has_value()) {
                Checker moved(SettlementList::WithPreIndustrial(*movedText));
                if (!moved.Ready()) {
                    std::cerr << moved.Error() << "\n";
                    return EXIT_FAILURE;
                }
                checked = moved.Check(settings);
            } else {
                checked = builtIn.Check(settings);
                if (checked.mLayout.has_value()) {
                    if (const std::optional<std::string> stray = StraysTooFar(*checked.mLayout)) {
                        checked.mFailures.push_back(*stray);
                        ++strayed;
                    }
                }
            }
            ++made;
            if (!checked.mFailures.empty()) {
                ++failed;
            }
            for (const std::string& failure : checked.mFailures) {
                std::cout << label << ": " << failure << "\n";
            }
        }
    }
    std::cout << std::format("{} Settlements of the seeds {} to {}, {} with random Sliders: {} "
                             "failed, {} of them by their Main Buildings\n",
                             made, first, last, withSliders, failed, strayed);
    return failed == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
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
