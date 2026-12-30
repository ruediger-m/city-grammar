# Writes the C++ file that holds the Rule Files of rules/ as text, for BuiltInRuleFiles() in
# <CityGrammar/RuleFiles.hpp>. lib/CMakeLists.txt runs it at build time, with
#   cmake -DOUTPUT=<file.cpp> -DFILES=<file|file|...> -P EmbedRuleFiles.cmake
# and again whenever one of the files changes. The files are apart by `|`, not by `;` as in a CMake
# list, because a command line splits its arguments at each `;`.
#
# Each text goes in as a list of bytes, not as a string literal: a compiler turns the line ends of
# a string literal into its own, and Visual Studio limits how long one may be. So the text stays the
# file's, byte for byte. Each file's Era is its line `era = "..."`, which ReadRuleFile then also
# reads. Its file name without the ending, such as gruenderzeit, is how a host may name it too.

if(NOT DEFINED OUTPUT)
    message(FATAL_ERROR "EmbedRuleFiles.cmake needs OUTPUT, the C++ file to write")
endif()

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

set(arrays "")
set(entries "")
set(index 0)
string(REPLACE "|" ";" FILES "${FILES}")
foreach(file IN LISTS FILES)
    file(READ "${file}" hex HEX)
    file(READ "${file}" text)
    string(LENGTH "${hex}" digits)
    math(EXPR size "${digits} / 2")
    if(NOT text MATCHES "(^|\n)era = \"([^\"\n]*)\"")
        message(FATAL_ERROR "${file} has no line era = \"...\" at its top level")
    endif()
    set(era "${CMAKE_MATCH_2}")
    # The Era's bytes, read again from the text, which may hold letters such as ü.
    string(HEX "${era}" eraHex)
    string(LENGTH "${eraHex}" eraDigits)
    math(EXPR eraSize "${eraDigits} / 2")
    bytes_of("${hex}" textBytes)
    bytes_of("${eraHex}" eraBytes)
    cmake_path(GET file FILENAME name)
    # The file name goes in as a string literal, so it may only hold the letters that one keeps.
    cmake_path(GET file STEM stem)
    if(NOT stem MATCHES "^[a-z0-9_]+$")
        message(FATAL_ERROR "${file}: a Rule File's name has only small letters, digits and _")
    endif()
    string(APPEND arrays
        "// ${name}\n"
        "constexpr std::array<char, ${eraSize}> kEra${index} = {\n    ${eraBytes}\n};\n"
        "constexpr std::array<char, ${size}> kText${index} = {\n    ${textBytes}\n};\n\n")
    string(APPEND entries
        "    BuiltInRuleFile{.mEra = std::string_view(kEra${index}.data(), kEra${index}.size()),\n"
        "                    .mText = std::string_view(kText${index}.data(), kText${index}.size()),\n"
        "                    .mFileName = \"${stem}\"},\n")
    math(EXPR index "${index} + 1")
endforeach()

file(CONFIGURE OUTPUT "${OUTPUT}" @ONLY CONTENT [=[
// Written by cmake/EmbedRuleFiles.cmake from the files in rules/. Don't change it here.
#include <CityGrammar/RuleFiles.hpp>

#include <array>
#include <span>
#include <string_view>

namespace CityGrammar {

namespace {

@arrays@constexpr std::array<BuiltInRuleFile, @index@> kBuiltInRuleFiles = {
@entries@};

} // namespace

std::span<const BuiltInRuleFile> BuiltInRuleFiles() noexcept {
    return kBuiltInRuleFiles;
}

} // namespace CityGrammar
]=])
