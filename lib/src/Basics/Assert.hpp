#pragma once

// CITY_GRAMMAR_ASSERT(condition, "message") checks a documented precondition or an internal
// invariant (docs/coding-conventions.md). A mistake in the calling code is an assert; input a
// correct host can get wrong is a Result. On failure it prints the file, line and message, then
// aborts.
//
// It is active when CITY_GRAMMAR_ASSERTIONS is 1. Without a definition from the build, that follows
// NDEBUG: on in Debug builds, off in Release. The CMake cache variable CITY_GRAMMAR_ASSERTIONS
// overrides it, and the preset linux-sanitizers turns it on.

#if !defined(CITY_GRAMMAR_ASSERTIONS)
#if defined(NDEBUG)
#define CITY_GRAMMAR_ASSERTIONS 0
#else
#define CITY_GRAMMAR_ASSERTIONS 1
#endif
#endif

namespace CityGrammar::Detail {

/// Prints where an assertion failed and its message to stderr, then aborts.
[[noreturn]] void AssertionFailed(const char* file, int line, const char* condition,
                                  const char* message) noexcept;

} // namespace CityGrammar::Detail

#if CITY_GRAMMAR_ASSERTIONS
#define CITY_GRAMMAR_ASSERT(condition, message)                                                    \
    ((condition)                                                                                   \
         ? static_cast<void>(0)                                                                    \
         : ::CityGrammar::Detail::AssertionFailed(__FILE__, __LINE__, #condition, (message)))
#else
// sizeof doesn't evaluate the condition, but still counts its variables as used.
#define CITY_GRAMMAR_ASSERT(condition, message)                                                    \
    static_cast<void>(sizeof(static_cast<bool>(condition)))
#endif
