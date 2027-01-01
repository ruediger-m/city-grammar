#pragma once

#include "Basics/Hash.hpp"
#include "Geometry/Clipper.hpp"
#include "Geometry/Grid.hpp"
#include "Geometry/Polygon.hpp"
#include "Geometry/Rings.hpp"
#include "Growth/Directions.hpp"
#include "Growth/Growth.hpp"
#include "Growth/MainStreets.hpp"
#include "Growth/PhaseOutline.hpp"
#include "Growth/Phases.hpp"
#include "Growth/StreetNet.hpp"
#include "Layout/Layout.hpp"
#include "Rules/RuleFile.hpp"
#include "unit/Rules/RuleFileChecks.hpp"

#include <CityGrammar/Result.hpp>
#include <CityGrammar/SettlementSettings.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <format>
#include <numbers>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

// What the tests of a later Phase share: an old edge made by hand, a circle of 100 m with Main
// Streets and lanes, first Phases grown from the Pre-industrial Rule File, a later Phase added to a
// Layout, and the checks of the Main Streets and the outline.
namespace LaterPhases {

using CityGrammar::Detail::BooleanAreas;
using CityGrammar::Detail::BooleanOperation;
using CityGrammar::Detail::Direction;
using CityGrammar::Detail::DirectionRoundCircle;
using CityGrammar::Detail::District;
using CityGrammar::Detail::GridPoint;
using CityGrammar::Detail::LaterMainStreet;
using CityGrammar::Detail::LaterMainStreets;
using CityGrammar::Detail::Layout;
using CityGrammar::Detail::MainStreetStart;
using CityGrammar::Detail::MetresToGu;
using CityGrammar::Detail::Moved;
using CityGrammar::Detail::Path;
using CityGrammar::Detail::PhaseOutline;
using CityGrammar::Detail::PointM;
using CityGrammar::Detail::Ring;
using CityGrammar::Detail::Rings;
using CityGrammar::Detail::Street;
using CityGrammar::Detail::ToGrid;
using CityGrammar::Detail::ToMetres;

/// The radius of the old edge made by hand, in metres.
inline constexpr double kRadiusM = 100.0;

/// A Layout whose old edge is a circle of kRadiusM round the Centre at the origin, with 24
/// points, one every 15 degrees, those at `notches` steps only `notchM` from the Centre. It has a
/// Main Street from the Centre at each of `mainSteps`, a road through the fields from the edge on
/// to 300 m, and a lane at each of `laneSteps` that ends at the edge.
inline Layout CircleLayout(std::span<const std::size_t> mainSteps,
                           std::span<const std::size_t> laneSteps,
                           std::span<const std::size_t> notches = {}, double notchM = 40.0) {
    Layout layout;
    layout.mPhases.push_back({.mEra = "Pre-industrial", .mRank = "village"});
    Ring ring;
    for (std::size_t step = 0; step < CityGrammar::Detail::kDirectionsRoundCircle; ++step) {
        const bool notched = std::ranges::find(notches, step) != notches.end();
        ring.push_back(ToGrid(Moved({}, DirectionRoundCircle(step), notched ? notchM : kRadiusM)));
    }
    layout.mDistricts.push_back(
        {.mOutline = {ring}, .mEra = "Pre-industrial", .mDistrictKind = "village", .mPhase = 0});
    for (const std::size_t step : mainSteps) {
        const Direction way = DirectionRoundCircle(step);
        layout.mStreets.push_back({.mCentreLine = {GridPoint{}, ToGrid(Moved({}, way, 160.0)),
                                                   ToGrid(Moved({}, way, 300.0))},
                                   .mHalfWidthGu = MetresToGu(6.0),
                                   .mIsMainStreet = true});
    }
    for (const std::size_t step : laneSteps) {
        const Direction way = DirectionRoundCircle(step);
        layout.mStreets.push_back(
            {.mCentreLine = {ToGrid(Moved({}, way, 50.0)), ToGrid(Moved({}, way, kRadiusM))},
             .mHalfWidthGu = MetresToGu(3.0),
             .mIsMainStreet = false});
    }
    return layout;
}

/// The area of the old place of `layout`, in square metres.
inline double OldSquareMOf(const Layout& layout) {
    return CityGrammar::Detail::TwiceAreaToSquareMetres(
        CityGrammar::Detail::TwiceSignedArea(CityGrammar::Detail::OldEdgeOf(layout)));
}

/// About how far from the Centre a Phase reaches that adds `squareM` to `layout`, in metres.
inline double ReachOfM(const Layout& layout, double squareM) {
    return std::sqrt((squareM + OldSquareMOf(layout)) / std::numbers::pi);
}

/// How often PointAtReach halves the segment where the way reaches.
inline constexpr int kReachHalvings = 60;

/// The point of `way` where it first lies `reachM` from `centre`, or its first point when that
/// lies further out, as the Main Streets measure their gaps. It halves the segment instead of
/// solving for it as the library does, so that it checks the library.
inline PointM PointAtReach(const Path& way, const PointM& centre, double reachM) {
    using CityGrammar::Detail::DistanceBetweenM;
    PointM previous = ToMetres(way.front());
    if (DistanceBetweenM(previous, centre) >= reachM) {
        return previous;
    }
    for (std::size_t i = 1; i < way.size(); ++i) {
        const PointM next = ToMetres(way[i]);
        if (DistanceBetweenM(next, centre) >= reachM) {
            double low = 0.0;
            double high = 1.0;
            for (int step = 0; step < kReachHalvings; ++step) {
                const double middle = (low + high) / 2.0;
                (DistanceBetweenM(CityGrammar::Detail::Between(previous, next, middle), centre) <
                         reachM
                     ? low
                     : high) = middle;
            }
            return CityGrammar::Detail::Between(previous, next, high);
        }
        previous = next;
    }
    return previous;
}

/// What is wrong with the gaps between the Main Streets of `planned`: empty when no gap is wider
/// than allowed, or when kMostAddedMainStreets were added.
inline std::string GapMistake(const LaterMainStreets& planned) {
    using CityGrammar::Detail::TurnCounterClockwise;
    if (planned.mAdded >= CityGrammar::Detail::kMostAddedMainStreets) {
        return {};
    }
    const std::size_t count = planned.mStreets.size();
    if (count < 2) {
        return std::format("{} Main Streets", count);
    }
    const PointM centre = ToMetres(planned.mCentre);
    const double widest = TurnCounterClockwise({}, CityGrammar::Detail::kWidestGap);
    for (std::size_t i = 0; i < count; ++i) {
        const LaterMainStreet& a = planned.mStreets[i];
        const LaterMainStreet& b = planned.mStreets[(i + 1) % count];
        const double turn = TurnCounterClockwise(a.mAtReach, b.mAtReach);
        const double apartM =
            CityGrammar::Detail::DistanceBetweenM(PointAtReach(a.mWay, centre, planned.mReachM),
                                                  PointAtReach(b.mWay, centre, planned.mReachM));
        if (turn > widest || apartM > CityGrammar::Detail::kWidestGapM) {
            return std::format("the gap after Main Street {} is too wide: turn {:.3f}, {:.0f} m", i,
                               turn, apartM);
        }
    }
    return {};
}

/// Whether the ways of `planned` meet other than at points both hold.
inline bool WaysCross(const LaterMainStreets& planned) {
    const std::vector<LaterMainStreet>& streets = planned.mStreets;
    for (std::size_t i = 0; i < streets.size(); ++i) {
        for (std::size_t j = i + 1; j < streets.size(); ++j) {
            for (std::size_t a = 0; a + 1 < streets[i].mWay.size(); ++a) {
                for (std::size_t b = 0; b + 1 < streets[j].mWay.size(); ++b) {
                    if (!CityGrammar::Detail::MeetWell(streets[i].mWay[a], streets[i].mWay[a + 1],
                                                       streets[j].mWay[b],
                                                       streets[j].mWay[b + 1])) {
                        return true;
                    }
                }
            }
        }
    }
    return false;
}

/// The older street that Main Street `later` goes on from, up to where it leaves the old edge, so
/// that the road through the fields it takes over is set aside.
inline Path OlderPartOf(const Layout& layout, const LaterMainStreet& later) {
    const Path& line = layout.mStreets[*later.mOlder].mCentreLine;
    if (later.mStart == MainStreetStart::Lane) {
        return line;
    }
    const GridPoint& start = later.mWay.front();
    Path part;
    if (line.back() == start) {
        return line;
    }
    // Up to the last point inside the old edge, then where it leaves.
    for (const GridPoint& point : line) {
        part.push_back(point);
        if (std::ranges::find(later.mWay, point) != later.mWay.end()) {
            part.pop_back();
            break;
        }
    }
    const Ring edge = CityGrammar::Detail::OldEdgeOf(layout);
    while (part.size() > 1 && CityGrammar::Detail::Locate(edge, part.back()) ==
                                  CityGrammar::Detail::RingSide::Outside) {
        part.pop_back();
    }
    if (part.back() != start) {
        part.push_back(start);
    }
    return part;
}

/// What is wrong with the outline `outline` of the Main Streets `planned` of `layout` that asked
/// for `askedSquareM`, by the checks of the ticket; empty when nothing is.
inline std::vector<std::string> OutlineMistakes(const Layout& layout,
                                                const LaterMainStreets& planned,
                                                const PhaseOutline& outline, double askedSquareM,
                                                const CityGrammar::Detail::OutlineValues& values) {
    using CityGrammar::Detail::TwiceAreaToSquareMetres;
    using CityGrammar::Detail::TwiceSignedArea;
    std::vector<std::string> mistakes;
    // The land asked for, to 2 %.
    if (std::abs((outline.mLandSquareM / askedSquareM) - 1.0) > 0.02) {
        mistakes.push_back(
            std::format("{:.0f} m² of land for {:.0f} asked", outline.mLandSquareM, askedSquareM));
    }
    // The depths.
    if (outline.mIsFullRing && outline.mDepthM < values.mLeastDepthM) {
        mistakes.push_back(std::format("a full ring only {:.0f} m deep", outline.mDepthM));
    }
    if (!outline.mIsFullRing && outline.mDepthM > values.mLargestDepthM) {
        mistakes.push_back(
            std::format("{} sides {:.0f} m deep", outline.mSides.size(), outline.mDepthM));
    }
    // A Phase of whole sides that isn't a full ring, one side or several, is at least as deep as
    // kWholeSideDepth of the least depth (#302).
    if (!outline.mIsFullRing && !outline.mPart.has_value() &&
        outline.mDepthM < CityGrammar::Detail::kWholeSideDepth * values.mLeastDepthM) {
        mistakes.push_back(outline.mSides.size() == 1
                               ? std::format("a whole side only {:.0f} m deep", outline.mDepthM)
                               : std::format("{} whole sides only {:.0f} m deep",
                                             outline.mSides.size(), outline.mDepthM));
    }
    // A part of a side, since it may be less deep than kPartDepth of the least depth where that
    // alone gives the land (#302), is no less deep than a whole side may be.
    if (outline.mPart.has_value() &&
        outline.mDepthM < CityGrammar::Detail::kWholeSideDepth * values.mLeastDepthM) {
        mistakes.push_back(std::format("a part of a side only {:.0f} m deep", outline.mDepthM));
    }
    // One connected area that touches the old one and overlaps it by at most 1 m².
    const std::array<Ring, 1> old = {planned.mOldEdge};
    if (outline.mOutline.size() != 1) {
        mistakes.push_back(std::format("the outline has {} pieces", outline.mOutline.size()));
    } else {
        const Rings& area = outline.mOutline.front();
        const auto overlap =
            CityGrammar::Detail::Boolean(BooleanOperation::Intersection, area, old);
        const double overlapSquareM =
            overlap.has_value()
                ? TwiceAreaToSquareMetres(TwiceSignedArea(std::span<const Ring>(*overlap)))
                : 1e9;
        if (overlapSquareM > 1.0) {
            mistakes.push_back(
                std::format("the outline overlaps the old one by {:.1f} m²", overlapSquareM));
        }
        const auto grown =
            CityGrammar::Detail::OffsetRings(area, 2, CityGrammar::Detail::OffsetJoin::Mitre);
        const auto joined =
            grown.has_value() ? BooleanAreas(BooleanOperation::Union, *grown, old) : std::nullopt;
        if (!joined.has_value() || joined->size() != 1) {
            mistakes.push_back("the outline doesn't touch the old one");
        }
    }
    // The centre lines, with the older ones they go on from, meet only at points both hold.
    CityGrammar::Detail::StreetNet net;
    for (const Street& street : outline.mStreets) {
        net.AddChecked(
            CityGrammar::Detail::PlainWay(street.mCentreLine, street.mHalfWidthGu, 2, false));
    }
    for (std::size_t i = 0; i < planned.mStreets.size(); ++i) {
        const LaterMainStreet& later = planned.mStreets[i];
        if (later.mOlder.has_value() && outline.mStreetOf[i].has_value()) {
            const Path older = OlderPartOf(layout, later);
            if (older.size() >= 2) {
                net.AddChecked(CityGrammar::Detail::PlainWay(
                    older, layout.mStreets[*later.mOlder].mHalfWidthGu, 2, false));
            }
        }
    }
    if (!net.MeetOnlyAtSharedPoints()) {
        std::string which;
        const auto& ways = net.Ways();
        for (std::size_t i = 0; i < ways.size() && which.empty(); ++i) {
            for (std::size_t j = i; j < ways.size() && which.empty(); ++j) {
                const Path& a = ways[i].mLine;
                const Path& b = ways[j].mLine;
                for (std::size_t p = 0; p + 1 < a.size() && which.empty(); ++p) {
                    for (std::size_t q = (i == j ? p + 2 : 0); q + 1 < b.size(); ++q) {
                        if (!CityGrammar::Detail::MeetWell(a[p], a[p + 1], b[q], b[q + 1])) {
                            const PointM at = ToMetres(a[p]);
                            which = std::format(": lines {} and {} of {} at ({:.1f},{:.1f})", i, j,
                                                outline.mStreets.size(), at.mEastM, at.mNorthM);
                            break;
                        }
                    }
                }
            }
        }
        mistakes.push_back("the centre lines meet other than at shared points" + which);
    }
    // No gap wider than allowed.
    if (const std::string gap = GapMistake(planned); !gap.empty()) {
        mistakes.push_back(gap);
    }
    // Every ring simple, and its edges where its streets run.
    const auto runsAlong = [&](const GridPoint& a, const GridPoint& b, bool isMain) {
        return std::ranges::any_of(outline.mStreets, [&](const Street& street) {
            if (street.mIsMainStreet != isMain) {
                return false;
            }
            const Path& line = street.mCentreLine;
            for (std::size_t i = 0; i + 1 < line.size(); ++i) {
                if ((line[i] == a && line[i + 1] == b) || (line[i] == b && line[i + 1] == a)) {
                    return true;
                }
            }
            return false;
        });
    };
    for (const CityGrammar::Detail::SideLand& land : outline.mLands) {
        const Ring& ring = land.mLand.mRing;
        if (ring.size() < 3 || CityGrammar::Detail::FindDefect(ring).has_value() ||
            !(TwiceSignedArea(ring) > CityGrammar::Detail::Int128{0})) {
            const auto defect = CityGrammar::Detail::FindDefect(ring);
            std::string where;
            if (defect.has_value()) {
                const auto kindOf = [&](std::size_t e) {
                    const auto& edge = land.mLand.mEdges[e % ring.size()];
                    return edge.mIsMainStreet ? 'M' : edge.mIsBorder ? 'B' : 'N';
                };
                const PointM a = ToMetres(ring[defect->mFirst]);
                const PointM b = ToMetres(ring[defect->mSecond % ring.size()]);
                where =
                    std::format(" kind {} edges {}{} {}{} of {} at ({:.1f},{:.1f}) ({:.1f},{:.1f})",
                                static_cast<int>(defect->mKind), defect->mFirst,
                                kindOf(defect->mFirst), defect->mSecond, kindOf(defect->mSecond),
                                ring.size(), a.mEastM, a.mNorthM, b.mEastM, b.mNorthM);
            }
            mistakes.push_back(
                std::format("the ring of side {} isn't simple{}", land.mSide, where));
            continue;
        }
        if (land.mLand.mEdges.size() != ring.size()) {
            mistakes.push_back(std::format("side {} has {} edges for {} points", land.mSide,
                                           land.mLand.mEdges.size(), ring.size()));
            continue;
        }
        for (std::size_t i = 0; i < ring.size(); ++i) {
            const CityGrammar::Detail::LandEdge& edge = land.mLand.mEdges[i];
            if (!edge.mHalfWidthGu.has_value()) {
                continue;
            }
            if (!runsAlong(ring[i], ring[(i + 1) % ring.size()], edge.mIsMainStreet)) {
                mistakes.push_back(std::format("edge {} of side {} lies where no street of it runs",
                                               i, land.mSide));
                break;
            }
        }
    }
    return mistakes;
}

/// `layout` with the later Phase `outline` added: a Phase of the Gründerzeit, one District of its
/// outline and its streets.
inline Layout WithPhase(Layout layout, const PhaseOutline& outline) {
    layout.mPhases.push_back({.mEra = "Gründerzeit", .mRank = "small_town"});
    if (!outline.mOutline.empty()) {
        layout.mDistricts.push_back(
            {.mOutline = outline.mOutline.front(),
             .mEra = "Gründerzeit",
             .mDistrictKind = "tenements",
             .mPhase = static_cast<std::uint32_t>(layout.mPhases.size() - 1)});
    }
    layout.mStreets.insert(layout.mStreets.end(), outline.mStreets.begin(), outline.mStreets.end());
    return layout;
}

/// One of the first Phases grown from the Pre-industrial Rule File.
struct FirstPhase {
    /// The name of the case in the tests' messages.
    std::string_view mName;
    /// The name of its District Kind in the Rule File.
    std::string_view mKind;
    /// How many Main Buildings it has.
    std::int64_t mMainBuildings = 0;
    /// The Rank of the Settlement.
    CityGrammar::Rank mRank = CityGrammar::Rank::Village;
};

/// The first Phases that the ticket names: a village of 150, a grown town and a planned town of
/// 130.
inline constexpr std::array<FirstPhase, 3> kFirstPhases = {{
    {"village-150", "village", 150, CityGrammar::Rank::Village},
    {"grown-town-130", "grown_town", 130, CityGrammar::Rank::SmallTown},
    {"planned-town-130", "planned_town", 130, CityGrammar::Rank::SmallTown},
}};

/// The built-in Rule File of the Pre-industrial Era, read once; empty when it can't be read.
inline const CityGrammar::Detail::RuleFile& PreIndustrial() {
    static const CityGrammar::Detail::RuleFile file =
        RuleFileChecks::ReadBuiltInOfEra("Pre-industrial")
            .value_or(CityGrammar::Detail::RuleFile{});
    return file;
}

/// The Layout of `first` grown with `seed`, as Make a Settlement grows it; none when Growth fails.
inline std::optional<Layout> Grow(const FirstPhase& first, std::uint64_t seed) {
    const CityGrammar::Detail::RuleFile& file = PreIndustrial();
    const auto found = std::ranges::find(file.mDistrictKinds, first.mKind,
                                         &CityGrammar::Detail::DistrictKind::mName);
    if (found == file.mDistrictKinds.end()) {
        return std::nullopt;
    }
    const CityGrammar::Detail::ResolvedPhase phase{
        .mEra = file.mEra,
        .mRuleFile = 0,
        .mDistrictKind = static_cast<std::size_t>(found - file.mDistrictKinds.begin()),
        .mRank = first.mRank,
        .mMainBuildings = first.mMainBuildings,
        .mSettlementMainBuildings = first.mMainBuildings};
    Layout layout;
    if (!CityGrammar::Detail::GrowFirstPhase(layout, phase, file, seed).has_value()) {
        return std::nullopt;
    }
    return layout;
}

/// The width of a Main Street of a later Phase with the values `values`, in metres.
inline double MainWidthOfM(const CityGrammar::Detail::OutlineValues& values) {
    return values.mBorderWidthM < 12.0 ? 12.0 : 16.0;
}

/// The Main Streets and outline of a later Phase `phase` of `layout` that asks for `squareM`.
struct Later {
    /// The Main Streets that PlanMainStreets planned.
    LaterMainStreets mMainStreets = {};
    /// The outline that OutlinePhase worked out between them, or its error.
    CityGrammar::Result<PhaseOutline> mOutline = CityGrammar::Result<PhaseOutline>(PhaseOutline{});
};

/// The Main Streets and the outline of the next Phase of `layout`, with `seed`, for `squareM` and
/// `values`, the Main Streets planned for the reach of a circle as large as the old place and the
/// land together (ReachOfM), and as wide as MainWidthOfM says.
inline Later GrowLater(const Layout& layout, std::uint64_t seed, double squareM,
                       const CityGrammar::Detail::OutlineValues& values, bool isBorough = false) {
    const std::size_t phase = layout.mPhases.size();
    Later later;
    later.mMainStreets =
        CityGrammar::Detail::PlanMainStreets(layout, {.mSeed = seed,
                                                      .mPhase = phase,
                                                      .mWidthM = MainWidthOfM(values),
                                                      .mReachM = ReachOfM(layout, squareM)});
    later.mOutline = CityGrammar::Detail::OutlinePhase(layout, later.mMainStreets,
                                                       {.mLandSquareM = squareM,
                                                        .mSeed = seed,
                                                        .mPhase = phase,
                                                        .mIsBorough = isBorough,
                                                        .mValues = values});
    return later;
}

/// `layout` with the later Phase `outline` added as WithPhase adds it, and the land of each side
/// as a Block of its District, for a Plan.
inline Layout DrawnWith(const Layout& layout, const PhaseOutline& outline) {
    Layout drawn = WithPhase(layout, outline);
    const auto district = static_cast<std::uint32_t>(drawn.mDistricts.size() - 1);
    // The land of the streets is left out, so that they show.
    std::vector<Ring> streets;
    for (const Street& street : drawn.mStreets) {
        const auto widened = CityGrammar::Detail::WidenPaths(
            std::span(&street.mCentreLine, 1), street.mHalfWidthGu,
            CityGrammar::Detail::OffsetJoin::Mitre, CityGrammar::Detail::PathCap::Square);
        if (widened.has_value()) {
            streets.insert(streets.end(), widened->begin(), widened->end());
        }
    }
    for (const CityGrammar::Detail::SideLand& land : outline.mLands) {
        const std::array<Ring, 1> ring = {land.mLand.mRing};
        const auto pieces = BooleanAreas(BooleanOperation::Difference, ring, streets);
        if (!pieces.has_value()) {
            continue;
        }
        for (const Rings& piece : *pieces) {
            drawn.mBlocks.push_back({.mDistrict = district, .mArea = piece});
        }
    }
    return drawn;
}

} // namespace LaterPhases
