# city-grammar-bench, which says how long City Grammar takes, with Google Benchmark. Like the tool,
# it links city-grammar only and sees only the public headers (ADR 0002). It is built with the
# tests, so that every pull request shows that it still compiles, but isn't one of them: run it by
# hand, as bench/README.md says. Only the tests of its table, its list of Settlements, its
# measurements and HeapCount are.
find_package(benchmark CONFIG REQUIRED)

# The table, apart from the program, so that its tests can link it.
add_library(city-grammar-bench-table STATIC Counters.hpp Settlements.hpp Table.cpp Table.hpp)
target_link_libraries(city-grammar-bench-table PUBLIC city-grammar benchmark::benchmark)
city_grammar_compiler_settings(city-grammar-bench-table)

add_executable(
    city-grammar-bench
    Edits.cpp
    Edits.hpp
    HeapCount.cpp
    HeapCount.hpp
    Limits.cpp
    Limits.hpp
    Main.cpp
    Measurements.cpp
    Measurements.hpp
)
target_link_libraries(city-grammar-bench PRIVATE city-grammar city-grammar-bench-table)
city_grammar_compiler_settings(city-grammar-bench)
# A build with sanitizers says that its times mean nothing, as a Debug build does.
if(CMAKE_CXX_FLAGS MATCHES "-fsanitize=|/fsanitize=")
    target_compile_definitions(city-grammar-bench PRIVATE CITY_GRAMMAR_BENCH_SANITIZERS=1)
endif()

find_package(GTest CONFIG REQUIRED)
include(GoogleTest)
# HeapCount.cpp replaces operator new of the tests too, which is harmless for those of the table.
add_executable(
    city-grammar-bench-tests
    Edits.cpp
    Edits.hpp
    EditsTest.cpp
    HeapCount.cpp
    HeapCount.hpp
    HeapCountTest.cpp
    Limits.cpp
    Limits.hpp
    LimitsTest.cpp
    Measurements.cpp
    Measurements.hpp
    MeasurementsTest.cpp
    SettlementsTest.cpp
    TableTest.cpp
)
target_link_libraries(city-grammar-bench-tests PRIVATE city-grammar-bench-table GTest::gtest_main)
city_grammar_compiler_settings(city-grammar-bench-tests)
gtest_discover_tests(city-grammar-bench-tests DISCOVERY_MODE PRE_TEST)
