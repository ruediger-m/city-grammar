#include "Objects/AreaPieces.hpp"

#include "Geometry/Clipper.hpp"
#include "Geometry/Grid.hpp"

#include <gtest/gtest.h>

#include <cstdint>
#include <optional>
#include <vector>

// Land cut into pieces, without the slivers that cutting leaves.

namespace {

using CityGrammar::Detail::BooleanOperation;
using CityGrammar::Detail::kLeastPieceWidthM;
using CityGrammar::Detail::MetresToGu;
using CityGrammar::Detail::PiecesOf;
using CityGrammar::Detail::Rings;

// A strip 100 m long and `wideGu` wide.
Rings Strip(std::int64_t wideGu) {
    const std::int64_t hundred = MetresToGu(100.0);
    return {{{.mEast = 0, .mNorth = 0},
             {.mEast = hundred, .mNorth = 0},
             {.mEast = hundred, .mNorth = wideGu},
             {.mEast = 0, .mNorth = wideGu}}};
}

TEST(AreaPieces, LeavesOutPiecesNarrowerOnAverageThanTheLeastWidth) {
    // A strip 100 m long and w wide is 100 w / (100 + w) wide on average, which is below 1 cm for
    // 10 grid units (9.8 mm), and above it for 11 (10.7 mm).
    ASSERT_EQ(kLeastPieceWidthM, 0.01);

    const std::optional<std::vector<Rings>> narrow =
        PiecesOf(BooleanOperation::Union, Strip(10), {});
    ASSERT_TRUE(narrow.has_value());
    EXPECT_TRUE(narrow->empty());

    const std::optional<std::vector<Rings>> wide = PiecesOf(BooleanOperation::Union, Strip(11), {});
    ASSERT_TRUE(wide.has_value());
    EXPECT_EQ(wide->size(), 1U);
}

} // namespace
