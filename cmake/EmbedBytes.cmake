# What the scripts cmake/Embed*.cmake share: they build files into the library as text, each as a
# list of bytes, not as a string literal. A compiler turns the line ends of a string literal into
# its own, and Visual Studio limits how long one may be. So the text stays the file's, byte for
# byte.

# The files that the script `script` builds in, from its argument FILES, where they are apart by
# `|`, as a CMake list in `out`. It stops the script when OUTPUT, the C++ file to write, is missing.
function(embed_arguments script out)
    if(NOT DEFINED OUTPUT)
        message(FATAL_ERROR "${script} needs OUTPUT, the C++ file to write")
    endif()
    string(REPLACE "|" ";" files "${FILES}")
    set(${out} "${files}" PARENT_SCOPE)
endfunction()

# The C++ array `name` of the bytes of the hexadecimal digits `hex`, two for each, as a definition
# `constexpr std::array<char, size> name = {...};` and a line end.
function(char_array name hex out)
    string(LENGTH "${hex}" digits)
    math(EXPR size "${digits} / 2")
    # Lines of 12 bytes, so that the file stays readable. CMake's expressions can't count.
    string(REPEAT "[0-9a-f][0-9a-f]" 12 line)
    string(REGEX REPLACE "(${line})" "\\1\n" hex "${hex}")
    string(REGEX REPLACE "([0-9a-f][0-9a-f])" "'\\\\x\\1', " literals "${hex}")
    string(REPLACE ", \n" ",\n    " literals "${literals}")
    string(REGEX REPLACE ",[ \n]*$" "," literals "${literals}")
    set(${out} "constexpr std::array<char, ${size}> ${name} = {\n    ${literals}\n};\n" PARENT_SCOPE)
endfunction()

# The C++ array `name` of the bytes of the file `file`, as char_array gives it. With the option
# LF_LINE_ENDS, each CR LF becomes LF, so that the text is the same whether Git wrote the file with
# Windows line ends or not.
function(file_char_array name file out)
    cmake_parse_arguments(PARSE_ARGV 3 arg "LF_LINE_ENDS" "" "")
    file(READ "${file}" hex HEX)
    if(arg_LF_LINE_ENDS)
        # Each byte apart, so that 0d0a only matches a whole CR and LF, not the end of one byte and
        # the start of the next.
        string(REGEX REPLACE "([0-9a-f][0-9a-f])" "\\1 " hex "${hex}")
        string(REPLACE "0d 0a " "0a " hex "${hex}")
        string(REPLACE " " "" hex "${hex}")
    endif()
    char_array("${name}" "${hex}" array)
    set(${out} "${array}" PARENT_SCOPE)
endfunction()
