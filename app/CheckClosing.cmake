# Checks that the app ends within a second, and without an error, when its window is closed while it
# works. CTest calls it as
#
#   cmake -DGODOT=<program> -DPROJECT=<folder> -DMOMENT=<moment> -P CheckClosing.cmake
#
# test/close.gd says which moments there are. With "late" the app waits before it ends, to show that
# the check notices.
#
# CTest alone can measure only the whole run. The machine may be busy for a moment, so the shortest
# of three tries counts.

set(limitMs 1000)

foreach(try RANGE 1 3)
    execute_process(
        COMMAND "${GODOT}" --path "${PROJECT}" --headless res://test/close.tscn -- ${MOMENT}
        TIMEOUT 90
        RESULT_VARIABLE exitCode
        OUTPUT_VARIABLE out
        ERROR_VARIABLE err
    )
    string(TIMESTAMP ended "%s;%f" UTC)
    list(GET ended 0 endedS)
    list(GET ended 1 endedUs)
    set(said "exit code: ${exitCode}\nstdout:\n${out}\nstderr:\n${err}")
    if(NOT exitCode STREQUAL "0" OR "${out}${err}" MATCHES "ERROR:|WARNING:")
        message(FATAL_ERROR "The app must close without an error.\n${said}")
    endif()
    if(NOT out MATCHES "Closing at ([0-9]+)\\.([0-9][0-9][0-9])")
        message(FATAL_ERROR "The app must say when it closes.\n${said}")
    endif()
    # Leading zeros do no harm: math() takes these numbers as decimal ones.
    math(EXPR tookMs
        "(${endedS} - ${CMAKE_MATCH_1}) * 1000 + ${endedUs} / 1000 - ${CMAKE_MATCH_2}"
    )
    message(STATUS "The app took ${tookMs} ms to close.")
    if(tookMs LESS limitMs)
        return()
    endif()
endforeach()
message(FATAL_ERROR "The app must close within ${limitMs} ms.")
