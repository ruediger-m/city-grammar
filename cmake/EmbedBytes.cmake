# What cmake/EmbedRuleFiles.cmake and cmake/EmbedPresets.cmake share: both build files into the
# library as text, each as a list of bytes, not as a string literal. A compiler turns the line ends
# of a string literal into its own, and Visual Studio limits how long one may be. So the text stays
# the file's, byte for byte.

# The bytes of the hexadecimal digits `hex`, two for each, as a list of char literals.
function(bytes_of hex out)
    # Lines of 12 bytes, so that the file stays readable. CMake's expressions can't count.
    string(REPEAT "[0-9a-f][0-9a-f]" 12 line)
    string(REGEX REPLACE "(${line})" "\\1\n" hex "${hex}")
    string(REGEX REPLACE "([0-9a-f][0-9a-f])" "'\\\\x\\1', " literals "${hex}")
    string(REPLACE ", \n" ",\n    " literals "${literals}")
    string(REGEX REPLACE ",[ \n]*$" "," literals "${literals}")
    set(${out} "${literals}" PARENT_SCOPE)
endfunction()

# The bytes of the file `file`, as bytes_of gives them, and their number.
function(file_bytes file out sizeOut)
    file(READ "${file}" hex HEX)
    string(LENGTH "${hex}" digits)
    math(EXPR size "${digits} / 2")
    bytes_of("${hex}" literals)
    set(${out} "${literals}" PARENT_SCOPE)
    set(${sizeOut} "${size}" PARENT_SCOPE)
endfunction()

