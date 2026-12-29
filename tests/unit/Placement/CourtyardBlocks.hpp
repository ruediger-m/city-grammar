#pragma once

#include "Geometry/Grid.hpp"
#include "HandMadeLots.hpp"
#include "Layout/Layout.hpp"
#include "unit/Rules/RuleFileChecks.hpp"

#include <gtest/gtest.h>

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <utility>

// A Layout made by hand for the tests of the shared courtyards of the Contemporary Era, in metres:
// one District with one Block that stays whole as one Lot, and the streets around it.
namespace CourtyardBlocks {

using CityGrammar::Detail::Block;
using CityGrammar::Detail::District;
using CityGrammar::Detail::GridPoint;
using CityGrammar::Detail::Layout;
using CityGrammar::Detail::Lot;
using CityGrammar::Detail::Path;
using CityGrammar::Detail::Ring;
using CityGrammar::Detail::Rings;
using CityGrammar::Detail::Street;
using HandMadeLots::AtM;
using HandMadeLots::RectangleM;

/// The Block and its streets.
struct BlockSpec {
    /// The District Kind, as contemporary.toml spells it.
    std::string mDistrictKind = "apartments";
    /// The length of its south side and its depth, in metres.
    double mWidthM = 100.0;
    double mDepthM = 76.0;
    /// How far its east side leans inwards over its depth, in metres: its north side is that much
    /// shorter than its south side.
    double mLeanM = 0.0;
    /// Whether a street runs along each side, else only along its south and west sides.
    bool mStreetsAllRound = true;
    /// How many such Blocks stand side by side from west to east, with a street between each two.
    /// More than one only with streets all round and no lean.
    std::int64_t mColumns = 1;
};

/// Half the width of each street, in metres.
inline constexpr double kHalfStreetM = 7.5;

/// The Layout that `spec` describes: the first Block's south-west corner at the origin, and a
/// street along its south and west sides, and along its north and east ones too when
/// mStreetsAllRound. The streets meet at the points where their centre lines cross, which both
/// hold.
inline Layout MakeBlock(const BlockSpec& spec) {
    EXPECT_TRUE(spec.mColumns == 1 || (spec.mStreetsAllRound && spec.mLeanM == 0.0));
    Layout layout;
    layout.mPhases.push_back(CityGrammar::Detail::Phase{.mEra = "Contemporary"});
    const double w = spec.mWidthM;
    const double d = spec.mDepthM;
    const double h = kHalfStreetM;
    const auto columns = static_cast<double>(spec.mColumns);
    // The outward normal of the last east side, from (east, 0) to (east - lean, d), and the
    // crossings of the line half a street beyond it with the lines half a street beyond the south
    // and north sides.
    const double east = (columns * w) + ((columns - 1.0) * 2.0 * h);
    const double length = std::sqrt((d * d) + (spec.mLeanM * spec.mLeanM));
    const double normalEast = d / length;
    const double normalNorth = spec.mLeanM / length;
    const double startEast = east + (normalEast * h);
    const double startNorth = normalNorth * h;
    const auto eastAt = [&](double north) {
        return startEast - (spec.mLeanM * (north - startNorth) / d);
    };
    const std::int64_t halfGu = CityGrammar::Detail::MetresToGu(h);
    if (spec.mStreetsAllRound) {
        // The streets between and beside the Blocks, from south to north, and those along the
        // south and north, through each crossing.
        Path south;
        Path north;
        for (std::int64_t column = 0; column <= spec.mColumns; ++column) {
            const bool last = column == spec.mColumns;
            const double westM = (static_cast<double>(column) * (w + (2.0 * h))) - h;
            const GridPoint from = last ? AtM(eastAt(-h), -h) : AtM(westM, -h);
            const GridPoint to = last ? AtM(eastAt(d + h), d + h) : AtM(westM, d + h);
            layout.mStreets.push_back(Street{.mCentreLine = {from, to}, .mHalfWidthGu = halfGu});
            south.push_back(from);
            north.push_back(to);
        }
        layout.mStreets.push_back(Street{.mCentreLine = south, .mHalfWidthGu = halfGu});
        layout.mStreets.push_back(Street{.mCentreLine = north, .mHalfWidthGu = halfGu});
    } else {
        layout.mStreets.push_back(
            Street{.mCentreLine = {AtM(-h - 10.0, -h), AtM(-h, -h), AtM(w + 20.0, -h)},
                   .mHalfWidthGu = halfGu});
        layout.mStreets.push_back(
            Street{.mCentreLine = {AtM(-h, -h - 10.0), AtM(-h, -h), AtM(-h, d + 20.0)},
                   .mHalfWidthGu = halfGu});
    }
    layout.mDistricts.push_back(
        District{.mOutline = {RectangleM(-30.0, -30.0, east + 30.0, d + 30.0)},
                 .mEra = "Contemporary",
                 .mDistrictKind = spec.mDistrictKind});
    for (std::int64_t column = 0; column < spec.mColumns; ++column) {
        const double westM = static_cast<double>(column) * (w + (2.0 * h));
        const bool last = column + 1 == spec.mColumns;
        const Rings area = {{AtM(westM, 0.0), AtM(westM + w, 0.0),
                             AtM(westM + w - (last ? spec.mLeanM : 0.0), d), AtM(westM, d)}};
        const auto block = static_cast<std::uint32_t>(layout.mBlocks.size());
        layout.mBlocks.push_back(Block{.mDistrict = 0, .mArea = area});
        layout.mLots.push_back(Lot{.mBlock = block, .mArea = area});
    }
    return layout;
}

/// The text of contemporary.toml in tests/rules with each of `changes`, a text and what replaces
/// it, which must stand in it.
inline std::string
ChangedRules(std::span<const std::pair<std::string_view, std::string_view>> changes = {}) {
    std::string text = RuleFileChecks::ReadTestRules("contemporary.toml");
    for (const auto& [from, to] : changes) {
        const std::size_t at = text.find(from);
        EXPECT_NE(at, std::string::npos) << from;
        if (at != std::string::npos) {
            text.replace(at, from.size(), to);
        }
    }
    return text;
}

/// The `pattern` Choice of the apartments, every Block `pattern`.
inline std::pair<std::string_view, std::string> ApartmentsPattern(std::string_view pattern) {
    const auto share = [&](std::string_view each) {
        return each == pattern ? "100" : "0";
    };
    return {"from = \"50%: open_edge | 30%: freestanding | 20%: rows\"",
            std::string("from = \"") + share("open_edge") + "%: open_edge | " +
                share("freestanding") + "%: freestanding | " + share("rows") + "%: rows\""};
}

/// The `pattern` Choice of the inner city, every Block `pattern`.
inline std::pair<std::string_view, std::string> InnerCityPattern(std::string_view pattern) {
    const auto share = [&](std::string_view each) {
        return each == pattern ? "100" : "0";
    };
    return {"from = \"40%: closed | 35%: one_side_open | 25%: two_angles\"",
            std::string("from = \"") + share("closed") + "%: closed | " + share("one_side_open") +
                "%: one_side_open | " + share("two_angles") + "%: two_angles\""};
}

} // namespace CourtyardBlocks
