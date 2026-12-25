# Runs the command-line tool once and checks what it prints and how it exits. CTest calls it as
#
#   cmake -DTOOL=<program> -DVERSION=<version> -DCASE=<case> -P CheckTool.cmake
#
# with CASE one of version, help, no-arguments and unknown-option. CTest alone cannot tell stdout
# from stderr, which the case unknown-option needs.

function(run_tool)
    execute_process(
        COMMAND "${TOOL}" ${ARGN}
        RESULT_VARIABLE exitCode
        OUTPUT_VARIABLE out
        ERROR_VARIABLE err
    )
    set(exitCode "${exitCode}" PARENT_SCOPE)
    set(out "${out}" PARENT_SCOPE)
    set(err "${err}" PARENT_SCOPE)
endfunction()

function(fail message)
    message(FATAL_ERROR "${message}\nexit code: ${exitCode}\nstdout:\n${out}\nstderr:\n${err}")
endfunction()

function(check_help)
    if(NOT exitCode STREQUAL "0")
        fail("Help has to exit with 0.")
    endif()
    if(NOT err STREQUAL "")
        fail("Help prints nothing to stderr.")
    endif()
    string(FIND "${out}" "Generates Settlements from rules that differ by Era." found)
    if(found EQUAL -1)
        fail("Help says in one sentence what the tool does.")
    endif()
    foreach(option --help --version)
        string(FIND "${out}" "${option}" found)
        if(found EQUAL -1)
            fail("Help names the option ${option}.")
        endif()
    endforeach()
endfunction()

if(CASE STREQUAL "version")
    run_tool(--version)
    if(NOT exitCode STREQUAL "0")
        fail("--version has to exit with 0.")
    endif()
    if(NOT out STREQUAL "city-grammar ${VERSION}\n")
        fail("--version prints 'city-grammar ${VERSION}'.")
    endif()
elseif(CASE STREQUAL "help")
    run_tool(--help)
    check_help()
elseif(CASE STREQUAL "no-arguments")
    run_tool(--help)
    set(help "${out}")
    run_tool()
    check_help()
    if(NOT out STREQUAL help)
        fail("Without arguments the tool prints the same as --help:\n${help}")
    endif()
elseif(CASE STREQUAL "unknown-option")
    run_tool(--no-such-option)
    if(exitCode STREQUAL "0")
        fail("An unknown option must not exit with 0.")
    endif()
    if(NOT out STREQUAL "")
        fail("An unknown option prints nothing to stdout.")
    endif()
    string(FIND "${err}" "--no-such-option" found)
    if(found EQUAL -1)
        fail("The error on stderr names the unknown option.")
    endif()
else()
    message(FATAL_ERROR "Unknown CASE '${CASE}'")
endif()
