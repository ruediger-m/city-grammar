cmake_minimum_required(VERSION 3.28)
project(spike LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)
# No C++ modules here. Without this, CMake scans every C++20 file for them, and ccache cannot skip that.
set(CMAKE_CXX_SCAN_FOR_MODULES OFF)

option(SPIKE_EXTENSION "Build the Godot extension (needs godot-cpp)" OFF)
option(SPIKE_TRIMMED "Only generate the Godot classes in extension/build_profile.json" OFF)
set(SPIKE_SCALE_FILES 0 CACHE STRING "Compile this many generated source files, to estimate a bigger library")

include(FetchContent)

# godot-cpp comes first: on Windows it picks the MSVC runtime for every target created after it.
if(SPIKE_EXTENSION)
    set(GODOTCPP_API_VERSION "4.7" CACHE STRING "" FORCE)
    set(GODOTCPP_TARGET "template_debug" CACHE STRING "" FORCE)
    set(GODOTCPP_SYSTEM_HEADERS ON CACHE BOOL "" FORCE)
    if(SPIKE_TRIMMED)
        set(GODOTCPP_BUILD_PROFILE "${CMAKE_CURRENT_SOURCE_DIR}/extension/build_profile.json" CACHE PATH "" FORCE)
    endif()
    FetchContent_Declare(godot-cpp
        URL https://github.com/godotengine/godot-cpp/archive/refs/tags/10.0.1-stable.tar.gz
        URL_HASH SHA256=c9add3f7bc69b3f893071a30179553e59b3f150c5c589a925830ee36c2daa239)
    FetchContent_MakeAvailable(godot-cpp)
endif()

add_library(spike_town STATIC lib/src/town.cpp)
target_include_directories(spike_town PUBLIC lib/include)

FetchContent_Declare(doctest
    URL https://github.com/doctest/doctest/archive/refs/tags/v2.5.3.tar.gz
    URL_HASH SHA256=174ebc4e769928959614789c5b4e9c3d0a0f81a62bb608756b127bfebfb21331)
FetchContent_MakeAvailable(doctest)
enable_testing()
add_executable(spike_town_test lib/test/town_test.cpp)
target_link_libraries(spike_town_test PRIVATE spike_town doctest::doctest)
add_test(NAME spike_town_test COMMAND spike_town_test)

if(SPIKE_SCALE_FILES GREATER 0)
    foreach(INDEX RANGE 1 ${SPIKE_SCALE_FILES})
        configure_file(lib/src/scale.cpp.in "${CMAKE_BINARY_DIR}/scale/scale_${INDEX}.cpp" @ONLY)
        list(APPEND SCALE_SOURCES "${CMAKE_BINARY_DIR}/scale/scale_${INDEX}.cpp")
    endforeach()
    add_library(spike_scale STATIC EXCLUDE_FROM_ALL ${SCALE_SOURCES})
endif()

if(SPIKE_EXTENSION)
    add_library(spike_extension SHARED extension/spike_town.cpp extension/register_types.cpp)
    target_link_libraries(spike_extension PRIVATE spike_town godot-cpp)
    get_target_property(GODOTCPP_SUFFIX godot-cpp GODOTCPP_SUFFIX)
    set_target_properties(spike_extension PROPERTIES
        PREFIX "lib"
        OUTPUT_NAME "spike${GODOTCPP_SUFFIX}"
        CXX_VISIBILITY_PRESET hidden
        LIBRARY_OUTPUT_DIRECTORY "$<1:${CMAKE_CURRENT_SOURCE_DIR}/game/bin>"
        RUNTIME_OUTPUT_DIRECTORY "$<1:${CMAKE_CURRENT_SOURCE_DIR}/game/bin>")
endif()
