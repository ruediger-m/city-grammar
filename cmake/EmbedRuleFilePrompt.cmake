# Writes the C++ file that holds docs/rule-file-prompt.md, the prompt that has an AI agent write a
# Rule File, as text, for RuleFilePrompt() in <CityGrammar/RuleFiles.hpp>. lib/CMakeLists.txt runs
# it at build time, with
#   cmake -DOUTPUT=<file.cpp> -DFILES=<file> -P EmbedRuleFilePrompt.cmake
# and again whenever the file changes, as it runs cmake/EmbedRuleFiles.cmake.
#
# The text goes in as a list of bytes, as cmake/EmbedBytes.cmake says, because it is longer than
# some compilers take a string literal. Its line ends become LF, so that it is the same on every
# system, also where Git wrote the file with Windows line ends.

include("${CMAKE_CURRENT_LIST_DIR}/EmbedBytes.cmake")
embed_arguments("EmbedRuleFilePrompt.cmake" files)
list(LENGTH files count)
if(NOT count EQUAL 1)
    message(FATAL_ERROR "EmbedRuleFilePrompt.cmake needs FILES, the one file of the prompt")
endif()

file_char_array("kPrompt" "${files}" array LF_LINE_ENDS)

file(CONFIGURE OUTPUT "${OUTPUT}" @ONLY CONTENT [=[
// Written by cmake/EmbedRuleFilePrompt.cmake from docs/rule-file-prompt.md. Don't change it here.
#include <CityGrammar/RuleFiles.hpp>

#include <array>
#include <string_view>

namespace CityGrammar {

namespace {

@array@
} // namespace

std::string_view RuleFilePrompt() noexcept {
    return {kPrompt.data(), kPrompt.size()};
}

} // namespace CityGrammar
]=])
