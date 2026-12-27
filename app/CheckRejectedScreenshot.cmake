# Shows that the screenshot rejects a known mistake: it must exit with an error, say why and save
# nothing. CTest calls it as
#
#   cmake -DGODOT=<program> -DPROJECT=<folder> -DPICTURE=<png> -DCASE=<case>
#         -P CheckRejectedScreenshot.cmake
#
# CTest alone can check the exit code or the output, but not both.

set(renderer --rendering-method forward_plus --rendering-driver d3d12)
set(scene)
if(CASE STREQUAL "blank")
    # A window whose two views are empty.
    set(scene res://test/blank_view.tscn)
    set(reason "The view Plan has only one colour.")
elseif(CASE STREQUAL "driver")
    # OpenGL through ANGLE, which comes with Godot. It also works on GitHub's Windows machines,
    # where Vulkan and plain OpenGL have no driver.
    set(renderer --rendering-method gl_compatibility --rendering-driver opengl3_angle)
    set(reason "The driver is opengl3_angle instead of d3d12.")
else()
    message(FATAL_ERROR "Unknown case '${CASE}'.")
endif()

file(REMOVE "${PICTURE}")
# Godot can hang without a graphics driver, so it gets a time limit of its own here too.
execute_process(
    COMMAND
        "${GODOT}" --path "${PROJECT}" ${renderer} --audio-driver Dummy --disable-vsync
        res://screenshot.tscn -- "${PICTURE}" 1280x720 1 ${scene}
    TIMEOUT 100
    RESULT_VARIABLE exitCode
    OUTPUT_VARIABLE out
    ERROR_VARIABLE err
)
set(said "exit code: ${exitCode}\nstdout:\n${out}\nstderr:\n${err}")
if(exitCode STREQUAL "0")
    message(FATAL_ERROR "The screenshot must not exit with 0.\n${said}")
endif()
string(FIND "${out}${err}" "${reason}" found)
if(found EQUAL -1)
    message(FATAL_ERROR "The screenshot must say: ${reason}\n${said}")
endif()
if(EXISTS "${PICTURE}")
    message(FATAL_ERROR "The screenshot must save no picture.\n${said}")
endif()
