#include "LibraryLists.hpp"

#include "GodotLogSink.hpp"
#include "GodotText.hpp"
#include "SettingsOfGodot.hpp"

#include <CityGrammar/Log.hpp>
#include <CityGrammar/Presets.hpp>
#include <CityGrammar/Result.hpp>
#include <CityGrammar/RuleFiles.hpp>
#include <CityGrammar/Sliders.hpp>

#include <godot_cpp/core/class_db.hpp>
#include <godot_cpp/variant/array.hpp>
#include <godot_cpp/variant/dictionary.hpp>
#include <godot_cpp/variant/packed_string_array.hpp>

#include <span>
#include <string>
#include <vector>

namespace CityGrammar::App {

namespace {

void LogMistake(const Error& error) {
    GodotLogSink sink;
    Log(&sink, LogLevel::Error, LogSource::Host, error.mMessage);
}

godot::PackedStringArray TextsOf(const std::vector<std::string>& texts) {
    godot::PackedStringArray into;
    for (const std::string& text : texts) {
        into.append(ToGodot(text));
    }
    return into;
}

const char* UnitOf(SliderUnit unit) {
    // No default: the compiler flags a unit without a case.
    switch (unit) {
    case SliderUnit::Metres:
        return "m";
    case SliderUnit::Percent:
        return "%";
    }
    return "";
}

} // namespace

godot::Array LibraryLists::Presets() {
    godot::Array into;
    const Result<std::span<const Preset>> presets = CityGrammar::Presets();
    if (!presets.has_value()) {
        LogMistake(presets.error());
        return into;
    }
    for (const Preset& preset : presets.value()) {
        godot::Dictionary entry;
        entry["title"] = ToGodot(preset.mTitle);
        entry["settings"] = ToGodot(preset.mSettings);
        into.append(entry);
    }
    return into;
}

godot::Array LibraryLists::RuleFiles() {
    godot::Array into;
    for (const BuiltInRuleFile& file : BuiltInRuleFiles()) {
        const Result<RuleFileContents> contents = DescribeRuleFile(file.mText);
        if (!contents.has_value()) {
            LogMistake(contents.error());
            continue;
        }
        godot::Array sliders;
        for (const RuleFileSlider& slider : contents.value().mSliders) {
            godot::Dictionary entry;
            entry["label"] = ToGodot(slider.mLabel);
            entry["value"] = slider.mValue;
            entry["min"] = slider.mMin;
            entry["max"] = slider.mMax;
            entry["step"] = slider.mStep;
            entry["unit"] = UnitOf(slider.mUnit);
            entry["district_kinds"] = TextsOf(slider.mDistrictKinds);
            sliders.append(entry);
        }
        godot::Dictionary entry;
        entry["era"] = ToGodot(contents.value().mEra);
        entry["text"] = ToGodot(file.mText);
        entry["district_kinds"] = TextsOf(contents.value().mDistrictKinds);
        entry["sliders"] = sliders;
        into.append(entry);
    }
    return into;
}

void LibraryLists::_bind_methods() {
    godot::ClassDB::bind_static_method("LibraryLists", godot::D_METHOD("presets"),
                                       &LibraryLists::Presets);
    godot::ClassDB::bind_static_method("LibraryLists", godot::D_METHOD("rule_files"),
                                       &LibraryLists::RuleFiles);
}

} // namespace CityGrammar::App
