#pragma once

#include <godot_cpp/variant/string.hpp>

#include <string>
#include <string_view>

namespace CityGrammar::App {

/// `text`, in UTF-8, as Godot keeps texts.
[[nodiscard]] godot::String ToGodot(std::string_view text) noexcept;

/// `text` in UTF-8, as the library takes texts.
[[nodiscard]] std::string FromGodot(const godot::String& text) noexcept;

} // namespace CityGrammar::App
