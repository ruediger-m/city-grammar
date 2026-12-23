# The library. The command-line tool and the Godot app link city-grammar and see only its public
# headers (ADR 0002). Tests and benchmarks link city-grammar-internal, which adds the private ones.
add_library(city-grammar STATIC)
target_sources(
    city-grammar
    PRIVATE
        src/Basics/Assert.cpp
        src/Basics/Assert.hpp
        src/Basics/FileLogSink.cpp
        src/Basics/Hash.hpp
        src/Basics/Log.cpp
        src/Basics/Logging.hpp
        src/Basics/LogLine.cpp
        src/Basics/LogLine.hpp
        src/Basics/Result.cpp
        src/Basics/RunTasks.cpp
        src/Basics/RunTasks.hpp
        src/Basics/ThreadPool.cpp
    PUBLIC
        FILE_SET HEADERS
        BASE_DIRS include
        FILES
            include/CityGrammar/Executor.hpp
            include/CityGrammar/Log.hpp
            include/CityGrammar/Result.hpp
)
# Private headers are included as "Topic/Header.hpp".
target_include_directories(city-grammar PRIVATE src)
city_grammar_compiler_settings(city-grammar)

# ThreadPool uses std::thread, which some systems link from a library of its own.
find_package(Threads REQUIRED)
target_link_libraries(city-grammar PRIVATE Threads::Threads)

add_library(city-grammar-internal INTERFACE)
target_include_directories(city-grammar-internal INTERFACE src)
target_link_libraries(city-grammar-internal INTERFACE city-grammar)
