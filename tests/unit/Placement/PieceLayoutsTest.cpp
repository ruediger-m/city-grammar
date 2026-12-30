#include "Growth/Directions.hpp"
#include "Growth/PieceStreets.hpp"
#include "Layout/Layout.hpp"
#include "Layout/LayoutHash.hpp"
#include "Lots/Lots.hpp"
#include "Placement/DistrictPlacement.hpp"
#include "Rules/RuleFile.hpp"
#include "unit/Growth/StreetPieces.hpp"

#include <CityGrammar/Result.hpp>

#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdio>
#include <span>
#include <string>
#include <string_view>

// The Lots and buildings of whole pieces of land filled with streets, exactly, on every system
// (ADR 0001).

using CityGrammar::Detail::Direction;
using CityGrammar::Detail::HashLayout;
using CityGrammar::Detail::Layout;
using CityGrammar::Detail::StreetPiece;
using StreetPieces::Kind;
using StreetPieces::kKinds;

namespace {

constexpr std::uint64_t kSeed = 5;

const CityGrammar::Detail::PhaseFacts kFacts{.mRank = "big_city",
                                             .mRegion = "north",
                                             .mMainBuildings = 2000.0,
                                             .mSettlementMainBuildings = 2000.0};

// HashLayout of a piece after each step.
struct Hashes {
    std::uint64_t mBlocks = 0;
    std::uint64_t mLots = 0;
    std::uint64_t mBuildings = 0;
};

// Fills random piece `index`, of 2 to 20 ha, with the streets, Blocks, Lots and buildings of
// `kind`.
void LayOutPiece(const Kind& kind, std::uint64_t index, Hashes& hashes) {
    StreetPieces::RandomPieceOptions options;
    options.mLeastSquareM = 20'000.0;
    options.mLargestSquareM = 200'000.0;
    const StreetPiece piece = StreetPieces::RandomPiece(index, options);
    const Direction along =
        CityGrammar::Detail::EdgeDirection(piece, CityGrammar::Detail::LongestEdge(piece.mRing));
    Layout layout =
        StreetPieces::LayoutOf(kind, piece, StreetPieces::LayOut(kind, piece, along, index));
    hashes.mBlocks = HashLayout(layout);

    const CityGrammar::Detail::RuleFile& file = StreetPieces::FileOf(kind.mEra);
    const CityGrammar::Result<void> lots =
        CityGrammar::Detail::AddLots(layout, 0, file, kSeed, kFacts, nullptr);
    ASSERT_TRUE(lots.has_value()) << lots.error().mMessage;
    hashes.mLots = HashLayout(layout);

    const CityGrammar::Detail::PlacementSettings settings{
        .mSeed = kSeed, .mPhase = 0, .mPhaseFacts = kFacts, .mCentre = layout.mCentre};
    const CityGrammar::Result<void> placed =
        CityGrammar::Detail::PlaceDistrict(layout, 0, std::span(&file, 1), settings, nullptr);
    ASSERT_TRUE(placed.has_value()) << placed.error().mMessage;
    hashes.mBuildings = HashLayout(layout);
}

// The District Kind called `name`, one of kKinds.
const Kind& KindNamed(std::string_view name) {
    return *std::ranges::find(kKinds, name, &Kind::mName);
}

} // namespace

// On these pieces a Clipper2 that merged multiplications and additions into one step moved corners
// of Lots, and on that of `rows` it even made one more Main Building. The small case made by hand
// is Clipper.FindsACrossingOnAGridPointWithoutMergedOperations.
TEST(PieceLayouts, GiveTheSameLotsAndBuildingsOnEverySystem) {
    // Each piece with the District Kind on it, and the hashes that every system gives, with the
    // Blocks first to show which step differs.
    struct Pinned {
        std::string_view mKind;
        std::uint64_t mPiece = 0;
        Hashes mHashes;
    };
    const std::array<Pinned, 3> pinned = {{
        {.mKind = "tenements",
         .mPiece = 8,
         .mHashes = {.mBlocks = 0x295968B0FF77EEE0ULL,
                     .mLots = 0x798CB7E8D32F7858ULL,
                     .mBuildings = 0x8661D7DEB2C0E5A3ULL}},
        {.mKind = "rows",
         .mPiece = 115,
         .mHashes = {.mBlocks = 0x4A90E01DAE600CA6ULL,
                     .mLots = 0xDF546DDE96E37DD3ULL,
                     .mBuildings = 0xDAA66938BB2D0B06ULL}},
        {.mKind = "villas",
         .mPiece = 14,
         .mHashes = {.mBlocks = 0x52AA348E04F8A652ULL,
                     .mLots = 0xA1207DAB1CB2F031ULL,
                     .mBuildings = 0x960FBA77DC5235AFULL}},
    }};
    for (const Pinned& expected : pinned) {
        const Kind& kind = KindNamed(expected.mKind);
        SCOPED_TRACE(kind.mName);
        Hashes hashes;
        ASSERT_NO_FATAL_FAILURE(LayOutPiece(kind, expected.mPiece, hashes));
        std::printf("%s: 0x%016llXULL, 0x%016llXULL, 0x%016llXULL\n",
                    std::string(kind.mName).c_str(),
                    static_cast<unsigned long long>(hashes.mBlocks),
                    static_cast<unsigned long long>(hashes.mLots),
                    static_cast<unsigned long long>(hashes.mBuildings));
        EXPECT_EQ(hashes.mBlocks, expected.mHashes.mBlocks);
        EXPECT_EQ(hashes.mLots, expected.mHashes.mLots);
        EXPECT_EQ(hashes.mBuildings, expected.mHashes.mBuildings);
    }
}
