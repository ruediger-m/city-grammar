#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <variant>

namespace CityGrammar {

/// What went wrong, for failures a correct host can meet. Codes keep their values: a new code goes
/// at the end.
enum class ErrorCode : std::int32_t {
    /// A value the host passed in, or a value in a file, is outside its allowed range, or not a
    /// number.
    OutOfRange = 1,
    /// A file could not be written: its folder doesn't exist, it is read-only or the disk is full,
    /// or what was to go in it was malformed.
    FileWriteFailed = 2,
    /// A Rule File is not valid TOML, or breaks a rule of the Rule File language, and the line,
    /// column and key path say where.
    RuleFileInvalid = 3,
    /// A Settlement File is not valid TOML, has a mistake in its form, or comes from a version of
    /// City Grammar that this one is too old to open. The line, column and key path say where.
    SettlementFileInvalid = 4,
    /// The host stopped the work through the flag it passed in, so it made nothing.
    Stopped = 5,
    /// There was not enough memory for the work, so it made nothing. The host may try again once
    /// more memory is free.
    NotEnoughMemory = 6,
};

/// The code's name, such as "OutOfRange", for logs and messages. A value that is not one of the
/// codes gives "Unknown".
[[nodiscard]] std::string_view ToString(ErrorCode code) noexcept;

/// A failure a correct host can meet, such as a value out of range.
struct Error {
    /// What kind of failure it is.
    ErrorCode mCode;
    /// A sentence for people, in English and UTF-8. On Linux, a path in it keeps its own bytes,
    /// which may not be UTF-8.
    std::string mMessage = {};
    /// Where the bad value is, as its file names it, such as "streets.width_m". Empty when the
    /// error is not about one value.
    std::string mKeyPath = {};
    /// The line in the file where the bad value is, counted from 1, or 0 when the error doesn't
    /// come from a file.
    std::int32_t mLine = 0;
    /// The column in the file where the bad value is, counted from 1, or 0 when the error doesn't
    /// come from a file.
    std::int32_t mColumn = 0;
    /// The place, counted from 0, of the Rule File with the mistake in the list of Rule Files that
    /// the host passed in, such as `ruleFiles` of MakeSettlement. Empty when the error is not about
    /// one of them, and for a function that gets one Rule File alone, such as CheckRuleFile.
    std::optional<std::uint32_t> mRuleFile = std::nullopt;
};

/// Wraps an Error so that it can initialise a Result, as `std::unexpected` does for
/// `std::expected`: `return Unexpected(error);`.
class Unexpected {
public:
    /// Wraps the error.
    explicit Unexpected(Error error) noexcept : mError(std::move(error)) {}

    /// The wrapped error.
    [[nodiscard]] const Error& error() const& noexcept { return mError; }
    /// The wrapped error, moved out.
    [[nodiscard]] Error&& error() && noexcept { return std::move(mError); }

private:
    Error mError;
};

namespace Detail {

/// Prints the error, then aborts: a Result's value was read although it holds an error. The error
/// is null only if a Result lost its contents to an exception while being assigned.
[[noreturn]] void ResultHoldsAnError(const Error* error) noexcept;
/// Prints a message, then aborts: a Result's error was read although it holds a value.
[[noreturn]] void ResultHoldsAValue() noexcept;

} // namespace Detail

/// Either a value or an Error, shaped like C++23's `std::expected<T, Error>`, so that it can become
/// one later. It keeps `std::expected`'s member names. Reading the value of a Result that holds an
/// error, or the error of one that holds a value, prints a message and aborts the program, because
/// the library lets no exception out (ADR 0002).
template <class T>
class [[nodiscard]] Result {
public:
    using value_type = T;
    using error_type = Error;

    /// Holds a copy of the value.
    Result(const T& value) noexcept : mStorage(std::in_place_index<0>, value) {}
    /// Holds the value.
    Result(T&& value) noexcept : mStorage(std::in_place_index<0>, std::move(value)) {}
    /// Holds the error.
    Result(Unexpected error) noexcept
        : mStorage(std::in_place_index<1>, std::move(error).error()) {}

    /// Whether the Result holds a value rather than an error.
    [[nodiscard]] bool has_value() const noexcept { return mStorage.index() == 0; }
    /// Whether the Result holds a value rather than an error.
    explicit operator bool() const noexcept { return has_value(); }

    /// The value. Aborts if the Result holds an error.
    [[nodiscard]] T& value() & noexcept { return *ValuePointer(); }
    /// The value. Aborts if the Result holds an error.
    [[nodiscard]] const T& value() const& noexcept { return *ValuePointer(); }
    /// The value, moved out. Aborts if the Result holds an error.
    [[nodiscard]] T&& value() && noexcept { return std::move(*ValuePointer()); }

    /// The error. Aborts if the Result holds a value.
    [[nodiscard]] const Error& error() const& noexcept { return *ErrorPointer(); }
    /// The error, moved out. Aborts if the Result holds a value.
    [[nodiscard]] Error&& error() && noexcept { return std::move(*ErrorPointer()); }

    /// The value. Aborts if the Result holds an error.
    [[nodiscard]] T& operator*() & noexcept { return *ValuePointer(); }
    /// The value. Aborts if the Result holds an error.
    [[nodiscard]] const T& operator*() const& noexcept { return *ValuePointer(); }
    /// The value, moved out. Aborts if the Result holds an error.
    [[nodiscard]] T&& operator*() && noexcept { return std::move(*ValuePointer()); }
    /// The value's members. Aborts if the Result holds an error.
    [[nodiscard]] T* operator->() noexcept { return ValuePointer(); }
    /// The value's members. Aborts if the Result holds an error.
    [[nodiscard]] const T* operator->() const noexcept { return ValuePointer(); }

private:
    // Never null: each either finds what it looks for or aborts.
    [[nodiscard]] T* ValuePointer() noexcept {
        if (T* value = std::get_if<0>(&mStorage)) {
            return value;
        }
        Detail::ResultHoldsAnError(std::get_if<1>(&mStorage));
    }
    [[nodiscard]] const T* ValuePointer() const noexcept {
        if (const T* value = std::get_if<0>(&mStorage)) {
            return value;
        }
        Detail::ResultHoldsAnError(std::get_if<1>(&mStorage));
    }
    [[nodiscard]] Error* ErrorPointer() noexcept {
        if (Error* error = std::get_if<1>(&mStorage)) {
            return error;
        }
        Detail::ResultHoldsAValue();
    }
    [[nodiscard]] const Error* ErrorPointer() const noexcept {
        if (const Error* error = std::get_if<1>(&mStorage)) {
            return error;
        }
        Detail::ResultHoldsAValue();
    }

    std::variant<T, Error> mStorage;
};

/// Success with no value, or an Error, shaped like C++23's `std::expected<void, Error>`.
template <>
class [[nodiscard]] Result<void> {
public:
    using value_type = void;
    using error_type = Error;

    /// Success.
    Result() noexcept = default;
    /// Holds the error.
    Result(Unexpected error) noexcept : mError(std::move(error).error()) {}

    /// Whether the Result is a success rather than an error.
    [[nodiscard]] bool has_value() const noexcept { return !mError.has_value(); }
    /// Whether the Result is a success rather than an error.
    explicit operator bool() const noexcept { return has_value(); }

    /// Does nothing on success. Aborts if the Result holds an error.
    void value() const noexcept {
        if (mError.has_value()) {
            Detail::ResultHoldsAnError(&*mError);
        }
    }

    /// The error. Aborts if the Result is a success.
    [[nodiscard]] const Error& error() const& noexcept { return *ErrorPointer(); }
    /// The error, moved out. Aborts if the Result is a success.
    [[nodiscard]] Error&& error() && noexcept { return std::move(*ErrorPointer()); }

private:
    [[nodiscard]] Error* ErrorPointer() noexcept {
        if (!mError.has_value()) {
            Detail::ResultHoldsAValue();
        }
        return &*mError;
    }
    [[nodiscard]] const Error* ErrorPointer() const noexcept {
        if (!mError.has_value()) {
            Detail::ResultHoldsAValue();
        }
        return &*mError;
    }

    std::optional<Error> mError;
};

} // namespace CityGrammar
