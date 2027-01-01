#pragma once

#include "Basics/Hash.hpp"

#include <bit>
#include <cstdint>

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

    /// The hash of everything mixed in so far.
    [[nodiscard]] std::uint64_t Value() const noexcept { return mState; }

private:
    std::uint64_t mState = 0;
};

} // namespace CityGrammar::Detail
