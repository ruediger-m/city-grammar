# Packs the app into a folder that starts on any Windows PC, without Godot, Visual Studio or this
# repo. It holds Godot's program under the app's name, the project as a .pck file, which Godot opens
# because it has the same name, and the extension. This is for trying the app out, not for a release:
# Godot's program is the editor's, which is larger than the app needs.
#
#   cmake -DGODOT=<program> -DPROJECT=<folder> -DEXTENSION=<dll> -DFOLDER=<folder to make>
#         [-DZIP=<file>] -P PackApp.cmake

file(REMOVE_RECURSE "${FOLDER}")
file(MAKE_DIRECTORY "${FOLDER}")
set(name "City Grammar")
# Godot can hang without a graphics driver, so it gets a time limit.
execute_process(
    COMMAND "${GODOT}" --headless --path "${PROJECT}" --export-pack Windows "${FOLDER}/${name}.pck"
    TIMEOUT 100
    RESULT_VARIABLE exitCode
    OUTPUT_VARIABLE out
    ERROR_VARIABLE err
)
# Godot also exits with 0 after many errors.
if(NOT exitCode STREQUAL "0" OR "${out}${err}" MATCHES "ERROR:|WARNING:")
    message(FATAL_ERROR "Godot did not pack the project.\nexit code: ${exitCode}\n${out}\n${err}")
endif()
file(COPY_FILE "${GODOT}" "${FOLDER}/${name}.exe")
file(COPY "${EXTENSION}" DESTINATION "${FOLDER}")
message(STATUS "Packed ${FOLDER}")

if(ZIP)
    cmake_path(GET FOLDER PARENT_PATH parent)
    cmake_path(GET FOLDER FILENAME folderName)
    file(ARCHIVE_CREATE OUTPUT "${ZIP}" PATHS "${folderName}" FORMAT zip WORKING_DIRECTORY "${parent}")
    message(STATUS "Zipped it as ${ZIP}")
endif()
