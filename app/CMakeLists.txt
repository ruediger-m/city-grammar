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

add_library(
    city-grammar-app SHARED
    src/Extension.cpp
    src/GodotLogSink.cpp
    src/GodotLogSink.hpp
    src/GodotText.cpp
    src/GodotText.hpp
    src/LibraryLists.cpp
    src/LibraryLists.hpp
    src/MeshPart.cpp
    src/MeshPart.hpp
    src/PlanTriangles.cpp
    src/PlanTriangles.hpp
    src/SettingsOfGodot.cpp
    src/SettingsOfGodot.hpp
    src/SettlementMaker.cpp
    src/SettlementMaker.hpp
)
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

# The app in a folder and a zip file, to try it out on another PC.
set(packApp
    "${CMAKE_COMMAND}" "-DGODOT=${CITY_GRAMMAR_GODOT}" "-DPROJECT=${CMAKE_CURRENT_SOURCE_DIR}/godot"
    "-DEXTENSION=$<TARGET_FILE:city-grammar-app>"
)
add_custom_target(
    city-grammar-app-pack
    COMMAND
        ${packApp} "-DFOLDER=${PROJECT_BINARY_DIR}/pack/City Grammar"
        "-DZIP=${PROJECT_BINARY_DIR}/pack/City Grammar.zip" -P
        "${CMAKE_CURRENT_SOURCE_DIR}/PackApp.cmake"
    DEPENDS city-grammar-app
    VERBATIM
)

# Godot can hang instead of failing, such as without a graphics driver, so each test has a time
# limit. It also exits with 0 after many errors, so any error or warning in its output is a failure.
set(godotProject "${CITY_GRAMMAR_GODOT}" --path "${CMAKE_CURRENT_SOURCE_DIR}/godot")
set(renderer
    --rendering-method forward_plus --rendering-driver d3d12 --audio-driver Dummy --disable-vsync
)
add_test(NAME app.import COMMAND ${godotProject} --headless --import)
# The whole window: a small laptop, a common screen, and 4K as Windows scales it by default.
set(pictures "1280x720 1" "1920x1080 1" "3840x2160 1.5")
foreach(picture IN LISTS pictures)
    separate_arguments(picture)
    list(GET picture 0 size)
    add_test(
        NAME app.screenshot-${size}
        COMMAND
            ${godotProject} ${renderer} res://screenshot.tscn --
            "${PROJECT_BINARY_DIR}/app-${size}.png" ${picture}
    )
    list(APPEND screenshotTests app.screenshot-${size})
endforeach()
# The Plan in the app against the library's own picture of the same Settlement: one of many shapes,
# and one of a village whose houses lie far apart.
set(presets "Small town" "Village with new houses at its edge")
foreach(preset IN LISTS presets)
    string(MAKE_C_IDENTIFIER "${preset}" name)
    set(picture "${PROJECT_BINARY_DIR}/library-${name}.png")
    add_test(
        NAME app.library-plan-${name}
        COMMAND city-grammar-cli generate --preset "${preset}" --no-scale-bar --png "${picture}"
    )
    add_test(
        NAME app.plan-${name}
        COMMAND
            ${godotProject} ${renderer} res://test/plan.tscn -- "${picture}" "${preset}"
    )
    set_tests_properties(app.library-plan-${name} PROPERTIES FIXTURES_SETUP library-${name})
    set_tests_properties(
        app.plan-${name} PROPERTIES FIXTURES_REQUIRED "app-imported;library-${name}"
    )
    list(APPEND planTests app.plan-${name})
endforeach()
set(cleanTests app.import ${screenshotTests} ${planTests} app.operate app.packed-start)
# The screenshot is a check of our own, so tests show that it rejects blank views and a picture from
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
    list(APPEND screenshotTests app.screenshot-rejects-${case})
endforeach()
add_test(NAME app.operate COMMAND ${godotProject} --headless res://test/operate.tscn)
# The window is closed at three moments while the app works. The last test closes too late, which the
# check must see.
foreach(moment making building handing late)
    add_test(
        NAME app.close-${moment}
        COMMAND
            "${CMAKE_COMMAND}" "-DGODOT=${CITY_GRAMMAR_GODOT}"
            "-DPROJECT=${CMAKE_CURRENT_SOURCE_DIR}/godot" "-DMOMENT=${moment}"
            -P "${CMAKE_CURRENT_SOURCE_DIR}/CheckClosing.cmake"
    )
    list(APPEND closingTests app.close-${moment})
endforeach()
set_tests_properties(app.close-late PROPERTIES PASS_REGULAR_EXPRESSION "must close within")
add_test(
    NAME app.pack
    COMMAND
        ${packApp} "-DFOLDER=${PROJECT_BINARY_DIR}/pack-test/City Grammar" -P
        "${CMAKE_CURRENT_SOURCE_DIR}/PackApp.cmake"
)
# From another folder, as someone would start it who has only the packed one.
add_test(
    NAME app.packed-start
    COMMAND
        "${PROJECT_BINARY_DIR}/pack-test/City Grammar/City Grammar.exe" --headless --quit-after 5
    WORKING_DIRECTORY "${PROJECT_BINARY_DIR}"
)
set_tests_properties(app.import PROPERTIES FIXTURES_SETUP app-imported)
set_tests_properties(app.pack PROPERTIES FIXTURES_SETUP app-packed)
set_tests_properties(app.packed-start PROPERTIES FIXTURES_REQUIRED app-packed)
set_tests_properties(
    ${screenshotTests} app.operate ${closingTests} app.pack
    PROPERTIES FIXTURES_REQUIRED app-imported
)
# One at a time: on a new machine, two Godots that start together both create the folders of the
# shader cache, and one of them reports errors.
set_tests_properties(${screenshotTests} ${planTests} PROPERTIES RESOURCE_LOCK shader-cache)
set_tests_properties(
    ${cleanTests} ${screenshotTests} app.pack PROPERTIES TIMEOUT 120
)
# These make Settlements again and again, or a large one: GitHub's machines take minutes for that.
# They also check times, and most presets start all other tests at once, so each runs alone.
set_tests_properties(app.operate ${closingTests} PROPERTIES TIMEOUT 600 RUN_SERIAL TRUE)
set_tests_properties(${cleanTests} PROPERTIES FAIL_REGULAR_EXPRESSION "ERROR:;WARNING:")
# Without its extension or its project, the packed app may still end with 0.
set_tests_properties(app.packed-start PROPERTIES PASS_REGULAR_EXPRESSION "City Grammar .* is loaded")
