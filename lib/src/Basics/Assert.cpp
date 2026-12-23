#include "Basics/Assert.hpp"

#include <cstdio>
#include <cstdlib>

namespace CityGrammar::Detail {

void AssertionFailed(const char* file, int line, const char* condition,
                     const char* message) noexcept {
    std::fprintf(stderr, "%s(%d): City Grammar assertion failed: %s (%s)\n", file, line, message,
                 condition);
    std::fflush(stderr);
    std::abort();
}

} // namespace CityGrammar::Detail
