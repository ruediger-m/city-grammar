#pragma once

#include "Blocks/Blocks.hpp"
#include "Geometry/Clipper.hpp"
#include "Geometry/Grid.hpp"
#include "Geometry/Polygon.hpp"
#include "Geometry/Predicates.hpp"
#include "Geometry/Rings.hpp"
#include "Growth/ConvexPieces.hpp"
#include "Growth/Directions.hpp"
#include "Growth/FillLand.hpp"
#include "Growth/PieceStreets.hpp"
#include "Growth/StreetNet.hpp"
#include "Layout/Layout.hpp"
#include "unit/Growth/StreetPieces.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <vector>

// What the tests of FillLand share: lands made by hand and at random, the District Kinds of the
// shipped Rule Files as they fill land, and a Layout of a land with its streets, so that StreetNet,
// AddBlocks and CheckLayout can look at them.
namespace NewLands {

using CityGrammar::Detail::Direction;
using CityGrammar::Detail::FilledLand;
using CityGrammar::Detail::GridPoint;
using CityGrammar::Detail::LandEdge;
using CityGrammar::Detail::LandKind;
using CityGrammar::Detail::Layout;
using CityGrammar::Detail::MetresToGu;
using CityGrammar::Detail::NewLand;
using CityGrammar::Detail::OlderStreetEnd;
using CityGrammar::Detail::Path;
using CityGrammar::Detail::PointM;
using CityGrammar::Detail::Ring;
using CityGrammar::Detail::Rings;
using CityGrammar::Detail::Street;
using CityGrammar::Detail::ToGrid;
using CityGrammar::Detail::ToMetres;

/// Half the width of the Main Streets and of the border street of the random lands, in metres.
inline constexpr double kMainHalfWidthM = 10.0;
inline constexpr double kBorderHalfWidthM = 8.0;

/// How far the streets round a land run on beyond it in a Layout, in metres, and how far an older
/// street runs outside it.
inline constexpr double kBeyondM = 30.0;

/// `kind` as it fills land, with `share` of it.
inline LandKind LandKindOf(const StreetPieces::Kind& kind, double share) {
    if (kind.mIsGrid) {
        return {.mTechnique = StreetPieces::GridValuesOf(kind), .mShare = share};
    }
    return {.mTechnique = StreetPieces::CutValuesOf(kind), .mShare = share};
}

/// Land of `ring` in metres, every edge the centre line of a street of half width `halfWidthM`.
inline NewLand LandOf(std::span<const PointM> ring, double halfWidthM) {
    NewLand land;
    for (const PointM& point : ring) {
        land.mRing.push_back(ToGrid(point));
        land.mEdges.push_back({.mHalfWidthGu = MetresToGu(halfWidthM)});
    }
    return land;
}

/// The area of `ring` in square metres.
inline double SquareMOf(const Ring& ring) {
    return CityGrammar::Detail::TwiceAreaToSquareMetres(CityGrammar::Detail::TwiceSignedArea(ring));
}

/// The area of `rings` in square metres.
inline double SquareMOf(const Rings& rings) {
    return CityGrammar::Detail::TwiceAreaToSquareMetres(
        CityGrammar::Detail::TwiceSignedArea(std::span<const Ring>(rings)));
}

/// What a random land is made of, so that a test can say what it looked at.
struct RandomLand {
    NewLand mLand = {};
    GridPoint mCentre = {};
    double mSquareM = 0.0;
};

/// Random land `index`, of 2 to 60 ha: between two bent Main Streets that lead out from the
/// Centre at the origin, 20 to 120 degrees apart, so that the land is about as deep as it is wide,
/// with a bent border street on the inside, 150 to 400 m from the Centre, an outer edge without a
/// street, bent too, and none to six older streets that arrive at the border street. A bend is
/// slight, under kSlightCornerM, or up to 12 m.
inline RandomLand MakeRandomLand(std::uint64_t index) {
    using CityGrammar::Detail::Normalised;
    using CityGrammar::Detail::PickDirection;
    using CityGrammar::Detail::Rotate;
    for (std::uint64_t attempt = 0;; ++attempt) {
        const auto roll = [&](std::uint64_t question) {
            return StreetPieces::Roll(index + 1'000'000, attempt, question);
        };
        const double wantedSquareM = 20'000.0 + (roll(0) * 580'000.0);
        const double innerM = 150.0 + (roll(3) * 250.0);
        // As deep as it is wide along the border, give or take a factor of two: the angle between
        // the Main Streets follows, from 20 to 120 degrees.
        const double depthPerWidth = 0.5 + (roll(2) * 1.5);
        const double angle =
            std::clamp(std::sqrt(wantedSquareM / depthPerWidth) / innerM, 0.35, 2.05);
        // PickDirection turns by about 120 degrees over the 8 steps.
        const double turn = angle * 180.0 / (3.14159265358979 * 120.0);
        const Direction first = PickDirection(roll(1), 24);
        const Direction second = Rotate(first, PickDirection(turn, 8));
        // A point `atM` from the Centre between the two Main Streets, `share` of the way from the
        // first to the second, moved `offM` outwards.
        const auto between = [&](double share, double atM) {
            const Direction way =
                Normalised(first.mEast + ((second.mEast - first.mEast) * share),
                           first.mNorth + ((second.mNorth - first.mNorth) * share));
            return CityGrammar::Detail::Moved({}, way, atM);
        };
        // How far a bend lies off the straight line, `spacingM` from the next: half of them slight,
        // the others up to `share` of the spacing, which is a turn of up to about 9 degrees for a
        // street.
        const auto bend = [&](std::uint64_t question, double spacingM, double share) {
            const double size = roll(question);
            const double side = roll(question + 1) < 0.5 ? -1.0 : 1.0;
            return side * (size < 0.5 ? size * 2.0 * 1.5 : (size - 0.5) * 2.0 * spacingM * share);
        };
        // How many bends a line of `lengthM` gets, at least 90 m apart.
        const auto bendsOf = [&](std::uint64_t question, double lengthM) {
            return 1 + static_cast<std::size_t>(roll(question) * std::min(4.0, lengthM / 90.0));
        };
        constexpr double kStreetBend = 0.08;
        constexpr double kOuterBend = 0.16;
        // The outer distance that gives about the wanted area, from that of a first try.
        double outerM = innerM + 300.0;
        std::vector<PointM> ring;
        std::vector<LandEdge> edges;
        for (int pass = 0; pass < 4; ++pass) {
            ring.clear();
            edges.clear();
            const std::size_t mainBends = bendsOf(10, outerM - innerM);
            const double mainSpacingM = (outerM - innerM) / static_cast<double>(mainBends + 1);
            const auto mainStreet = [&](const Direction& way, std::uint64_t question,
                                        bool outwards) {
                std::vector<PointM> points;
                const Direction across = CityGrammar::Detail::LeftOf(way);
                for (std::size_t k = 0; k <= mainBends + 1; ++k) {
                    const double share =
                        static_cast<double>(k) / static_cast<double>(mainBends + 1);
                    const double off = (k == 0 || k == mainBends + 1)
                                           ? 0.0
                                           : bend(question + (2 * k), mainSpacingM, kStreetBend);
                    const PointM onLine =
                        CityGrammar::Detail::Moved({}, way, innerM + ((outerM - innerM) * share));
                    points.push_back(CityGrammar::Detail::Moved(onLine, across, off));
                }
                if (!outwards) {
                    std::ranges::reverse(points);
                }
                return points;
            };
            const std::vector<PointM> firstMain = mainStreet(first, 20, true);
            const std::vector<PointM> secondMain = mainStreet(second, 40, false);
            const LandEdge main{.mHalfWidthGu = MetresToGu(kMainHalfWidthM), .mIsMainStreet = true};
            const LandEdge border{.mHalfWidthGu = MetresToGu(kBorderHalfWidthM), .mIsBorder = true};
            for (std::size_t k = 0; k + 1 < firstMain.size(); ++k) {
                ring.push_back(firstMain[k]);
                edges.push_back(main);
            }
            const std::size_t outerBends = bendsOf(11, outerM * angle);
            const double outerSpacingM = outerM * angle / static_cast<double>(outerBends + 1);
            ring.push_back(firstMain.back());
            edges.push_back({});
            for (std::size_t k = 1; k <= outerBends; ++k) {
                const double share = static_cast<double>(k) / static_cast<double>(outerBends + 1);
                ring.push_back(
                    between(share, outerM + bend(60 + (2 * k), outerSpacingM, kOuterBend)));
                edges.push_back({});
            }
            for (std::size_t k = 0; k + 1 < secondMain.size(); ++k) {
                ring.push_back(secondMain[k]);
                edges.push_back(main);
            }
            const std::size_t borderBends = bendsOf(12, innerM * angle);
            const double borderSpacingM = innerM * angle / static_cast<double>(borderBends + 1);
            ring.push_back(secondMain.back());
            edges.push_back(border);
            for (std::size_t k = borderBends; k >= 1; --k) {
                const double share = static_cast<double>(k) / static_cast<double>(borderBends + 1);
                ring.push_back(
                    between(share, innerM + bend(80 + (2 * k), borderSpacingM, kStreetBend)));
                edges.push_back(border);
            }
            double twiceSquareM = 0.0;
            for (std::size_t k = 0; k < ring.size(); ++k) {
                const PointM& a = ring[k];
                const PointM& b = ring[(k + 1) % ring.size()];
                twiceSquareM += (a.mEastM * b.mNorthM) - (b.mEastM * a.mNorthM);
            }
            const double squareM = twiceSquareM / 2.0;
            const double outerSquared =
                (innerM * innerM) +
                (((outerM * outerM) - (innerM * innerM)) * wantedSquareM / squareM);
            outerM = std::sqrt(outerSquared);
        }
        RandomLand made;
        for (std::size_t k = 0; k < ring.size(); ++k) {
            made.mLand.mRing.push_back(ToGrid(ring[k]));
            made.mLand.mEdges.push_back(edges[k]);
        }
        const Ring& onGrid = made.mLand.mRing;
        bool good = !CityGrammar::Detail::FindDefect(onGrid).has_value() &&
                    CityGrammar::Detail::TwiceSignedArea(onGrid) > 0;
        for (std::size_t k = 0; k < onGrid.size() && good; ++k) {
            good =
                CityGrammar::Detail::DistanceM(onGrid[k], onGrid[(k + 1) % onGrid.size()]) > 20.0;
        }
        if (!good) {
            continue;
        }
        made.mSquareM = SquareMOf(onGrid);
        if (made.mSquareM < 20'000.0 || made.mSquareM > 600'000.0) {
            continue;
        }
        // Older streets from the older District, at the border street.
        const std::size_t older = static_cast<std::size_t>(roll(13) * 7.0);
        for (std::size_t i = 0; i < older; ++i) {
            std::vector<std::size_t> borderEdges;
            for (std::size_t k = 0; k < onGrid.size(); ++k) {
                if (made.mLand.mEdges[k].mIsBorder) {
                    borderEdges.push_back(k);
                }
            }
            const std::size_t edge = borderEdges[static_cast<std::size_t>(
                roll(100 + i) * static_cast<double>(borderEdges.size()))];
            const PointM from = ToMetres(onGrid[edge]);
            const PointM to = ToMetres(onGrid[(edge + 1) % onGrid.size()]);
            const double share = 0.2 + (roll(110 + i) * 0.6);
            const PointM at{.mEastM = from.mEastM + ((to.mEastM - from.mEastM) * share),
                            .mNorthM = from.mNorthM + ((to.mNorthM - from.mNorthM) * share)};
            const bool near =
                std::ranges::any_of(made.mLand.mOlderStreets, [&](const OlderStreetEnd& other) {
                    return CityGrammar::Detail::DistanceBetweenM(ToMetres(other.mPoint), at) <
                           2.0 * kBeyondM;
                });
            if (near) {
                continue;
            }
            const Direction inwards =
                CityGrammar::Detail::LeftOf(CityGrammar::Detail::DirectionFrom(from, to));
            made.mLand.mOlderStreets.push_back(
                {.mPoint = ToGrid(at),
                 .mArriving = CityGrammar::Detail::Turn(inwards, (roll(120 + i) - 0.5) * 1.0),
                 .mWidthM = 10.0 + (roll(130 + i) * 8.0)});
        }
        return made;
    }
}

/// The paths of the streets round `land`: each run of edges with the same street one path, which
/// holds the points where new streets end on it and where older ones arrive. A street turns out of
/// the land at a corner where the next edge has none, as the new streets do.
struct RoundStreet {
    Path mLine = {};
    std::int64_t mHalfWidthGu = 0;
    bool mIsMainStreet = false;
};

inline std::vector<RoundStreet> StreetsRound(const NewLand& land, const FilledLand& filled) {
    using CityGrammar::Detail::DirectionFrom;
    using CityGrammar::Detail::Moved;
    const Ring& ring = land.mRing;
    const std::size_t count = ring.size();
    const auto same = [](const LandEdge& a, const LandEdge& b) {
        return a.mHalfWidthGu == b.mHalfWidthGu && a.mIsMainStreet == b.mIsMainStreet &&
               a.mIsBorder == b.mIsBorder;
    };
    // The first edge of a run.
    std::size_t start = 0;
    for (std::size_t edge = 0; edge < count; ++edge) {
        if (!same(land.mEdges[edge], land.mEdges[(edge + count - 1) % count])) {
            start = edge;
            break;
        }
    }
    std::vector<RoundStreet> streets;
    std::size_t done = 0;
    while (done < count) {
        const std::size_t first = (start + done) % count;
        std::size_t length = 1;
        // A street all round would meet itself: its last edge is a street of its own.
        while (done + length < count && length + 1 < count &&
               same(land.mEdges[(first + length) % count], land.mEdges[first])) {
            ++length;
        }
        done += length;
        const LandEdge& edge = land.mEdges[first];
        if (!edge.mHalfWidthGu.has_value()) {
            continue;
        }
        Path line;
        for (std::size_t k = 0; k < length; ++k) {
            const std::size_t at = (first + k) % count;
            const GridPoint& from = ring[at];
            const GridPoint& to = ring[(at + 1) % count];
            line.push_back(from);
            std::vector<GridPoint> held;
            for (const auto& point : filled.mEdgePoints) {
                if (point.mEdge == at) {
                    held.push_back(point.mPoint);
                }
            }
            for (const OlderStreetEnd& older : land.mOlderStreets) {
                if (CityGrammar::Detail::PointNearerSegment(older.mPoint, from, to, 2)) {
                    held.push_back(older.mPoint);
                }
            }
            std::ranges::sort(held, {}, [&from](const GridPoint& point) {
                return CityGrammar::Detail::SquaredLength(from, point);
            });
            for (const GridPoint& point : held) {
                if (!(point == line.back()) && !(point == to)) {
                    line.push_back(point);
                }
            }
        }
        line.push_back(ring[(first + length) % count]);
        const double halfWidthM = CityGrammar::Detail::GuToMetres(*edge.mHalfWidthGu);
        // Next to an edge without a street, it turns at the corner and runs out of the land, as
        // the new streets do, so that no wedge of land is left beside its flat end.
        const auto out = [&](std::size_t next, const GridPoint& corner) {
            const PointM a = ToMetres(ring[next]);
            const PointM b = ToMetres(ring[(next + 1) % count]);
            const Direction outwards =
                CityGrammar::Detail::Opposite(CityGrammar::Detail::LeftOf(DirectionFrom(a, b)));
            return ToGrid(Moved(ToMetres(corner), outwards, halfWidthM + 1.0));
        };
        const std::size_t before = (first + count - 1) % count;
        const std::size_t after = (first + length) % count;
        if (!land.mEdges[before].mHalfWidthGu.has_value()) {
            line.insert(line.begin(), out(before, line.front()));
        }
        if (!land.mEdges[after].mHalfWidthGu.has_value()) {
            line.push_back(out(after, line.back()));
        }
        streets.push_back({.mLine = line,
                           .mHalfWidthGu = *edge.mHalfWidthGu,
                           .mIsMainStreet = edge.mIsMainStreet});
    }
    return streets;
}

/// Whether the new streets, the streets round `land` and the older streets meet only at points
/// that both hold.
inline bool MeetOnlyAtSharedPoints(const NewLand& land, const FilledLand& filled) {
    CityGrammar::Detail::StreetNet net;
    for (const RoundStreet& street : StreetsRound(land, filled)) {
        net.AddChecked(CityGrammar::Detail::PlainWay(street.mLine, street.mHalfWidthGu, 2, false));
    }
    for (const OlderStreetEnd& older : land.mOlderStreets) {
        const PointM from =
            CityGrammar::Detail::Moved(ToMetres(older.mPoint), older.mArriving, -kBeyondM);
        net.AddChecked(CityGrammar::Detail::PlainWay({ToGrid(from), older.mPoint},
                                                     MetresToGu(older.mWidthM / 2.0), 2, false));
    }
    for (const Street& street : filled.mStreets) {
        net.AddChecked(
            CityGrammar::Detail::PlainWay(street.mCentreLine, street.mHalfWidthGu, 2, false));
    }
    return net.MeetOnlyAtSharedPoints();
}

/// A Layout of one Phase of `era` with the streets round `land`, the older streets and the new
/// streets of `filled`, and with `districts`, each an area and its District Kind, their Blocks
/// added.
struct DistrictOf {
    Rings mOutline = {};
    std::string mKind = {};
};

inline Layout LayoutOf(std::string_view era, const NewLand& land, const FilledLand& filled,
                       const std::vector<DistrictOf>& districts) {
    Layout layout;
    layout.mPhases.push_back({.mEra = std::string(era), .mRank = "big_city"});
    for (const DistrictOf& district : districts) {
        layout.mDistricts.push_back({.mOutline = district.mOutline,
                                     .mEra = std::string(era),
                                     .mDistrictKind = district.mKind,
                                     .mPhase = 0});
    }
    for (const RoundStreet& street : StreetsRound(land, filled)) {
        layout.mStreets.push_back({.mCentreLine = street.mLine,
                                   .mHalfWidthGu = street.mHalfWidthGu,
                                   .mIsMainStreet = street.mIsMainStreet});
    }
    for (const OlderStreetEnd& older : land.mOlderStreets) {
        const PointM from =
            CityGrammar::Detail::Moved(ToMetres(older.mPoint), older.mArriving, -kBeyondM);
        layout.mStreets.push_back({.mCentreLine = {ToGrid(from), older.mPoint},
                                   .mHalfWidthGu = MetresToGu(older.mWidthM / 2.0)});
    }
    for (const Street& street : filled.mStreets) {
        layout.mStreets.push_back(street);
    }
    layout.mCentre = {};
    for (std::uint32_t district = 0; district < layout.mDistricts.size(); ++district) {
        CityGrammar::Detail::AddBlocks(layout, district);
    }
    return layout;
}

/// The land as one District of `kind`.
inline std::vector<DistrictOf> WholeLand(const NewLand& land, std::string_view kind) {
    Rings outline = {land.mRing};
    CityGrammar::Detail::MakeCanonicalArea(outline);
    return {{.mOutline = outline, .mKind = std::string(kind)}};
}

} // namespace NewLands
