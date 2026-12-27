# Shows that the screenshot rejects a picture with only one colour: it draws test/blank.tscn, which
# has no camera, and must exit with an error and save nothing. CTest calls it as
#
#   cmake -DGODOT=<program> -DPROJECT=<folder> -DPICTURE=<png> -P CheckBlankScreenshot.cmake
#
# CTest alone can check the exit code or the output, but not both.

file(REMOVE "${PICTURE}")
# Godot can hang without a graphics driver, so it gets a time limit of its own here too.
execute_process(
    COMMAND
        "${GODOT}" --path "${PROJECT}" --rendering-method forward_plus --rendering-driver d3d12
        --audio-driver Dummy --disable-vsync res://screenshot.tscn -- "${PICTURE}"
        res://test/blank.tscn
    TIMEOUT 100
    RESULT_VARIABLE exitCode
    OUTPUT_VARIABLE out
    ERROR_VARIABLE err
)
set(said "exit code: ${exitCode}\nstdout:\n${out}\nstderr:\n${err}")
if(exitCode STREQUAL "0")
    message(FATAL_ERROR "A blank picture must not exit with 0.\n${said}")
endif()
string(FIND "${out}${err}" "The picture has only one colour." found)
if(found EQUAL -1)
    message(FATAL_ERROR "The screenshot says that the picture has only one colour.\n${said}")
endif()
if(EXISTS "${PICTURE}")
    message(FATAL_ERROR "A blank picture is not saved.\n${said}")
endif()
