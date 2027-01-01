#include "Growth/CentreLand.hpp"

#include "Geometry/Grid.hpp"
#include "Growth/Directions.hpp"
#include "Layout/Layout.hpp"
#include "Layout/StreetLand.hpp"

#include <gtest/gtest.h>

#include <cstddef>
#include <cstdint>
#include <format>
#include <optional>
#include <vector>

using CityGrammar::Detail::Churchyard;
using CityGrammar::Detail::Direction;
using CityGrammar::Detail::InMetres;
using CityGrammar::Detail::kChurchyardLongBeside;
using CityGrammar::Detail::KeepsClear;
using CityGrammar::Detail::MetresToGu;
using CityGrammar::Detail::Path;
using CityGrammar::Detail::PointM;
using CityGrammar::Detail::Rings;
using CityGrammar::Detail::Street;
using CityGrammar::Detail::StreetLand;
using CityGrammar::Detail::ToGrid;
using CityGrammar::Detail::Turn;

namespace {

constexpr double kAreaSquareM = 900.0;

// A bent street of 12 m that passes the origin `pastM` metres to its north, or ends `pastM` metres
// east of it when `ends` is set.
Path StreetPast(double pastM, bool ends) {
    if (ends) {
        return {ToGrid({.mEastM = pastM, .mNorthM = 0.0}),
                ToGrid({.mEastM = 60.0, .mNorthM = 10.0}),
                ToGrid({.mEastM = 120.0, .mNorthM = 0.0})};
    }
    return {ToGrid({.mEastM = -90.0, .mNorthM = pastM - 15.0}),
            ToGrid({.mEastM = -30.0, .mNorthM = pastM}), ToGrid({.mEastM = 40.0, .mNorthM = pastM}),
            ToGrid({.mEastM = 90.0, .mNorthM = pastM + 20.0})};
}

} // namespace

TEST(Churchyard, IsSurelyCrossedOnlyByAStreetWhoseLandItDoesNotKeepClearOf) {
    std::size_t crossed = 0;
    std::size_t clearOfAll = 0;
    for (std::uint64_t seed = 0; seed < 20; ++seed) {
        const Churchyard churchyard(seed, 0, kAreaSquareM, kChurchyardLongBeside);
        const Direction along = Turn(Direction{}, (static_cast<double>(seed) - 10.0) / 80.0);
        for (const bool ends : {false, true}) {
            for (std::int64_t pastM = 0; pastM <= 40; ++pastM) {
                SCOPED_TRACE(std::format("seed {}, {} m, ends {}", seed, pastM, ends));
                const Path line = StreetPast(static_cast<double>(pastM), ends);
                const std::vector<Street> streets = {
                    {.mCentreLine = line, .mHalfWidthGu = MetresToGu(6.0)}};
                const std::optional<Rings> land = StreetLand(streets);
                ASSERT_TRUE(land.has_value());
                const std::optional<bool> clear =
                    KeepsClear(churchyard.RingAt(PointM{}, along, 1.0), *land);
                ASSERT_TRUE(clear.has_value());
                clearOfAll += *clear ? 1U : 0U;
                if (churchyard.SurelyCrossedBy(InMetres(line), PointM{}, along)) {
                    EXPECT_FALSE(*clear);
                    ++crossed;
                }
            }
        }
    }
    // Both answers came often enough: the street lies within 12 m or beyond 27 m in many of them.
    EXPECT_GT(crossed, 400U);
    EXPECT_GT(clearOfAll, 200U);
}

TEST(Churchyard, IsSurelyCrossedByAStreetThroughItsMiddleButNotByOneBesideIt) {
    const Churchyard churchyard(1, 0, kAreaSquareM, kChurchyardLongBeside);
    EXPECT_TRUE(churchyard.SurelyCrossedBy(InMetres(StreetPast(0.0, false)), {}, {}));
    EXPECT_FALSE(churchyard.SurelyCrossedBy(InMetres(StreetPast(40.0, false)), {}, {}));
    EXPECT_FALSE(churchyard.SurelyCrossedBy({}, {}, {}));
}
