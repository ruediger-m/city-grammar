#pragma once

#include <cstddef>

// A heap that runs out of memory when a test says so. FailingHeap.cpp replaces the global operator
// new and operator delete of the program, so only a program of its own links it. Everything else
// gets its memory as ever.

namespace CityGrammar::Testing {

/// Counts the blocks that operator new hands out from now on, on every thread, and has it throw
/// std::bad_alloc instead of handing out block `number`, counted from 0. Those after it succeed,
/// because what threw gives its memory back. It leaves out the forms with an alignment or with
/// std::nothrow, and in MSVC's Debug build blocks of up to 16 bytes: its containers take one each
/// for their checks, also where they promise not to throw.
void FailAllocation(std::size_t number) noexcept;

/// Stops counting, so that no block fails any more, and returns how many it counted, the one that
/// failed included.
std::size_t StopFailing() noexcept;

} // namespace CityGrammar::Testing
