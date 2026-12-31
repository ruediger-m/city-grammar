#include "PresetCommands.hpp"

#include "Messages.hpp"
#include "Words.hpp"

#include <CityGrammar/Presets.hpp>
#include <CityGrammar/Result.hpp>
#include <CityGrammar/SettlementSettings.hpp>

#include <cstdint>
#include <cstdlib>
#include <format>
#include <iostream>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace CityGrammar::Cli {

int PrintPresets() {
    const Result<std::span<const Preset>> presets = Presets();
    if (!presets) {
        return PrintError(presets.error());
    }
    std::string list;
    for (const Preset& preset : *presets) {
        std::int64_t mainBuildings = 0;
        for (const PhaseSettings& phase : preset.mSettings.mPhases) {
            mainBuildings += phase.mMainBuildings;
        }
        list += std::format("{}: {} Main Buildings\n", preset.mTitle, mainBuildings);
    }
    std::cout << list << std::flush;
    return EXIT_SUCCESS;
}

Result<SettlementSettings> SettingsOfPreset(std::string_view title) {
    const Result<std::span<const Preset>> presets = Presets();
    if (!presets) {
        return Unexpected(presets.error());
    }
    const std::string wanted = InSmallLetters(title);
    std::vector<std::string> titles;
    for (const Preset& preset : *presets) {
        if (InSmallLetters(preset.mTitle) == wanted) {
            return preset.mSettings;
        }
        titles.push_back(std::format("\"{}\"", preset.mTitle));
    }
    return SettingsMistake(std::format("--preset \"{}\": there is no Preset of that title. The "
                                       "Presets are {}.",
                                       title, SentenceList(titles)));
}

} // namespace CityGrammar::Cli
