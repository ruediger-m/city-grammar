#include "GodotLogSink.hpp"

#include "GodotText.hpp"

#include <godot_cpp/variant/string.hpp>
#include <godot_cpp/variant/utility_functions.hpp>

namespace CityGrammar::App {

LogLevel GodotLogSink::HighestLevel() const noexcept {
    return LogLevel::Info;
}

void GodotLogSink::Write(const LogRecord& record) noexcept {
    const godot::String line = ToGodot(ToString(record.mSource)) + ": " + ToGodot(record.mMessage);
    // No default: the compiler flags a level without a case.
    switch (record.mLevel) {
    case LogLevel::Error:
        godot::UtilityFunctions::push_error(line);
        return;
    case LogLevel::Warning:
        godot::UtilityFunctions::print("Warning of ", line);
        return;
    case LogLevel::Info:
    case LogLevel::Debug:
        godot::UtilityFunctions::print(line);
        return;
    }
}

} // namespace CityGrammar::App
