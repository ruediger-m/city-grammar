# What cmake/EmbedRuleFiles.cmake and cmake/EmbedPresets.cmake share: both build files into the
# library as text, each as a list of bytes, not as a string literal. A compiler turns the line ends
# of a string literal into its own, and Visual Studio limits how long one may be. So the text stays
# the file's, byte for byte.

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

# The C++ array `name` of the bytes of the file `file`, as char_array gives it.
function(file_char_array name file out)
    file(READ "${file}" hex HEX)
    char_array("${name}" "${hex}" array)
    set(${out} "${array}" PARENT_SCOPE)
endfunction()
