# Writes the C++ file that holds the Presets of presets/ as text, for PresetTexts() in
# lib/src/SettlementFile/PresetTexts.hpp. lib/CMakeLists.txt runs it at build time, with
#   cmake -DOUTPUT=<file.cpp> -DFILES=<file|file|...> -P EmbedPresets.cmake
# and again whenever one of the files changes, as it runs cmake/EmbedRuleFiles.cmake. The files
# are apart by `|`, in the order of their names, which is the order of the Presets.
#
# Each text goes in as a list of bytes, as cmake/EmbedBytes.cmake says. The library reads it as a
# Settlement File with a title, so this script only builds it in.

if(NOT DEFINED OUTPUT)
    message(FATAL_ERROR "EmbedPresets.cmake needs OUTPUT, the C++ file to write")
endif()

include("${CMAKE_CURRENT_LIST_DIR}/EmbedBytes.cmake")

set(arrays "")
set(entries "")
set(index 0)
string(REPLACE "|" ";" FILES "${FILES}")
foreach(file IN LISTS FILES)
    file_bytes("${file}" textBytes size)
    cmake_path(GET file FILENAME name)
    string(APPEND arrays
        "// ${name}\n"
        "constexpr std::array<char, ${size}> kText${index} = {\n    ${textBytes}\n};\n\n")
    string(APPEND entries "    std::string_view(kText${index}.data(), kText${index}.size()),\n")
    math(EXPR index "${index} + 1")
endforeach()

file(CONFIGURE OUTPUT "${OUTPUT}" @ONLY CONTENT [=[
// Written by cmake/EmbedPresets.cmake from the files in presets/. Don't change it here.
#include "SettlementFile/PresetTexts.hpp"

#include <array>
#include <span>
#include <string_view>

namespace CityGrammar::Detail {

namespace {

@arrays@constexpr std::array<std::string_view, @index@> kPresetTexts = {
@entries@};

} // namespace

std::span<const std::string_view> PresetTexts() noexcept {
    return kPresetTexts;
}

} // namespace CityGrammar::Detail
]=])
