#include "Basics/Assert.hpp"
#include "SettlementFile/PresetTexts.hpp"
#include "SettlementFile/SettlementFileText.hpp"
#include "SettlementFile/Version.hpp"

#include <CityGrammar/Presets.hpp>
#include <CityGrammar/Result.hpp>

#include <span>
#include <string_view>
#include <utility>
#include <vector>

namespace CityGrammar {

namespace {

// Each Preset of presets/, read. A test reads every one, so a mistake in one is a bug.
std::vector<Preset> ReadPresets() {
    std::vector<Preset> presets;
    for (const std::string_view text : Detail::PresetTexts()) {
        Result<Preset> preset = Detail::ReadPreset(text, Detail::ThisVersion());
        CITY_GRAMMAR_ASSERT(preset.has_value(), "a Preset of presets/ can't be read");
        if (preset.has_value()) {
            presets.push_back(std::move(preset).value());
        }
    }
    return presets;
}

} // namespace

std::span<const Preset> Presets() noexcept {
    static const std::vector<Preset> sPresets = ReadPresets();
    return sPresets;
}

} // namespace CityGrammar
