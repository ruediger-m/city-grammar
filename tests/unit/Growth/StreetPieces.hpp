#pragma once

#include "Basics/Hash.hpp"
#include "Blocks/Blocks.hpp"
#include "Geometry/Clipper.hpp"
#include "Geometry/Grid.hpp"
#include "Geometry/Polygon.hpp"
#include "Geometry/Predicates.hpp"
#include "Geometry/Rings.hpp"
#include "Growth/CutInTwo.hpp"
#include "Growth/Directions.hpp"
#include "Growth/GridStreets.hpp"
#include "Growth/LongSide.hpp"
#include "Growth/Phases.hpp"
#include "Growth/PieceStreets.hpp"
#include "Growth/StreetNet.hpp"
#include "Layout/Layout.hpp"
#include "Layout/StreetLand.hpp"
#include "Rules/Evaluation.hpp"
#include "Rules/Notation.hpp"
#include "Rules/RuleFile.hpp"
#include "unit/Rules/RuleFileChecks.hpp"

#include <CityGrammar/SettlementSettings.hpp>

#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

// What the tests of the street techniques of a piece share: the values of the five District Kinds
// from the shipped Rule Files, pieces made by hand and at random, and a Layout of a piece with its
// streets, so that StreetNet, AddBlocks and CheckLayout can look at them.
namespace StreetPieces {

using CityGrammar::Detail::CutValues;
using CityGrammar::Detail::Direction;
using CityGrammar::Detail::GridPoint;
using CityGrammar::Detail::GridValues;
using CityGrammar::Detail::Layout;
using CityGrammar::Detail::MetresToGu;
using CityGrammar::Detail::OlderStreetEnd;
using CityGrammar::Detail::Path;
using CityGrammar::Detail::PieceStreets;
using CityGrammar::Detail::PointM;
using CityGrammar::Detail::Ring;
using CityGrammar::Detail::Rings;
using CityGrammar::Detail::RuleFile;
using CityGrammar::Detail::Street;
using CityGrammar::Detail::StreetPiece;
using CityGrammar::Detail::ToGrid;
using CityGrammar::Detail::ToMetres;

inline constexpr std::string_view kGruenderzeit = "Gründerzeit";
inline constexpr std::string_view kContemporary = "Contemporary";

/// One of the five District Kinds whose streets fill pieces.
struct Kind {
    std::string_view mEra;
    std::string_view mName;
    bool mIsGrid = true;
};

inline constexpr std::array<Kind, 5> kKinds = {{{kGruenderzeit, "tenements", true},
                                                {kGruenderzeit, "rows", true},
                                                {kGruenderzeit, "villas", true},
                                                {kContemporary, "apartments", false},
                                                {kContemporary, "inner_city", false}}};

inline const RuleFile& FileOf(std::string_view era) {
    static const RuleFile gruenderzeit =
        RuleFileChecks::ReadBuiltInOfEra(kGruenderzeit).value_or(RuleFile{});
    static const RuleFile contemporary =
        RuleFileChecks::ReadBuiltInOfEra(kContemporary).value_or(RuleFile{});
    return era == kGruenderzeit ? gruenderzeit : contemporary;
}

/// The number that `key` of the `streets` of `kind` in `file` gives, worked out for a big city.
inline double StreetsNumber(const RuleFile& file, const Kind& kind, std::string_view key) {
    const auto found = std::ranges::find(file.mDistrictKinds, kind.mName,
                                         &CityGrammar::Detail::DistrictKind::mName);
    EXPECT_NE(found, file.mDistrictKinds.end()) << kind.mName;
    if (found == file.mDistrictKinds.end()) {
        return 0.0;
    }
    const auto* cases = CityGrammar::Detail::CasesOf(found->mStreets, key);
    EXPECT_NE(cases, nullptr) << kind.mName << " " << key;
    if (cases == nullptr) {
        return 0.0;
    }
    CityGrammar::Detail::Evaluator evaluator(
        file, static_cast<std::size_t>(found - file.mDistrictKinds.begin()), 0);
    const CityGrammar::Detail::FactValues facts = CityGrammar::Detail::EverywhereFacts(
        CityGrammar::Rank::BigCity, CityGrammar::Region::North, 2000.0, 2000.0);
    const CityGrammar::Detail::Place place{};
    const std::optional<std::size_t> at = evaluator.FirstCase(*cases, key, facts, place);
    EXPECT_TRUE(at.has_value()) << kind.mName << " " << key;
    if (!at.has_value()) {
        return 0.0;
    }
    const auto result = evaluator.ValueResult((*cases)[*at].mDo.mValue, facts, place);
    const double* number = result.has_value() ? std::get_if<double>(&*result) : nullptr;
    EXPECT_NE(number, nullptr) << kind.mName << " " << key;
    return number != nullptr ? *number : 0.0;
}

/// The number that `key` of the `streets` of `kind` gives, worked out for a big city.
inline double StreetsNumber(const Kind& kind, std::string_view key) {
    return StreetsNumber(FileOf(kind.mEra), kind, key);
}

inline GridValues GridValuesOf(const Kind& kind) {
    return {.mBlockLengthM = StreetsNumber(kind, "block_length"),
            .mBlockDepthM = StreetsNumber(kind, "block_depth"),
            .mSideStreetM = StreetsNumber(kind, "side_street"),
            .mWideStreetM = StreetsNumber(kind, "wide_street")};
}

inline CutValues CutValuesOf(const Kind& kind) {
    return {.mBlockLengthM = StreetsNumber(kind, "block_length"),
            .mBlockDepthM = StreetsNumber(kind, "block_depth"),
            .mStreetM = StreetsNumber(kind, "street"),
            .mFirstStreetsM = StreetsNumber(kind, "first_streets"),
            .mFirstRounds = static_cast<std::size_t>(StreetsNumber(kind, "first_rounds")),
            .mGreenAxisM = StreetsNumber(kind, "green_axis"),
            .mAxisLeanPercent = StreetsNumber(kind, "axis_lean")};
}

/// The streets of `kind` in `piece`, along `longSide`, with the values of its Rule File, scaled
/// by `scale` for `block_length` and `block_depth`.
inline PieceStreets LayOut(const Kind& kind, const StreetPiece& piece, const Direction& longSide,
                           std::uint64_t seed, bool greenAxis = false, double scale = 1.0) {
    const CityGrammar::Detail::PieceKey key{.mSeed = seed, .mPhase = 1, .mPiece = 0};
    if (kind.mIsGrid) {
        GridValues values = GridValuesOf(kind);
        values.mBlockLengthM *= scale;
        values.mBlockDepthM *= scale;
        return CityGrammar::Detail::GridStreets(piece, longSide, values, key);
    }
    CutValues values = CutValuesOf(kind);
    values.mBlockLengthM *= scale;
    values.mBlockDepthM *= scale;
    return CityGrammar::Detail::CutInTwo(piece, longSide, values, greenAxis, key);
}

/// A piece of `ring` in metres, with streets of half width `halfWidthM` on every edge.
inline StreetPiece PieceOf(std::span<const PointM> ring, double halfWidthM) {
    StreetPiece piece;
    for (const PointM& point : ring) {
        piece.mRing.push_back(ToGrid(point));
        piece.mHalfWidthGuOfEachEdge.emplace_back(MetresToGu(halfWidthM));
    }
    return piece;
}

/// A rectangle from the origin, `eastM` long and `northM` deep, with streets of half width
/// `halfWidthM` on every edge.
inline StreetPiece Rectangle(double eastM, double northM, double halfWidthM) {
    const std::array<PointM, 4> ring = {{{.mEastM = 0.0, .mNorthM = 0.0},
                                         {.mEastM = eastM, .mNorthM = 0.0},
                                         {.mEastM = eastM, .mNorthM = northM},
                                         {.mEastM = 0.0, .mNorthM = northM}}};
    return PieceOf(ring, halfWidthM);
}

/// A random number in [0, 1) for random piece `index`, its attempt and `question`.
inline double Roll(std::uint64_t index, std::uint64_t attempt, std::uint64_t question) {
    using CityGrammar::Detail::Hash;
    using CityGrammar::Detail::StreamId;
    using CityGrammar::Detail::ToUnitDouble;
    return ToUnitDouble(Hash(index, StreamId::Shares, attempt, question));
}

/// Whether `ring` is convex, counter-clockwise, with no three points on a line, and no edge
/// shorter than `shortestM`.
inline bool IsGoodRing(const Ring& ring, double shortestM) {
    for (std::size_t i = 0; i < ring.size(); ++i) {
        const GridPoint& a = ring[i];
        const GridPoint& b = ring[(i + 1) % ring.size()];
        const GridPoint& c = ring[(i + 2) % ring.size()];
        if (CityGrammar::Detail::Orientation(a, b, c) <= 0 ||
            CityGrammar::Detail::DistanceM(a, b) < shortestM) {
            return false;
        }
    }
    return true;
}

/// How far an older street runs outside its piece in a Layout, in metres.
inline constexpr double kOlderLengthM = 30.0;

/// What RandomPiece varies.
struct RandomPieceOptions {
    /// The least and the largest area of a piece, in square metres.
    double mLeastSquareM = 10'000.0;
    double mLargestSquareM = 200'000.0;
    /// The most corners a piece has, from 4 to 8: a triangle and up to four cut-off corners of a
    /// quadrilateral.
    std::size_t mMostCorners = 8;
    /// The share of the pieces with an edge without a street, and of those with at least four
    /// corners and a second one, next to it.
    double mWithoutStreetShare = 1.0 / 6.0;
    double mSecondWithoutStreetShare = 0.0;
    /// The half widths of the streets of the edges, in metres, one picked for each piece.
    std::array<double, 4> mHalfWidthsM = {12.0, 7.5, 10.0, 3.0};
};

/// Random convex piece `index`: by default 1 to 20 ha, 3 to 8 corners, streets of one half width
/// from 3 to 12 m on its edges but, in one piece of six, one, and up to three older streets that
/// end at its edges.
inline StreetPiece RandomPiece(std::uint64_t index, const RandomPieceOptions& options = {}) {
    using CityGrammar::Detail::PickDirection;
    using CityGrammar::Detail::Turn;
    for (std::uint64_t attempt = 0;; ++attempt) {
        const auto roll = [&](std::uint64_t question) {
            return Roll(index, attempt, question);
        };
        const std::size_t corners =
            3 + static_cast<std::size_t>(roll(0) * static_cast<double>(options.mMostCorners - 2));
        const double areaSquareM =
            options.mLeastSquareM + (roll(1) * (options.mLargestSquareM - options.mLeastSquareM));
        const double stretch = 1.0 + (roll(2) * 1.5);
        const Direction along = PickDirection(roll(3), 24);
        // Land between streets: a quadrilateral, a rectangle whose corners lie a little off their
        // places, with up to four of them cut off, or a triangle.
        std::vector<PointM> unit;
        if (corners == 3) {
            unit = {{.mEastM = 0.0, .mNorthM = 0.0},
                    {.mEastM = stretch, .mNorthM = 0.0},
                    {.mEastM = roll(10) * stretch, .mNorthM = 1.0}};
        } else {
            const std::array<PointM, 4> rectangle = {{{.mEastM = 0.0, .mNorthM = 0.0},
                                                      {.mEastM = stretch, .mNorthM = 0.0},
                                                      {.mEastM = stretch, .mNorthM = 1.0},
                                                      {.mEastM = 0.0, .mNorthM = 1.0}}};
            std::array<PointM, 4> quadrilateral = {};
            for (std::size_t i = 0; i < 4; ++i) {
                quadrilateral[i] = {.mEastM = rectangle[i].mEastM + ((roll(10 + i) - 0.5) * 0.3),
                                    .mNorthM = rectangle[i].mNorthM + ((roll(20 + i) - 0.5) * 0.3)};
            }
            const std::size_t first = static_cast<std::size_t>(roll(7) * 4.0);
            for (std::size_t i = 0; i < 4; ++i) {
                const PointM& corner = quadrilateral[i];
                if ((i + 4 - first) % 4 >= corners - 4) {
                    unit.push_back(corner);
                    continue;
                }
                const PointM& before = quadrilateral[(i + 3) % 4];
                const PointM& after = quadrilateral[(i + 1) % 4];
                const double back = 0.1 + (roll(80 + i) * 0.25);
                const double on = 0.1 + (roll(90 + i) * 0.25);
                unit.push_back(
                    {.mEastM = corner.mEastM + ((before.mEastM - corner.mEastM) * back),
                     .mNorthM = corner.mNorthM + ((before.mNorthM - corner.mNorthM) * back)});
                unit.push_back(
                    {.mEastM = corner.mEastM + ((after.mEastM - corner.mEastM) * on),
                     .mNorthM = corner.mNorthM + ((after.mNorthM - corner.mNorthM) * on)});
            }
        }
        double twice = 0.0;
        for (std::size_t i = 0; i < corners; ++i) {
            const PointM& a = unit[i];
            const PointM& b = unit[(i + 1) % corners];
            twice += (a.mEastM * b.mNorthM) - (b.mEastM * a.mNorthM);
        }
        const double scale = std::sqrt(areaSquareM / (twice / 2.0));
        std::vector<PointM> ring;
        for (const PointM& point : unit) {
            const double east = point.mEastM * scale;
            const double north = point.mNorthM * scale;
            ring.push_back({.mEastM = (east * along.mEast) - (north * along.mNorth),
                            .mNorthM = (east * along.mNorth) + (north * along.mEast)});
        }
        StreetPiece piece = PieceOf(ring, 0.0);
        if (!IsGoodRing(piece.mRing, 25.0)) {
            continue;
        }
        // One half width for all edges, so that the streets of two edges meet at a corner
        // without a notch, which StreetLand would leave between streets of different widths.
        const std::int64_t halfWidthGu =
            MetresToGu(options.mHalfWidthsM[static_cast<std::size_t>(roll(30) * 4.0)]);
        for (std::size_t edge = 0; edge < corners; ++edge) {
            piece.mHalfWidthGuOfEachEdge[edge] = halfWidthGu;
        }
        if (roll(4) < options.mWithoutStreetShare) {
            const auto first = static_cast<std::size_t>(roll(5) * static_cast<double>(corners));
            piece.mHalfWidthGuOfEachEdge[first].reset();
            if (corners >= 4 && options.mSecondWithoutStreetShare > 0.0 &&
                roll(8) < options.mSecondWithoutStreetShare) {
                // The next edge, round a corner: the streets of the other edges stay one chain,
                // which the new streets need not join. Not in a triangle, where the one edge left
                // with a street may be too short for any new street to reach.
                piece.mHalfWidthGuOfEachEdge[(first + 1) % corners].reset();
            }
        }
        const std::size_t older = static_cast<std::size_t>(roll(6) * 4.0);
        for (std::size_t i = 0; i < older; ++i) {
            const std::size_t edge =
                static_cast<std::size_t>(roll(40 + i) * static_cast<double>(corners));
            if (!piece.mHalfWidthGuOfEachEdge[edge].has_value()) {
                continue;
            }
            const PointM from = ToMetres(piece.mRing[edge]);
            const PointM to = ToMetres(piece.mRing[(edge + 1) % corners]);
            const double share = 0.25 + (roll(50 + i) * 0.5);
            const PointM at{.mEastM = from.mEastM + ((to.mEastM - from.mEastM) * share),
                            .mNorthM = from.mNorthM + ((to.mNorthM - from.mNorthM) * share)};
            const Direction inwards =
                CityGrammar::Detail::LeftOf(CityGrammar::Detail::DirectionFrom(from, to));
            // Older streets far enough apart that they don't cross outside the piece.
            const bool near = std::ranges::any_of(piece.mOlderStreets, [&](const auto& other) {
                return CityGrammar::Detail::DistanceBetweenM(ToMetres(other.mPoint), at) <
                       2.0 * kOlderLengthM;
            });
            if (near) {
                continue;
            }
            piece.mOlderStreets.push_back({.mPoint = ToGrid(at),
                                           .mArriving = Turn(inwards, (roll(60 + i) - 0.5) * 1.2),
                                           .mWidthM = 8.0 + (roll(70 + i) * 14.0)});
        }
        return piece;
    }
}

/// The paths of the edges of `piece`, each holding the points where new streets end on it and
/// older ones arrive, from its first point to its last.
inline std::vector<Path> EdgePaths(const StreetPiece& piece, const PieceStreets& streets) {
    std::vector<Path> paths;
    const Ring& ring = piece.mRing;
    for (std::size_t edge = 0; edge < ring.size(); ++edge) {
        const GridPoint& from = ring[edge];
        const GridPoint& to = ring[(edge + 1) % ring.size()];
        std::vector<GridPoint> held;
        for (const auto& point : streets.mEdgePoints) {
            if (point.mEdge == edge) {
                held.push_back(point.mPoint);
            }
        }
        for (const OlderStreetEnd& older : piece.mOlderStreets) {
            if (CityGrammar::Detail::PointNearerSegment(older.mPoint, from, to, 2)) {
                held.push_back(older.mPoint);
            }
        }
        std::ranges::sort(held, {}, [&from](const GridPoint& point) {
            return CityGrammar::Detail::SquaredLength(from, point);
        });
        Path path = {from};
        for (const GridPoint& point : held) {
            if (!(point == path.back()) && !(point == to)) {
                path.push_back(point);
            }
        }
        path.push_back(to);
        paths.push_back(path);
    }
    return paths;
}

/// Whether the new streets and the edges of `piece`, holding their points, meet only at points
/// that both hold.
inline bool MeetOnlyAtSharedPoints(const StreetPiece& piece, const PieceStreets& streets) {
    CityGrammar::Detail::StreetNet net;
    for (const Path& path : EdgePaths(piece, streets)) {
        net.AddChecked(CityGrammar::Detail::PlainWay(path, 1, 2, false));
    }
    for (const Street& street : streets.mStreets) {
        net.AddChecked(
            CityGrammar::Detail::PlainWay(street.mCentreLine, street.mHalfWidthGu, 2, false));
    }
    return net.MeetOnlyAtSharedPoints();
}

/// A Layout of one Phase and one District of `kind`, `piece`, with the streets of its edges, the
/// older streets, which run kOlderLengthM outside it, and `streets`, its Blocks added.
inline Layout LayoutOf(const Kind& kind, const StreetPiece& piece, const PieceStreets& streets) {
    Layout layout;
    layout.mPhases.push_back({.mEra = std::string(kind.mEra), .mRank = "big_city"});
    Rings outline = {piece.mRing};
    CityGrammar::Detail::MakeCanonicalArea(outline);
    layout.mDistricts.push_back({.mOutline = outline,
                                 .mEra = std::string(kind.mEra),
                                 .mDistrictKind = std::string(kind.mName),
                                 .mPhase = 0});
    const std::vector<Path> edges = EdgePaths(piece, streets);
    const std::size_t count = edges.size();
    for (std::size_t edge = 0; edge < count; ++edge) {
        const auto& halfWidthGu = piece.mHalfWidthGuOfEachEdge[edge];
        if (!halfWidthGu.has_value()) {
            continue;
        }
        // Next to an edge without a street, the street turns at the corner and runs out of the
        // piece, as the new streets do, so that no wedge of land is left beside its flat end.
        const auto out = [&](std::size_t without, const GridPoint& corner) {
            const Direction outwards = CityGrammar::Detail::Opposite(
                CityGrammar::Detail::LeftOf(CityGrammar::Detail::EdgeDirection(piece, without)));
            return ToGrid(CityGrammar::Detail::Moved(
                ToMetres(corner), outwards, CityGrammar::Detail::GuToMetres(*halfWidthGu) + 1.0));
        };
        Path line = edges[edge];
        const std::size_t before = (edge + count - 1) % count;
        const std::size_t after = (edge + 1) % count;
        if (!piece.mHalfWidthGuOfEachEdge[before].has_value()) {
            line.insert(line.begin(), out(before, line.front()));
        }
        if (!piece.mHalfWidthGuOfEachEdge[after].has_value()) {
            line.push_back(out(after, line.back()));
        }
        layout.mStreets.push_back({.mCentreLine = line, .mHalfWidthGu = *halfWidthGu});
    }
    for (const OlderStreetEnd& older : piece.mOlderStreets) {
        const PointM at = ToMetres(older.mPoint);
        const PointM from = CityGrammar::Detail::Moved(at, older.mArriving, -kOlderLengthM);
        layout.mStreets.push_back({.mCentreLine = {ToGrid(from), older.mPoint},
                                   .mHalfWidthGu = MetresToGu(older.mWidthM / 2.0)});
    }
    for (const Street& street : streets.mStreets) {
        layout.mStreets.push_back(street);
    }
    layout.mCentre = piece.mRing.front();
    CityGrammar::Detail::AddBlocks(layout, 0);
    return layout;
}

} // namespace StreetPieces
