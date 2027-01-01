#include <CityGrammar/Result.hpp>

#include <cstdio>
#include <cstdlib>
#include <string_view>

namespace CityGrammar {

std::string_view ToString(ErrorCode code) noexcept {
    // No default: the compiler flags a code without a case.
    switch (code) {
    case ErrorCode::OutOfRange:
        return "OutOfRange";
    case ErrorCode::FileWriteFailed:
        return "FileWriteFailed";
    case ErrorCode::RuleFileInvalid:
        return "RuleFileInvalid";
    case ErrorCode::SettlementFileInvalid:
        return "SettlementFileInvalid";
    case ErrorCode::Stopped:
        return "Stopped";
    case ErrorCode::NotEnoughMemory:
        return "NotEnoughMemory";
    }
    return "Unknown";
}

namespace Detail {

void ResultHoldsAnError(const Error* error) noexcept {
    if (error == nullptr) {
        std::fprintf(stderr, "City Grammar: read the value of a Result that holds nothing\n");
    } else {
        const std::string_view code = ToString(error->mCode);
        std::fprintf(stderr,
                     "City Grammar: read the value of a Result that holds an error: %.*s: %s\n",
                     static_cast<int>(code.size()), code.data(), error->mMessage.c_str());
    }
    std::fflush(stderr);
    std::abort();
}

void ResultHoldsAValue() noexcept {
    std::fprintf(stderr, "City Grammar: read the error of a Result that holds a value\n");
    std::fflush(stderr);
    std::abort();
}

} // namespace Detail

} // namespace CityGrammar
