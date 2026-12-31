#pragma once

#include <cstdint>

// How much heap memory the program holds at most while something is made. HeapCount.cpp replaces
// the global operator new and operator delete of the program, so it counts what the library, the
// standard library and the libraries built from C++ ask of them, on every thread. It doesn't count
// what a library takes with malloc, as lodepng does for the bytes of a PNG, nor what the forms of
// operator new with an alignment hand out, nor the memory of the threads' stacks or of the code.

namespace CityGrammar::Bench {

/// Starts counting from zero: from now on, the bytes that operator new hands out count up, and
/// they count down when operator delete takes them back. Taking back a block from before the count
/// changes nothing. Precondition: no count runs.
void StartHeapCount() noexcept;

/// Stops counting, and returns the most bytes that were held beyond those held when it started:
/// 0 when nothing was added. Precondition: a count runs.
[[nodiscard]] std::int64_t StopHeapCount() noexcept;

} // namespace CityGrammar::Bench
