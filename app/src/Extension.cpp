// Where Godot enters the extension: city_grammar.gdextension names CityGrammarInit.

#include "GodotLogSink.hpp"

#include <CityGrammar/Log.hpp>

#include <godot_cpp/core/class_db.hpp>
#include <godot_cpp/godot.hpp>

#include <gdextension_interface.h>

namespace {

void Initialise(godot::ModuleInitializationLevel level) {
    if (level != godot::MODULE_INITIALIZATION_LEVEL_SCENE) {
        return;
    }
    CityGrammar::App::GodotLogSink sink;
    CityGrammar::Log(&sink, CityGrammar::LogLevel::Info, CityGrammar::LogSource::Host,
                     "City Grammar " CITY_GRAMMAR_VERSION " is loaded");
}

void Terminate(godot::ModuleInitializationLevel /*level*/) {}

} // namespace

/// Called by Godot once, when it loads the extension.
extern "C" GDExtensionBool GDE_EXPORT
CityGrammarInit(GDExtensionInterfaceGetProcAddress getProcAddress,
                GDExtensionClassLibraryPtr library, GDExtensionInitialization* initialisation) {
    godot::GDExtensionBinding::InitObject binding(getProcAddress, library, initialisation);
    binding.register_initializer(Initialise);
    binding.register_terminator(Terminate);
    binding.set_minimum_library_initialization_level(godot::MODULE_INITIALIZATION_LEVEL_SCENE);
    return binding.init();
}
