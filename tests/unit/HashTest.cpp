#include "Basics/Hash.hpp"

#include "Basics/WordHash.hpp"

#include <gtest/gtest.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <string>
#include <variant>

using CityGrammar::Detail::Hash;
using CityGrammar::Detail::MixBits;
using CityGrammar::Detail::StreamId;
using CityGrammar::Detail::ToUnitDouble;
using CityGrammar::Detail::WordHash;

namespace {

constexpr auto kStream = static_cast<StreamId>(1);

} // namespace

TEST(Hash, MixBitsIsSplitMix64sFinaliser) {
    // SplitMix64's published first two outputs for seed 0.
    EXPECT_EQ(MixBits(CityGrammar::Detail::kGoldenGamma), 0xE220A8397B1DCDAFULL);
    EXPECT_EQ(MixBits(2 * CityGrammar::Detail::kGoldenGamma), 0x6E789E6AA1B965F4ULL);
}

// Changing any of these values changes every Settlement.
TEST(Hash, GivesThePinnedValues) {
    EXPECT_EQ(Hash(0, kStream), 0x0397AB29740681D9ULL);
    EXPECT_EQ(Hash(0, kStream, 0, 0), 0xE2352BDF675853A5ULL);
    EXPECT_EQ(Hash(1, kStream, 0, 0), 0xE138D2250316CDCFULL);
    EXPECT_EQ(Hash(42, kStream, -1, 7), 0x873F5B1E6C555588ULL);
    EXPECT_EQ(Hash(std::numeric_limits<std::uint64_t>::max(), kStream,
                   std::numeric_limits<std::int64_t>::min(),
                   std::numeric_limits<std::int64_t>::max(), 3),
              0xB2176EC8CB24641EULL);
    EXPECT_EQ(Hash(12345, static_cast<StreamId>(2), 5), 0x5409320098BCF650ULL);
}

TEST(Hash, PrefixContinuesTheSameHash) {
    using CityGrammar::Detail::HashPrefix;
    EXPECT_EQ(HashPrefix(42, kStream).Hash(), Hash(42, kStream));
    EXPECT_EQ(HashPrefix(42, kStream).Hash(-1, 7), Hash(42, kStream, -1, 7));
    EXPECT_EQ(HashPrefix(42, kStream, -1).Hash(7), Hash(42, kStream, -1, 7));
    EXPECT_EQ(HashPrefix(42, kStream, -1, 7).Hash(), Hash(42, kStream, -1, 7));
    EXPECT_EQ(HashPrefix(5, static_cast<StreamId>(2), 0U, 3).Hash(std::int64_t{-9}, 11),
              Hash(5, static_cast<StreamId>(2), 0U, 3, std::int64_t{-9}, 11));
    static_assert(HashPrefix(42, kStream, -1).Hash(7) == 0x873F5B1E6C555588ULL);
}

TEST(Hash, IsAConstantExpression) {
    static_assert(Hash(42, kStream, -1, 7) == 0x873F5B1E6C555588ULL);
}

TEST(Hash, DependsOnTheSeedTheStreamAndEveryCoordinate) {
    const std::uint64_t base = Hash(7, kStream, 3, 4);
    EXPECT_NE(Hash(8, kStream, 3, 4), base);
    EXPECT_NE(Hash(7, static_cast<StreamId>(2), 3, 4), base);
    EXPECT_NE(Hash(7, kStream, 2, 4), base);
    EXPECT_NE(Hash(7, kStream, 3, 5), base);
    EXPECT_NE(Hash(7, kStream, 3, 4, 0), base);
    EXPECT_NE(Hash(7, kStream, 4, 3), base);
}

TEST(Hash, SignedCoordinatesHashTheSameAtAnyWidth) {
    EXPECT_EQ(Hash(7, kStream, std::int32_t{-5}, std::int16_t{9}),
              Hash(7, kStream, std::int64_t{-5}, std::int64_t{9}));
    EXPECT_EQ(Hash(7, kStream, std::int32_t{-1}), Hash(7, kStream, std::int64_t{-1}));
}

TEST(Hash, NeighbouringCoordinatesSetEveryBitAboutHalfTheTime) {
    constexpr int kCount = 4096;
    std::array<int, 64> setCounts = {};
    for (int east = 0; east < 64; ++east) {
        for (int north = 0; north < kCount / 64; ++north) {
            const std::uint64_t hash = Hash(1, kStream, east, north);
            for (std::size_t bit = 0; bit < setCounts.size(); ++bit) {
                setCounts[bit] += static_cast<int>((hash >> bit) & 1U);
            }
        }
    }
    // Each count is binomial with a standard deviation of 32, so this allows more than 6 of them.
    for (std::size_t bit = 0; bit < setCounts.size(); ++bit) {
        EXPECT_GT(setCounts[bit], kCount / 2 - 200) << "bit " << bit;
        EXPECT_LT(setCounts[bit], kCount / 2 + 200) << "bit " << bit;
    }
}

TEST(Hash, ToUnitDoubleCoversTheHalfOpenUnitInterval) {
    EXPECT_EQ(ToUnitDouble(0), 0.0);
    EXPECT_EQ(ToUnitDouble(std::uint64_t{1} << 63U), 0.5);
    EXPECT_LT(ToUnitDouble(std::numeric_limits<std::uint64_t>::max()), 1.0);
    EXPECT_EQ(ToUnitDouble(std::numeric_limits<std::uint64_t>::max()), 1.0 - 0x1.0p-53);
}

// Changing any of these values changes every Settlement.
TEST(Hash, TheStreamsKeepTheirNumbers) {
    EXPECT_EQ(static_cast<std::uint32_t>(StreamId::Choice), 1U);
    EXPECT_EQ(static_cast<std::uint32_t>(StreamId::Chance), 2U);
    EXPECT_EQ(static_cast<std::uint32_t>(StreamId::Shares), 3U);
    EXPECT_EQ(static_cast<std::uint32_t>(StreamId::DistrictKind), 4U);
    EXPECT_EQ(static_cast<std::uint32_t>(StreamId::LotWidth), 5U);
}

// FNV-1a's published 64-bit values, so changing any of them changes every Settlement.
TEST(Hash, HashTextIsFnv1a) {
    using CityGrammar::Detail::HashText;
    static_assert(HashText("") == 0xCBF29CE484222325ULL);
    EXPECT_EQ(HashText("a"), 0xAF63DC4C8601EC8CULL);
    EXPECT_EQ(HashText("foobar"), 0x85944171F73967E8ULL);
    // The bytes of UTF-8, each taken as unsigned.
    EXPECT_EQ(HashText("\xC3\xBC"), 0x0AC20A07B71807EAULL);
    EXPECT_NE(HashText("rear_building"), HashText("rear_buildinG"));
}

TEST(WordHash, TellsTextsApartThatRunIntoEachOther) {
    WordHash one;
    one.AddText("ab");
    one.AddText("c");
    WordHash other;
    other.AddText("a");
    other.AddText("bc");
    EXPECT_NE(one.Value(), other.Value());
    WordHash again;
    again.AddText("ab");
    again.AddText("c");
    EXPECT_EQ(one.Value(), again.Value());
}

TEST(WordHash, MixesInAFlagAsTheWordOneOrZero) {
    WordHash yes;
    yes.AddFlag(true);
    WordHash one;
    one.Add(std::uint64_t{1});
    EXPECT_EQ(yes.Value(), one.Value());
    WordHash no;
    no.AddFlag(false);
    WordHash zero;
    zero.Add(std::uint64_t{0});
    EXPECT_EQ(no.Value(), zero.Value());
}

// A variant goes in with which of its types it holds, so that the same bits in another type give
// another hash.
TEST(WordHash, MixesInWhichTypeAVariantHoldsAndWhatItHolds) {
    using Value = std::variant<double, bool, std::string>;
    const auto hashOf = [](const Value& value) {
        WordHash hash;
        hash.AddHeld(value);
        return hash.Value();
    };
    WordHash number;
    number.Add(std::uint64_t{0});
    number.Add(2.5);
    EXPECT_EQ(hashOf(Value(2.5)), number.Value());
    WordHash word;
    word.Add(std::uint64_t{2});
    word.AddText("red");
    EXPECT_EQ(hashOf(Value(std::string("red"))), word.Value());
    EXPECT_NE(hashOf(Value(true)), hashOf(Value(1.0)));
    EXPECT_NE(hashOf(Value(false)), hashOf(Value(0.0)));
    EXPECT_NE(hashOf(Value(2.5)), hashOf(Value(3.5)));
}
