# The Godot app, on Windows only for now: the C++ extension in src/ and the Godot project in godot/.
# The extension links city-grammar, never city-grammar-internal, so it sees only the public headers,
# and only it knows Godot (ADR 0002).
if(NOT WIN32)
    message(FATAL_ERROR "The app builds on Windows only. Leave CITY_GRAMMAR_APP off.")
endif()

# The same version here, in project.godot, in city_grammar.gdextension and in
# .github/workflows/app.yml.
set(godotVersion 4.7.2)
set(CITY_GRAMMAR_GODOT "" CACHE FILEPATH "The program of Godot ${godotVersion}")
if(NOT EXISTS "${CITY_GRAMMAR_GODOT}")
    message(FATAL_ERROR "Set the environment variable GODOT to the program of Godot ${godotVersion}, "
                        "or CITY_GRAMMAR_GODOT. It is '${CITY_GRAMMAR_GODOT}' now.")
endif()
execute_process(
    COMMAND "${CITY_GRAMMAR_GODOT}" --headless --version
    TIMEOUT 60
    OUTPUT_VARIABLE foundVersion
    OUTPUT_STRIP_TRAILING_WHITESPACE
)
if(NOT foundVersion MATCHES "^${godotVersion}\\.stable\\.official")
    message(FATAL_ERROR "The app needs Godot ${godotVersion}, the standard edition without .NET. "
                        "${CITY_GRAMMAR_GODOT} is '${foundVersion}'.")
endif()

# godot-cpp, the C++ side of Godot. It doesn't come from vcpkg like the other libraries: the port
# always builds the bindings of every Godot class, for the Godot of its own choice. godot_classes.json
# names the classes that src/ uses, and only those and what they need are built. OS is always there,
# because godot-cpp doesn't compile without it.
include(FetchContent)
set(GODOTCPP_API_VERSION 4.7)
set(GODOTCPP_BUILD_PROFILE "${CMAKE_CURRENT_SOURCE_DIR}/godot_classes.json")
# godot-cpp would switch the exceptions of the standard library off for the extension too. The
# library has them on inside, and the two settings lay out std::runtime_error and others differently.
set(GODOTCPP_DISABLE_EXCEPTIONS OFF)
FetchContent_Declare(
    godot-cpp
    URL https://github.com/godotengine/godot-cpp/archive/refs/tags/10.0.1-stable.tar.gz
    URL_HASH SHA256=c9add3f7bc69b3f893071a30179553e59b3f150c5c589a925830ee36c2daa239
    EXCLUDE_FROM_ALL SYSTEM
)
FetchContent_MakeAvailable(godot-cpp)

add_library(city-grammar-app SHARED src/Extension.cpp src/GodotLogSink.cpp src/GodotLogSink.hpp)
target_compile_definitions(city-grammar-app PRIVATE CITY_GRAMMAR_VERSION="${PROJECT_VERSION}")
city_grammar_compiler_settings(city-grammar-app)
target_link_libraries(city-grammar-app PRIVATE city-grammar godot-cpp)
# Where city_grammar.gdextension looks for it. $<1:...> keeps Visual Studio from adding a folder per
# configuration.
set_target_properties(
    city-grammar-app PROPERTIES RUNTIME_OUTPUT_DIRECTORY "$<1:${CMAKE_CURRENT_SOURCE_DIR}/godot/bin>"
)

# Godot crashes when it first imports a project with an extension that this file doesn't list yet:
# https://github.com/godotengine/godot/issues/111645
file(CONFIGURE
    OUTPUT "${CMAKE_CURRENT_SOURCE_DIR}/godot/.godot/extension_list.cfg"
    CONTENT "res://city_grammar.gdextension\n"
    NEWLINE_STYLE UNIX
)

# Godot can hang instead of failing, such as without a graphics driver, so each test has a time
# limit. It also exits with 0 after many errors, so any error or warning in its output is a failure.
add_test(
    NAME app.import
    COMMAND "${CITY_GRAMMAR_GODOT}" --headless --path "${CMAKE_CURRENT_SOURCE_DIR}/godot" --import
)
add_test(
    NAME app.screenshot
    COMMAND
        "${CITY_GRAMMAR_GODOT}" --path "${CMAKE_CURRENT_SOURCE_DIR}/godot"
        --rendering-method forward_plus --rendering-driver d3d12 --audio-driver Dummy
        --disable-vsync res://screenshot.tscn -- "${PROJECT_BINARY_DIR}/app.png"
)
# The screenshot is a check of our own, so tests show that it rejects a blank picture and one from
# another driver.
foreach(case blank driver)
    add_test(
        NAME app.screenshot-rejects-${case}
        COMMAND
            "${CMAKE_COMMAND}" "-DGODOT=${CITY_GRAMMAR_GODOT}"
            "-DPROJECT=${CMAKE_CURRENT_SOURCE_DIR}/godot"
            "-DPICTURE=${PROJECT_BINARY_DIR}/rejected-${case}.png" "-DCASE=${case}"
            -P "${CMAKE_CURRENT_SOURCE_DIR}/CheckRejectedScreenshot.cmake"
    )
endforeach()
set(screenshotTests app.screenshot app.screenshot-rejects-blank app.screenshot-rejects-driver)
set_tests_properties(app.import PROPERTIES FIXTURES_SETUP app-imported)
# One at a time: on a new machine, two Godots that start together both create the folders of the
# shader cache, and one of them reports errors.
set_tests_properties(
    ${screenshotTests} PROPERTIES FIXTURES_REQUIRED app-imported RESOURCE_LOCK shader-cache
)
set_tests_properties(app.import ${screenshotTests} PROPERTIES TIMEOUT 120)
set_tests_properties(
    app.import app.screenshot PROPERTIES FAIL_REGULAR_EXPRESSION "ERROR:;WARNING:"
)
