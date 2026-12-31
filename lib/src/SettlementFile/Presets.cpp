#include "SettlementFile/PresetTexts.hpp"
#include "SettlementFile/SettlementFileText.hpp"
#include "SettlementFile/Version.hpp"

#include <CityGrammar/Presets.hpp>
#include <CityGrammar/Result.hpp>

#include <format>
#include <span>
#include <string_view>
#include <utility>
#include <vector>

namespace CityGrammar {

namespace {

// Each Preset of presets/, read, or the mistake in the first that can't be.
Result<std::vector<Preset>> ReadPresets() {
    std::vector<Preset> presets;
    for (const std::string_view text : Detail::PresetTexts()) {
        Result<Preset> preset = Detail::ReadPreset(text, Detail::ThisVersion());
        if (!preset) {
            Error error = std::move(preset).error();
            error.mMessage =
                std::format("Preset {} can't be read: {}", presets.size() + 1, error.mMessage);
            return Unexpected(std::move(error));
        }
        presets.push_back(std::move(preset).value());
    }
    return presets;
}

} // namespace

Result<std::span<const Preset>> Presets() noexcept {
    static const Result<std::vector<Preset>> sPresets = ReadPresets();
    if (!sPresets) {
        return Unexpected(sPresets.error());
    }
    return std::span<const Preset>(*sPresets);
}

} // namespace CityGrammar
