#include "GodotText.hpp"

#include <godot_cpp/variant/char_string.hpp>
#include <godot_cpp/variant/string.hpp>

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>

namespace CityGrammar::App {

godot::String ToGodot(std::string_view text) noexcept {
    return godot::String::utf8(text.data(), static_cast<std::int64_t>(text.size()));
}

std::string FromGodot(const godot::String& text) noexcept {
    const godot::CharString bytes = text.utf8();
    return {bytes.get_data(), static_cast<std::size_t>(bytes.length())};
}

} // namespace CityGrammar::App
