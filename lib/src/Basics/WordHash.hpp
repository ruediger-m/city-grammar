#pragma once

#include "Basics/Hash.hpp"

#include <bit>
#include <cstdint>
#include <string_view>
#include <variant>

// A hash of what a host got before, so that the library can tell it what changed since.

namespace CityGrammar::Detail {

/// A hash that takes one word after the other, each mixed in as Hash mixes a coordinate. It only
/// compares two results on one system, so it needs no StreamId and draws no random value.
class WordHash {
public:
    /// Mixes in `word`.
    void Add(std::uint64_t word) noexcept { mState = MixBits(mState ^ (word * kGoldenGamma)); }

    /// Mixes in the bits of `value`.
    void Add(double value) noexcept { Add(std::bit_cast<std::uint64_t>(value)); }

    /// Mixes in two words of 32 bits as one, so that a mesh takes half as many steps.
    void Add(std::uint32_t low, std::uint32_t high) noexcept {
        Add(static_cast<std::uint64_t>(low) | (static_cast<std::uint64_t>(high) << 32U));
    }

    /// Mixes in the bits of two floats as one word.
    void Add(float low, float high) noexcept {
        Add(std::bit_cast<std::uint32_t>(low), std::bit_cast<std::uint32_t>(high));
    }

    /// Mixes in `yes` as the word 1 or 0.
    void AddFlag(bool yes) noexcept { Add(static_cast<std::uint64_t>(yes ? 1U : 0U)); }

    /// Mixes in the length of `text` and then its HashText, so that two texts one after the other
    /// can't give the words of two others.
    void AddText(std::string_view text) noexcept {
        Add(static_cast<std::uint64_t>(text.size()));
        Add(HashText(text));
    }

    /// Mixes in which of its types `value` holds, then what it holds: a `double`, a `bool` or a
    /// text. A variant with another type doesn't compile, so none is left out unnoticed.
    template <class... Types>
    void AddHeld(const std::variant<Types...>& value) noexcept {
        Add(static_cast<std::uint64_t>(value.index()));
        (AddIfHeld<Types>(value), ...);
    }

    /// The hash of everything mixed in so far.
    [[nodiscard]] std::uint64_t Value() const noexcept { return mState; }

private:
    void AddOne(double value) noexcept { Add(value); }
    void AddOne(bool yes) noexcept { AddFlag(yes); }
    void AddOne(std::string_view text) noexcept { AddText(text); }

    template <class Type, class... Types>
    void AddIfHeld(const std::variant<Types...>& value) noexcept {
        if (const Type* held = std::get_if<Type>(&value)) {
            AddOne(*held);
        }
    }

    std::uint64_t mState = 0;
};

} // namespace CityGrammar::Detail
