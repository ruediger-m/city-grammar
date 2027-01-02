#pragma once

#include <godot_cpp/classes/ref_counted.hpp>
#include <godot_cpp/variant/array.hpp>
#include <godot_cpp/variant/dictionary.hpp>

namespace CityGrammar::App {

/// What the library ships, for the settings and the rules on screen. Only static functions.
class LibraryLists final : public godot::RefCounted {
    GDCLASS(LibraryLists, godot::RefCounted)

public:
    /// The Presets, each a Dictionary with its "title" and its "settings", as SettingsOfGodot.hpp
    /// has them. Empty, with an error in Godot's output, when they can't be read.
    [[nodiscard]] static godot::Array Presets();

    /// The Rule Files, each a Dictionary with its "era", its "text", its "district_kinds" and its
    /// "sliders". A Slider has its "label", "value", "min", "max", "step", "unit" as a text, and
    /// its "district_kinds". One that can't be read is left out, with an error in Godot's output.
    [[nodiscard]] static godot::Array RuleFiles();

protected:
    static void _bind_methods();
};

} // namespace CityGrammar::App
