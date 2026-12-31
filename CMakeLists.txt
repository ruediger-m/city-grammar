cmake_minimum_required(VERSION 4.2)

project(CityGrammar VERSION 0.1.0 LANGUAGES CXX)

option(BUILD_TESTING "Build the tests" ON)
option(CITY_GRAMMAR_APP "Build the Godot app, on Windows only" OFF)

# CITY_GRAMMAR_ASSERT checks preconditions and invariants (docs/coding-conventions.md). Left empty,
# it follows NDEBUG: on in Debug builds, off in Release.
set(CITY_GRAMMAR_ASSERTIONS "" CACHE STRING
    "CITY_GRAMMAR_ASSERT: empty follows NDEBUG, ON or OFF overrides it")
set_property(CACHE CITY_GRAMMAR_ASSERTIONS PROPERTY STRINGS "" ON OFF)
if(NOT CITY_GRAMMAR_ASSERTIONS STREQUAL "")
    add_compile_definitions(CITY_GRAMMAR_ASSERTIONS=$<BOOL:${CITY_GRAMMAR_ASSERTIONS}>)
endif()

# We use no C++20 modules, so skip the dependency scan they need.
set(CMAKE_CXX_SCAN_FOR_MODULES OFF)

list(APPEND CMAKE_MODULE_PATH "${PROJECT_SOURCE_DIR}/cmake")
include(CompilerSettings)

add_subdirectory(lib)
add_subdirectory(cli)

if(BUILD_TESTING)
    enable_testing()
    add_subdirectory(tests)
    # The program that measures how long City Grammar takes, built with the tests so that it keeps
    # compiling. It isn't a test.
    add_subdirectory(bench)
endif()

if(CITY_GRAMMAR_APP)
    enable_testing()
    add_subdirectory(app)
endif()
