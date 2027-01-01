#pragma once

// The error of a step that ran out of memory, which a public function returns instead of ending
// the program.

#include <CityGrammar/Result.hpp>

#include <string>
#include <string_view>

namespace CityGrammar::Detail {

/// The error of a step that ran out of memory while it had `toDo` something, such as "make the
/// buildings": ErrorCode::FileWriteFailed, as MakeGlb has had it, with the sentence "There was not
/// enough memory to make the buildings". Throws std::bad_alloc when even that sentence finds no
/// memory.
[[nodiscard]] inline Error NotEnoughMemory(std::string_view toDo) {
    return Error{.mCode = ErrorCode::FileWriteFailed,
                 .mMessage = std::string("There was not enough memory to ").append(toDo)};
}

} // namespace CityGrammar::Detail
