#include "Growth/RiverAndRailway.hpp"

#include "Basics/Hash.hpp"
#include "Geometry/Clipper.hpp"
#include "Geometry/Grid.hpp"
#include "Geometry/Polygon.hpp"
#include "Geometry/Predicates.hpp"
#include "Growth/Directions.hpp"
#include "Growth/Growth.hpp"
#include "Growth/Phases.hpp"
#include "Layout/Layout.hpp"
#include "Layout/LayoutCheck.hpp"
#include "Layout/LayoutHash.hpp"
#include "Layout/Passages.hpp"
#include "Plan/DrawLayout.hpp"
#include "Plan/Legend.hpp"
#include "Rules/RuleFile.hpp"
#include "Settlement/SettlementAccess.hpp"
#include "unit/Rules/RuleFileChecks.hpp"

#include <CityGrammar/Plan.hpp>
#include <CityGrammar/Result.hpp>
#include <CityGrammar/RuleFiles.hpp>
#include <CityGrammar/Settlement.hpp>
#include <CityGrammar/SettlementSettings.hpp>

#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <format>
#include <fstream>
#include <ios>
#include <limits>
#include <map>
#include <optional>
#include <set>
#include <span>
#include <string>
#include <string_view>
#include <tuple>
#include <utility>
#include <vector>

// The course of the river and the railway: where they lie, how they run, the land they take, and
// the parts of an area that lie behind them.

using CityGrammar::CompassSide;
using CityGrammar::RailwaySettings;
using CityGrammar::Rank;
using CityGrammar::Result;
using CityGrammar::RiverSettings;
using CityGrammar::Detail::Boolean;
using CityGrammar::Detail::BooleanAreas;
using CityGrammar::Detail::BooleanOperation;
using CityGrammar::Detail::CutByLines;
using CityGrammar::Detail::Direction;
using CityGrammar::Detail::GridPoint;
using CityGrammar::Detail::GrowFirstPhase;
using CityGrammar::Detail::GuToMetres;
using CityGrammar::Detail::Hash;
using CityGrammar::Detail::LandTouches;
using CityGrammar::Detail::Layout;
using CityGrammar::Detail::LayRiverAndRailway;
using CityGrammar::Detail::Line;
using CityGrammar::Detail::LinesInput;
using CityGrammar::Detail::LineValues;
using CityGrammar::Detail::MetresToGu;
using CityGrammar::Detail::Normalised;
using CityGrammar::Detail::PartBehind;
using CityGrammar::Detail::Path;
using CityGrammar::Detail::RailwayValues;
using CityGrammar::Detail::ResolvedPhase;
using CityGrammar::Detail::Ring;
using CityGrammar::Detail::Rings;
using CityGrammar::Detail::RiverAndRailway;
using CityGrammar::Detail::RiverValues;
using CityGrammar::Detail::RuleFile;
using CityGrammar::Detail::SegmentContact;
using CityGrammar::Detail::StreamId;
using CityGrammar::Detail::TwiceAreaToSquareMetres;
using CityGrammar::Detail::TwiceSignedArea;

namespace {

// How many seeds the tests over many seeds try, and the tests of one width or side.
constexpr std::uint64_t kSeeds = 300;
constexpr std::uint64_t kSeedsOfOneCase = 20;

// The water keeps the Bank from the edge of the river's land, less this for the points that
// thinning the line of the land leaves out (kRiverLandThinM and kCentreLineThinM, and rounding).
constexpr double kLeftOutPointsM = 8.0;

// The water is checked within this distance from the Centre: at the ends of the line, the water and
// the land end on the same straight line.
constexpr double kCheckedWaterWithinM = 4000.0;

// The side of the square area that the tests cut, in metres, around the Centre.
constexpr double kCutSideM = 2000.0;

// How much of the area that is cut may differ from the parts and the land together, in square
// metres: rounding to the grid along the edges.
constexpr double kCutRoundingSquareM = 2.0;

// The cosine of 20 degrees, the least angle from the railway to a Main Street that leaves, and the
// share of the seeds that keep it.
constexpr double kCosine20 = 0.93969262078590838;
constexpr double kRailwayClearShare = 0.9;

// The Borough's Centre that the tests keep the lines out of: a square of this half side.
constexpr double kBoroughCentreHalfSideM = 200.0;

// The land around the Centre of a first Phase that the lines keep out of, besides its Amenities.
constexpr double kCentreHalfSideM = 30.0;

const RuleFile& PreIndustrial() {
    static const RuleFile file =
        RuleFileChecks::ReadBuiltInOfEra("Pre-industrial").value_or(RuleFile{});
    return file;
}

ResolvedPhase PhaseOf(std::string_view kind, std::int64_t mainBuildings, Rank rank) {
    const RuleFile& file = PreIndustrial();
    const auto found =
        std::ranges::find(file.mDistrictKinds, kind, &CityGrammar::Detail::DistrictKind::mName);
    EXPECT_NE(found, file.mDistrictKinds.end()) << kind;
    return {.mEra = file.mEra,
            .mRuleFile = 0,
            .mDistrictKind = static_cast<std::size_t>(found - file.mDistrictKinds.begin()),
            .mRank = rank,
            .mMainBuildings = mainBuildings,
            .mSettlementMainBuildings = mainBuildings};
}

// A square of `halfSideM` around `centre`, counter-clockwise.
Ring SquareAround(const GridPoint& centre, double halfSideM) {
    const std::int64_t half = MetresToGu(halfSideM);
    return {{.mEast = centre.mEast - half, .mNorth = centre.mNorth - half},
            {.mEast = centre.mEast + half, .mNorth = centre.mNorth - half},
            {.mEast = centre.mEast + half, .mNorth = centre.mNorth + half},
            {.mEast = centre.mEast - half, .mNorth = centre.mNorth + half}};
}

double AreaSquareM(std::span<const Ring> area) {
    return TwiceAreaToSquareMetres(TwiceSignedArea(area));
}

Rings Join(std::span<const Ring> a, std::span<const Ring> b = {}) {
    const std::optional<Rings> joined = Boolean(BooleanOperation::Union, a, b);
    EXPECT_TRUE(joined.has_value());
    return joined.value_or(Rings{});
}

// The outline, the Main Streets that leave and the land to keep out of of a first Phase.
struct FirstPhase {
    Layout mLayout = {};
    Rings mOutline = {};
    std::vector<Direction> mMainStreets = {};
    Rings mKeepOut = {};
};

// What LinesInput takes from `layout`: the outline of its first District; the direction of the
// last segment of each Main Street that ends outside it; and its Amenities and a square around
// its Centre as the land to keep out of.
FirstPhase FirstPhaseOf(Layout layout) {
    FirstPhase phase;
    phase.mOutline = layout.mDistricts.front().mOutline;
    for (const CityGrammar::Detail::Street& street : layout.mStreets) {
        const Path& line = street.mCentreLine;
        if (!street.mIsMainStreet ||
            CityGrammar::Detail::Locate(phase.mOutline.front(), line.back()) !=
                CityGrammar::Detail::RingSide::Outside) {
            continue;
        }
        const GridPoint& from = line[line.size() - 2];
        phase.mMainStreets.push_back(
            Normalised(static_cast<double>(line.back().mEast - from.mEast),
                       static_cast<double>(line.back().mNorth - from.mNorth)));
    }
    std::vector<Ring> keepOut{SquareAround(layout.mCentre, kCentreHalfSideM)};
    for (const CityGrammar::Detail::Block& block : layout.mBlocks) {
        if (block.mAmenity.has_value()) {
            keepOut.insert(keepOut.end(), block.mArea.begin(), block.mArea.end());
        }
    }
    phase.mKeepOut = Join(keepOut);
    phase.mLayout = std::move(layout);
    return phase;
}

// A first Phase grown by GrowFirstPhase.
FirstPhase Grow(std::string_view kind, std::int64_t mainBuildings, Rank rank, std::uint64_t seed) {
    Layout layout;
    const Result<CityGrammar::Detail::GrowthChoice> choice =
        GrowFirstPhase(layout, PhaseOf(kind, mainBuildings, rank), PreIndustrial(), seed);
    EXPECT_TRUE(choice.has_value()) << kind << " " << seed;
    if (!choice.has_value()) {
        return {};
    }
    return FirstPhaseOf(std::move(layout));
}

// The Settlements the tests over many seeds lay the lines out for.
struct SettlementCase {
    std::string_view mName;
    bool mBorough = false;
    std::string_view mKind = {};
    std::int64_t mMainBuildings = 0;
    Rank mRank = Rank::Village;
};

constexpr std::array<SettlementCase, 4> kSettlements = {{
    {.mName = "borough", .mBorough = true},
    {.mName = "village-60", .mKind = "village", .mMainBuildings = 60},
    {.mName = "green-village-22", .mKind = "green_village", .mMainBuildings = 22},
    {.mName = "grown-town-130",
     .mKind = "grown_town",
     .mMainBuildings = 130,
     .mRank = Rank::SmallTown},
}};

// The input for `settlement` and `seed`, without the lines: for a Borough a Centre at the origin
// with a square around it to keep out of, else what the first Phase gives.
LinesInput InputOf(const SettlementCase& settlement, std::uint64_t seed, const FirstPhase& phase) {
    LinesInput input{.mSeed = seed, .mBorough = settlement.mBorough};
    if (settlement.mBorough) {
        input.mKeepOut = {SquareAround({}, kBoroughCentreHalfSideM)};
        return input;
    }
    input.mCentre = phase.mLayout.mCentre;
    input.mFirstPhase = phase.mOutline;
    input.mMainStreets = phase.mMainStreets;
    input.mKeepOut = phase.mKeepOut;
    return input;
}

// Which of the lines a case has.
enum class Lines : std::uint8_t { River, Railway, Both };
constexpr std::array<Lines, 3> kLines = {Lines::River, Lines::Railway, Lines::Both};

LinesInput WithLines(LinesInput input, Lines lines) {
    if (lines != Lines::Railway) {
        input.mRiver = RiverSettings{};
    }
    if (lines != Lines::River) {
        input.mRailway = RailwaySettings{};
    }
    return input;
}

// Whether two segments' rectangles overlap, so that they may meet.
bool MayMeet(const GridPoint& p, const GridPoint& q, const GridPoint& r, const GridPoint& s) {
    return std::max(p.mEast, q.mEast) >= std::min(r.mEast, s.mEast) &&
           std::max(r.mEast, s.mEast) >= std::min(p.mEast, q.mEast) &&
           std::max(p.mNorth, q.mNorth) >= std::min(r.mNorth, s.mNorth) &&
           std::max(r.mNorth, s.mNorth) >= std::min(p.mNorth, q.mNorth);
}

// Whether `line` crosses or touches itself, exactly: neighbouring segments share only their common
// point, and others none.
bool CrossesItself(const Path& line) {
    for (std::size_t i = 0; i + 1 < line.size(); ++i) {
        for (std::size_t j = i + 1; j + 1 < line.size(); ++j) {
            if (!MayMeet(line[i], line[i + 1], line[j], line[j + 1])) {
                continue;
            }
            const auto meet =
                CityGrammar::Detail::IntersectSegments(line[i], line[i + 1], line[j], line[j + 1]);
            if (j == i + 1) {
                if (meet.mContact != SegmentContact::Touching || meet.mPoint != line[j]) {
                    return true;
                }
            } else if (meet.mContact != SegmentContact::None) {
                return true;
            }
        }
    }
    return false;
}

// At how many points `a` and `b` cross or touch, exactly.
std::size_t CountCrossings(const Path& a, const Path& b) {
    std::set<std::pair<std::int64_t, std::int64_t>> points;
    for (std::size_t i = 0; i + 1 < a.size(); ++i) {
        for (std::size_t j = 0; j + 1 < b.size(); ++j) {
            const auto meet =
                CityGrammar::Detail::IntersectSegments(a[i], a[i + 1], b[j], b[j + 1]);
            if (meet.mContact != SegmentContact::None) {
                points.emplace(meet.mPoint.mEast, meet.mPoint.mNorth);
            }
        }
    }
    return points.size();
}

// The distance from `point` to the segment from `a` to `b`, in metres.
double DistanceToSegmentM(const GridPoint& point, const GridPoint& a, const GridPoint& b) {
    const double abEast = static_cast<double>(b.mEast - a.mEast);
    const double abNorth = static_cast<double>(b.mNorth - a.mNorth);
    const double apEast = static_cast<double>(point.mEast - a.mEast);
    const double apNorth = static_cast<double>(point.mNorth - a.mNorth);
    const double squared = (abEast * abEast) + (abNorth * abNorth);
    const double share =
        squared > 0.0 ? std::clamp(((apEast * abEast) + (apNorth * abNorth)) / squared, 0.0, 1.0)
                      : 0.0;
    const double east = apEast - (share * abEast);
    const double north = apNorth - (share * abNorth);
    return GuToMetres(1) * std::sqrt((east * east) + (north * north));
}

// The least distance between the points of `from` within kCheckedWaterWithinM of `centre` and the
// edges of `to`, in metres.
double LeastDistanceM(const Rings& from, const Rings& to, const GridPoint& centre) {
    double least = 1e9;
    for (const Ring& ring : from) {
        for (const GridPoint& point : ring) {
            if (CityGrammar::Detail::DistanceM(point, centre) > kCheckedWaterWithinM) {
                continue;
            }
            for (const Ring& edges : to) {
                for (std::size_t i = 0; i < edges.size(); ++i) {
                    least = std::min(
                        least, DistanceToSegmentM(point, edges[i], edges[(i + 1) % edges.size()]));
                }
            }
        }
    }
    return least;
}

// What the checks over many seeds counted.
struct Counts {
    std::size_t mLines = 0;
    std::size_t mRivers = 0;
    std::size_t mCuts = 0;
};

// Checks one line: its centre line doesn't cross itself, its land is one area without holes that
// doesn't touch the land to keep out of, and the river's water keeps the Bank from its edge.
void CheckLine(const Line& line, const LinesInput& input, Counts& counts) {
    ++counts.mLines;
    EXPECT_GE(line.mCentreLine.size(), 2U);
    EXPECT_FALSE(CrossesItself(line.mCentreLine));
    EXPECT_FALSE(CrossesItself(line.mLandLine));
    EXPECT_TRUE(line.mCentreOnLeft);
    ASSERT_EQ(line.mLand.size(), 1U) << "the land has holes or several parts";
    if (!input.mKeepOut.empty()) {
        const std::optional<bool> touch = LandTouches(line.mLand, input.mKeepOut);
        ASSERT_TRUE(touch.has_value());
        EXPECT_FALSE(*touch) << "the land touches the land to keep out of";
    }
    if (line.mKind != CityGrammar::Detail::LineKind::River) {
        EXPECT_TRUE(line.mWater.empty());
        return;
    }
    ++counts.mRivers;
    ASSERT_EQ(line.mWater.size(), 1U);
    const double least = std::min(LeastDistanceM(line.mWater, line.mLand, input.mCentre),
                                  LeastDistanceM(line.mLand, line.mWater, input.mCentre));
    EXPECT_GE(least, line.mValues.mBankM - kLeftOutPointsM);
}

// Checks that the parts that a square around the Centre is cut into, with the land of the lines,
// cover it, to rounding and to the small parts left out, and each counts as far as its lines say.
void CheckCut(const RiverAndRailway& lines, const LinesInput& input, Counts& counts) {
    const Ring square = SquareAround(input.mCentre, kCutSideM / 2.0);
    const std::span<const Ring> area(&square, 1);
    const std::optional<std::vector<PartBehind>> parts = CutByLines(lines, area);
    ASSERT_TRUE(parts.has_value());
    ++counts.mCuts;
    std::vector<Ring> covered;
    double partsSquareM = 0.0;
    for (const PartBehind& part : *parts) {
        EXPECT_GE(AreaSquareM(part.mArea), CityGrammar::Detail::kLeastPartBehindSquareM);
        partsSquareM += AreaSquareM(part.mArea);
        covered.insert(covered.end(), part.mArea.begin(), part.mArea.end());
        double furtherM = 0.0;
        if (part.mBehindRiver) {
            ASSERT_TRUE(lines.mRiver.has_value());
            furtherM += lines.mRiver->mValues.mFurtherBehindM;
        }
        if (part.mBehindRailway) {
            ASSERT_TRUE(lines.mRailway.has_value());
            furtherM += lines.mRailway->mValues.mFurtherBehindM;
        }
        EXPECT_EQ(part.mFurtherM, furtherM);
    }
    std::vector<Ring> land;
    for (const std::optional<Line>* line : {&lines.mRiver, &lines.mRailway}) {
        if (line->has_value()) {
            land.insert(land.end(), (*line)->mLand.begin(), (*line)->mLand.end());
        }
    }
    const std::optional<Rings> landInArea =
        Boolean(BooleanOperation::Intersection, area, Join(land));
    ASSERT_TRUE(landInArea.has_value());
    covered.insert(covered.end(), landInArea->begin(), landInArea->end());
    // What the parts and the land miss: only small parts left out, and slivers of rounding.
    const std::optional<std::vector<Rings>> missed =
        BooleanAreas(BooleanOperation::Difference, area, covered);
    ASSERT_TRUE(missed.has_value());
    double missedSquareM = 0.0;
    for (const Rings& piece : *missed) {
        EXPECT_LT(AreaSquareM(piece), CityGrammar::Detail::kLeastPartBehindSquareM);
        missedSquareM += AreaSquareM(piece);
    }
    // Nothing is covered twice: the parts, the land and what they miss add up to the area.
    EXPECT_NEAR(partsSquareM + AreaSquareM(*landInArea) + missedSquareM, AreaSquareM(area),
                kCutRoundingSquareM);
    // Nothing reaches beyond it.
    const std::optional<Rings> beyond = Boolean(BooleanOperation::Difference, covered, area);
    ASSERT_TRUE(beyond.has_value());
    EXPECT_LT(AreaSquareM(*beyond), kCutRoundingSquareM);
}

// Checks the lines of `lines`, laid out for `input`, the crossings between them and a cut by them.
void CheckLines(const RiverAndRailway& lines, const LinesInput& input, Counts& counts) {
    EXPECT_EQ(lines.mRiver.has_value(), input.mRiver.has_value());
    EXPECT_EQ(lines.mRailway.has_value(), input.mRailway.has_value());
    for (const std::optional<Line>* line : {&lines.mRiver, &lines.mRailway}) {
        if (line->has_value()) {
            SCOPED_TRACE((*line)->mKind == CityGrammar::Detail::LineKind::River ? "river"
                                                                                : "railway");
            ASSERT_NO_FATAL_FAILURE(CheckLine(**line, input, counts));
        }
    }
    const bool sameSide = input.mRiver.has_value() && input.mRailway.has_value() &&
                          input.mRiver->mSide.has_value() &&
                          input.mRiver->mSide == input.mRailway->mSide;
    if (!sameSide) {
        EXPECT_LE(lines.mCrossings.size(), 1U);
    }
    ASSERT_NO_FATAL_FAILURE(CheckCut(lines, input, counts));
}

// Lays out the lines of `input` and checks them all; returns what it laid out, or nothing when a
// check could not go on.
std::optional<RiverAndRailway> LayAndCheck(const LinesInput& input, Counts& counts) {
    const Result<RiverAndRailway> lines = LayRiverAndRailway(input);
    EXPECT_TRUE(lines.has_value()) << (lines.has_value() ? "" : lines.error().mMessage);
    if (!lines.has_value()) {
        return std::nullopt;
    }
    CheckLines(*lines, input, counts);
    if (testing::Test::HasFatalFailure()) {
        return std::nullopt;
    }
    return *lines;
}

// Whether the railway of `lines` keeps at least 20 degrees from every one of `mainStreets`.
bool RailwayClear(const RiverAndRailway& lines, std::span<const Direction> mainStreets) {
    return std::ranges::all_of(mainStreets, [&](const Direction& street) {
        return CityGrammar::Detail::Dot(lines.mRailway->mSide, street) <= kCosine20;
    });
}

// A hash of every point of `path`, after `hash`.
std::uint64_t HashPoints(std::uint64_t hash, std::span<const GridPoint> points) {
    for (const GridPoint& point : points) {
        hash = Hash(hash, StreamId::Choice, point.mEast, point.mNorth);
    }
    return hash;
}

std::uint64_t HashLine(std::uint64_t hash, const Line& line) {
    hash = HashPoints(hash, line.mCentreLine);
    hash = HashPoints(hash, line.mLandLine);
    for (const Rings* area : {&line.mLand, &line.mWater}) {
        for (const Ring& ring : *area) {
            hash = HashPoints(hash, ring);
        }
    }
    return hash;
}

} // namespace

// ---- The values of the land

TEST(RiverAndRailway, TheValuesOfTheRiverFollowItsWidthOutsideABorough) {
    struct Expected {
        double mWidthM;
        double mBehindRiverM;
        double mBridgesApartM;
    };
    // Between 12, 45 and 90 m on straight lines, and as they are beyond them.
    for (const Expected& expected :
         {Expected{8.0, 60.0, 260.0}, Expected{12.0, 60.0, 260.0},
          Expected{30.0, 60.0 + (200.0 * 18.0 / 33.0), 260.0 + (160.0 * 18.0 / 33.0)},
          Expected{45.0, 260.0, 420.0},
          Expected{60.0, 260.0 + (120.0 / 3.0), 420.0 + (380.0 / 3.0)},
          Expected{90.0, 380.0, 800.0}, Expected{100.0, 380.0, 800.0}}) {
        SCOPED_TRACE(expected.mWidthM);
        const LineValues values = RiverValues(false, expected.mWidthM);
        EXPECT_EQ(values.mWaterWidthM, expected.mWidthM);
        EXPECT_EQ(values.mBankM, 34.0);
        EXPECT_EQ(values.mBankStreetM, 9.0);
        EXPECT_EQ(values.mHalfLandM, (expected.mWidthM / 2.0) + 34.0);
        EXPECT_NEAR(values.mFurtherBehindM, expected.mBehindRiverM, 1e-9);
        EXPECT_NEAR(values.mLeastBetweenCrossingsM, expected.mBridgesApartM, 1e-9);
    }
}

TEST(RiverAndRailway, TheValuesOfTheRiverInABoroughStayTheSameAtEveryWidth) {
    for (const double widthM : {8.0, 12.0, 30.0, 45.0, 60.0, 90.0, 100.0}) {
        SCOPED_TRACE(widthM);
        const LineValues values = RiverValues(true, widthM);
        EXPECT_EQ(values.mWaterWidthM, widthM);
        EXPECT_EQ(values.mBankM, 17.0);
        EXPECT_EQ(values.mBankStreetM, 13.0);
        EXPECT_EQ(values.mHalfLandM, (widthM / 2.0) + 17.0);
        EXPECT_EQ(values.mFurtherBehindM, 260.0);
        EXPECT_EQ(values.mLeastBetweenCrossingsM, 330.0);
    }
}

TEST(RiverAndRailway, TheValuesOfTheRailwayDependOnlyOnWhetherItIsInABorough) {
    const LineValues town = RailwayValues(false);
    EXPECT_EQ(town.mHalfLandM, 16.0);
    EXPECT_EQ(town.mFurtherBehindM, 150.0);
    EXPECT_EQ(town.mLeastBetweenCrossingsM, 260.0);
    EXPECT_EQ(town.mWaterWidthM, 0.0);
    const LineValues borough = RailwayValues(true);
    EXPECT_EQ(borough.mHalfLandM, 19.0);
    EXPECT_EQ(borough.mFurtherBehindM, 150.0);
    EXPECT_EQ(borough.mLeastBetweenCrossingsM, 260.0);
}

TEST(RiverAndRailway, TheWidthAndTheDistanceAreTheDefaultsWhenNoneIsGiven) {
    const Result<RiverAndRailway> town =
        LayRiverAndRailway({.mSeed = 3, .mRiver = RiverSettings{}, .mRailway = RailwaySettings{}});
    ASSERT_TRUE(town.has_value());
    EXPECT_EQ(town->mRiver->mWidthM, 45.0);
    EXPECT_EQ(town->mRiver->mDistanceM, 200.0);
    EXPECT_EQ(town->mRailway->mDistanceM, 430.0);
    EXPECT_EQ(town->mRailway->mWidthM, 32.0);
    const Result<RiverAndRailway> borough = LayRiverAndRailway(
        {.mSeed = 3, .mBorough = true, .mRiver = RiverSettings{}, .mRailway = RailwaySettings{}});
    ASSERT_TRUE(borough.has_value());
    EXPECT_EQ(borough->mRiver->mWidthM, 50.0);
    EXPECT_EQ(borough->mRiver->mDistanceM, 280.0);
    EXPECT_EQ(borough->mRailway->mDistanceM, 330.0);
    EXPECT_EQ(borough->mRailway->mWidthM, 38.0);
}

TEST(RiverAndRailway, TheRiversLandStartsFourFifthsOfTheWayToTheEdgeOfTheFirstPhase) {
    // A first Phase that reaches 300 m north of the Centre: the land starts at 240 m.
    const Ring outline = {{.mEast = MetresToGu(-500.0), .mNorth = MetresToGu(-500.0)},
                          {.mEast = MetresToGu(500.0), .mNorth = MetresToGu(-500.0)},
                          {.mEast = MetresToGu(500.0), .mNorth = MetresToGu(300.0)},
                          {.mEast = MetresToGu(-500.0), .mNorth = MetresToGu(300.0)}};
    std::size_t checked = 0;
    for (std::uint64_t seed = 0; seed < kSeedsOfOneCase; ++seed) {
        const Result<RiverAndRailway> lines = LayRiverAndRailway(
            {.mSeed = seed,
             .mRiver = RiverSettings{.mSide = CompassSide::North, .mWidthM = 20.0},
             .mFirstPhase = {outline}});
        ASSERT_TRUE(lines.has_value());
        const Line& river = *lines->mRiver;
        // The farthest point of the outline in its direction is a corner.
        double farthestM = 0.0;
        for (const GridPoint& corner : outline) {
            farthestM = std::max(farthestM, (GuToMetres(corner.mEast) * river.mSide.mEast) +
                                                (GuToMetres(corner.mNorth) * river.mSide.mNorth));
        }
        EXPECT_NEAR(river.mDistanceM, (0.8 * farthestM) + 10.0 + 34.0, 1e-9);
        EXPECT_GE(river.mSide.mNorth, 0.97);
        ++checked;
    }
    EXPECT_EQ(checked, kSeedsOfOneCase);
}

TEST(RiverAndRailway, RejectsADistanceOrAWidthOutOfRange) {
    for (const double distanceM : {149.0, 1501.0}) {
        EXPECT_FALSE(LayRiverAndRailway({.mRiver = RiverSettings{.mDistanceM = distanceM}}));
        EXPECT_FALSE(LayRiverAndRailway({.mRailway = RailwaySettings{.mDistanceM = distanceM}}));
    }
    for (const double widthM : {7.9, 100.1}) {
        const Result<RiverAndRailway> lines =
            LayRiverAndRailway({.mRiver = RiverSettings{.mWidthM = widthM}});
        ASSERT_FALSE(lines.has_value());
        EXPECT_EQ(lines.error().mCode, CityGrammar::ErrorCode::OutOfRange);
        EXPECT_EQ(lines.error().mKeyPath, "river.width");
        EXPECT_EQ(
            lines.error().mMessage,
            std::format("The width of the river's water must be from 8 to 100 m, not {}", widthM));
    }
    for (const double distanceM : {150.0, 1500.0}) {
        EXPECT_TRUE(
            LayRiverAndRailway({.mRiver = RiverSettings{.mDistanceM = distanceM, .mWidthM = 8.0},
                                .mRailway = RailwaySettings{.mDistanceM = distanceM}}));
        EXPECT_TRUE(LayRiverAndRailway({.mRiver = RiverSettings{.mWidthM = 100.0}}));
    }
}

// The check that LayRiverAndRailway and Make a Settlement share.
void ExpectRefused(const Result<void>& checked, std::string_view keyPath,
                   std::string_view message) {
    ASSERT_FALSE(checked.has_value()) << keyPath;
    EXPECT_EQ(checked.error().mCode, CityGrammar::ErrorCode::OutOfRange);
    EXPECT_EQ(checked.error().mKeyPath, keyPath);
    EXPECT_EQ(checked.error().mMessage, message);
}

TEST(RiverAndRailway, ChecksEachValueAgainstItsLimits) {
    using CityGrammar::Detail::CheckLineSettings;
    EXPECT_TRUE(CheckLineSettings(std::nullopt, std::nullopt));
    EXPECT_TRUE(CheckLineSettings(RiverSettings{}, RailwaySettings{}));
    // Just inside.
    for (const double distanceM : {150.0, 1500.0}) {
        EXPECT_TRUE(CheckLineSettings(RiverSettings{.mDistanceM = distanceM}, std::nullopt));
        EXPECT_TRUE(CheckLineSettings(std::nullopt, RailwaySettings{.mDistanceM = distanceM}));
    }
    for (const double widthM : {8.0, 100.0}) {
        EXPECT_TRUE(CheckLineSettings(RiverSettings{.mWidthM = widthM}, std::nullopt));
    }
    // Just outside, and not a finite number.
    const double nan = std::numeric_limits<double>::quiet_NaN();
    const double infinity = std::numeric_limits<double>::infinity();
    for (const double distanceM :
         {std::nextafter(150.0, 0.0), std::nextafter(1500.0, 2000.0), nan, infinity, -infinity}) {
        const std::string notThis = std::format("not {}", distanceM);
        ExpectRefused(CheckLineSettings(RiverSettings{.mDistanceM = distanceM}, std::nullopt),
                      "river.distance",
                      "The distance of the river must be from 150 to 1500 m, " + notThis);
        ExpectRefused(CheckLineSettings(std::nullopt, RailwaySettings{.mDistanceM = distanceM}),
                      "railway.distance",
                      "The distance of the railway must be from 150 to 1500 m, " + notThis);
    }
    for (const double widthM :
         {std::nextafter(8.0, 0.0), std::nextafter(100.0, 200.0), nan, infinity}) {
        ExpectRefused(
            CheckLineSettings(RiverSettings{.mWidthM = widthM}, std::nullopt), "river.width",
            std::format("The width of the river's water must be from 8 to 100 m, not {}", widthM));
    }
    // The river's distance first, then its width, then the railway's distance.
    ExpectRefused(CheckLineSettings(RiverSettings{.mDistanceM = 1.0, .mWidthM = 1.0},
                                    RailwaySettings{.mDistanceM = 1.0}),
                  "river.distance", "The distance of the river must be from 150 to 1500 m, not 1");
    ExpectRefused(
        CheckLineSettings(RiverSettings{.mWidthM = 1.0}, RailwaySettings{.mDistanceM = 1.0}),
        "river.width", "The width of the river's water must be from 8 to 100 m, not 1");
}

TEST(RiverAndRailway, RejectsLandToKeepOutOfThatReachesTooFar) {
    const Result<RiverAndRailway> lines =
        LayRiverAndRailway({.mRiver = RiverSettings{}, .mKeepOut = {SquareAround({}, 6000.0)}});
    ASSERT_FALSE(lines.has_value());
    EXPECT_EQ(lines.error().mCode, CityGrammar::ErrorCode::OutOfRange);
}

// ---- Where they lie

TEST(RiverAndRailway, TheRiverLiesOnItsSideTurnedByUpToAbout14Degrees) {
    const std::array<std::pair<CompassSide, Direction>, 4> sides = {
        {{CompassSide::North, {.mEast = 0.0, .mNorth = 1.0}},
         {CompassSide::East, {.mEast = 1.0, .mNorth = 0.0}},
         {CompassSide::South, {.mEast = 0.0, .mNorth = -1.0}},
         {CompassSide::West, {.mEast = -1.0, .mNorth = 0.0}}}};
    double mostTurn = 0.0;
    for (const auto& [side, direction] : sides) {
        for (std::uint64_t seed = 0; seed < kSeeds; ++seed) {
            const Result<RiverAndRailway> lines =
                LayRiverAndRailway({.mSeed = seed, .mRiver = RiverSettings{.mSide = side}});
            ASSERT_TRUE(lines.has_value());
            const Direction& lies = lines->mRiver->mSide;
            // The tangent of the turn, up to 0.25: about 14 degrees.
            const double tangent = CityGrammar::Detail::Cross(direction, lies) /
                                   CityGrammar::Detail::Dot(direction, lies);
            EXPECT_LE(std::abs(tangent), 0.25 + 1e-12);
            mostTurn = std::max(mostTurn, std::abs(tangent));
        }
    }
    EXPECT_GT(mostTurn, 0.24);
}

TEST(RiverAndRailway, TheRailwayLiesOppositeTheRiverTurnedByUpTo45Degrees) {
    const std::vector<Direction> mainStreets = {Normalised(1.0, 0.1), Normalised(-0.4, 1.0),
                                                Normalised(-0.6, -1.0)};
    const double cosine30 = std::sqrt(3.0) / 2.0;
    constexpr double kCosine28 = 0.88294759285892694;
    std::size_t stayed = 0;
    std::size_t turned = 0;
    for (std::uint64_t seed = 0; seed < kSeeds; ++seed) {
        SCOPED_TRACE(seed);
        const Result<RiverAndRailway> lines = LayRiverAndRailway({.mSeed = seed,
                                                                  .mRiver = RiverSettings{},
                                                                  .mRailway = RailwaySettings{},
                                                                  .mMainStreets = mainStreets});
        ASSERT_TRUE(lines.has_value());
        const Direction opposite = CityGrammar::Detail::Opposite(lines->mRiver->mSide);
        const double cosine = CityGrammar::Detail::Dot(opposite, lines->mRailway->mSide);
        // At most 45 degrees, from the table of 7.5 degree steps.
        EXPECT_GE(cosine, std::sqrt(0.5) - 1e-12);
        // It stays where it is clear of every Main Street by 30 degrees, and turns where one is
        // nearer than 28: between them, a step can cost more than it gains.
        double nearest = -1.0;
        for (const Direction& street : mainStreets) {
            nearest = std::max(nearest, CityGrammar::Detail::Dot(opposite, street));
        }
        if (nearest <= cosine30) {
            EXPECT_NEAR(cosine, 1.0, 1e-12);
            ++stayed;
        } else if (nearest >= kCosine28) {
            EXPECT_LT(cosine, 0.999);
            ++turned;
        }
    }
    // Each is nearly half of the circle.
    EXPECT_GT(stayed, kSeeds / 3);
    EXPECT_GT(turned, kSeeds / 3);
}

TEST(RiverAndRailway, TheRailwayStaysOnItsSideWithoutMainStreets) {
    for (std::uint64_t seed = 0; seed < kSeedsOfOneCase; ++seed) {
        const Result<RiverAndRailway> lines = LayRiverAndRailway(
            {.mSeed = seed, .mRailway = RailwaySettings{.mSide = CompassSide::East}});
        ASSERT_TRUE(lines.has_value());
        EXPECT_EQ(lines->mRailway->mSide.mEast, 1.0);
        EXPECT_EQ(lines->mRailway->mSide.mNorth, 0.0);
    }
}

TEST(RiverAndRailway, TheRailwayTurnsToTheMiddleBetweenTwoMainStreets) {
    // Main Streets to the east and the north-east: the railway, given as east, turns clockwise by
    // 30 degrees, where it is clear of both by 30 degrees with the fewest steps.
    const Result<RiverAndRailway> lines =
        LayRiverAndRailway({.mRailway = RailwaySettings{.mSide = CompassSide::East},
                            .mMainStreets = {Normalised(1.0, 0.0), Normalised(1.0, 1.0)}});
    ASSERT_TRUE(lines.has_value());
    EXPECT_NEAR(lines->mRailway->mSide.mEast, std::sqrt(3.0) / 2.0, 1e-12);
    EXPECT_NEAR(lines->mRailway->mSide.mNorth, -0.5, 1e-12);
}

TEST(RiverAndRailway, TheRailwayGivesUpItsBestTurnOnlyWhereItWouldCrossTheRiverMoreThanOnce) {
    // Both 400 m to the north: without Main Streets the railway's best turn is none, nearly along
    // the river, which is itself turned by up to 14 degrees.
    std::size_t kept = 0;
    std::size_t givenUp = 0;
    for (std::uint64_t seed = 0; seed < kSeeds; ++seed) {
        SCOPED_TRACE(seed);
        const RailwaySettings wish{.mSide = CompassSide::North, .mDistanceM = 400.0};
        const Result<RiverAndRailway> alone = LayRiverAndRailway({.mSeed = seed, .mRailway = wish});
        const Result<RiverAndRailway> both = LayRiverAndRailway(
            {.mSeed = seed,
             .mRiver = RiverSettings{.mSide = CompassSide::North, .mDistanceM = 400.0},
             .mRailway = wish});
        ASSERT_TRUE(alone.has_value());
        ASSERT_TRUE(both.has_value());
        // Alone, the railway always takes its best turn.
        ASSERT_EQ(alone->mRailway->mSide.mNorth, 1.0);
        const std::size_t bestCrosses =
            CountCrossings(both->mRiver->mCentreLine, alone->mRailway->mCentreLine);
        if (bestCrosses <= 1) {
            EXPECT_EQ(both->mRailway->mCentreLine, alone->mRailway->mCentreLine);
            ++kept;
        } else {
            EXPECT_LT(both->mRailway->mSide.mNorth, 1.0);
            EXPECT_LE(both->mCrossings.size(), 1U);
            ++givenUp;
        }
    }
    EXPECT_GT(kept, kSeedsOfOneCase);
    EXPECT_GT(givenUp, kSeedsOfOneCase);
}

TEST(RiverAndRailway, LandTouchesWhenItOverlapsOrOnlyMeetsAnEdgeOrACorner) {
    const Ring square = SquareAround({}, 10.0);
    const std::span<const Ring> land(&square, 1);
    const std::int64_t sideGu = MetresToGu(20.0);
    // Overlapping, sharing an edge, sharing a corner, and one grid unit apart.
    for (const auto& [east, north, touches] :
         {std::tuple{sideGu / 2, std::int64_t{0}, true}, std::tuple{sideGu, std::int64_t{0}, true},
          std::tuple{sideGu, sideGu, true}, std::tuple{sideGu + 1, std::int64_t{0}, false},
          std::tuple{sideGu + 1, sideGu + 1, false}}) {
        SCOPED_TRACE(std::format("{}, {}", east, north));
        const Ring other = SquareAround({.mEast = east, .mNorth = north}, 10.0);
        const std::optional<bool> touch = LandTouches(land, std::span<const Ring>(&other, 1));
        ASSERT_TRUE(touch.has_value());
        EXPECT_EQ(*touch, touches);
    }
}

TEST(RiverAndRailway, ALineMovesOutwardsWhenTheCentreIsInItsWay) {
    // Land of 400 m round the Centre: the river of a Borough, 280 m away, moves out.
    const Rings keepOut = {SquareAround({}, 400.0)};
    std::size_t moved = 0;
    for (std::uint64_t seed = 0; seed < kSeedsOfOneCase; ++seed) {
        const Result<RiverAndRailway> lines = LayRiverAndRailway(
            {.mSeed = seed, .mBorough = true, .mRiver = RiverSettings{}, .mKeepOut = keepOut});
        ASSERT_TRUE(lines.has_value());
        const Line& river = *lines->mRiver;
        EXPECT_GT(river.mMovedOutM, 0.0);
        EXPECT_EQ(river.mDistanceM, 280.0 + river.mMovedOutM);
        EXPECT_EQ(std::fmod(river.mMovedOutM, 5.0), 0.0);
        const std::optional<bool> touch = LandTouches(river.mLand, keepOut);
        ASSERT_TRUE(touch.has_value());
        EXPECT_FALSE(*touch);
        // One step less, and its land would touch the land to keep out of.
        const Result<RiverAndRailway> nearer =
            LayRiverAndRailway({.mSeed = seed,
                                .mBorough = true,
                                .mRiver = RiverSettings{.mDistanceM = river.mDistanceM - 5.0}});
        ASSERT_TRUE(nearer.has_value());
        const std::optional<bool> nearerTouch = LandTouches(nearer->mRiver->mLand, keepOut);
        ASSERT_TRUE(nearerTouch.has_value());
        EXPECT_TRUE(*nearerTouch);
        ++moved;
    }
    EXPECT_EQ(moved, kSeedsOfOneCase);
    // Without land in its way, it stays.
    const Result<RiverAndRailway> free =
        LayRiverAndRailway({.mBorough = true, .mRiver = RiverSettings{}});
    ASSERT_TRUE(free.has_value());
    EXPECT_EQ(free->mRiver->mMovedOutM, 0.0);
}

// ---- How they run

TEST(RiverAndRailway, ANewWidthLeavesTheCentreLineAlone) {
    for (std::uint64_t seed = 0; seed < kSeedsOfOneCase; ++seed) {
        const Result<RiverAndRailway> narrow = LayRiverAndRailway(
            {.mSeed = seed, .mRiver = RiverSettings{.mDistanceM = 400.0, .mWidthM = 12.0}});
        const Result<RiverAndRailway> wide = LayRiverAndRailway(
            {.mSeed = seed, .mRiver = RiverSettings{.mDistanceM = 400.0, .mWidthM = 90.0}});
        ASSERT_TRUE(narrow.has_value());
        ASSERT_TRUE(wide.has_value());
        EXPECT_EQ(narrow->mRiver->mCentreLine, wide->mRiver->mCentreLine);
        EXPECT_EQ(narrow->mRiver->mLandLine, wide->mRiver->mLandLine);
        EXPECT_NE(narrow->mRiver->mLand, wide->mRiver->mLand);
    }
}

TEST(RiverAndRailway, BesideAFirstPhaseANewWidthMovesTheCentreLineByHalfTheChangeAndNoMore) {
    // The land starts at four fifths of the first Phase at every width, so the middle moves.
    const Ring outline = SquareAround({}, 300.0);
    for (std::uint64_t seed = 0; seed < kSeedsOfOneCase; ++seed) {
        SCOPED_TRACE(seed);
        const Result<RiverAndRailway> narrow = LayRiverAndRailway(
            {.mSeed = seed, .mRiver = RiverSettings{.mWidthM = 12.0}, .mFirstPhase = {outline}});
        const Result<RiverAndRailway> wide = LayRiverAndRailway(
            {.mSeed = seed, .mRiver = RiverSettings{.mWidthM = 90.0}, .mFirstPhase = {outline}});
        ASSERT_TRUE(narrow.has_value());
        ASSERT_TRUE(wide.has_value());
        EXPECT_NEAR(wide->mRiver->mDistanceM - narrow->mRiver->mDistanceM, 39.0, 1e-9);
        // At the distance of the wide one, the narrow one has the same centre line, point by point.
        const Result<RiverAndRailway> moved = LayRiverAndRailway(
            {.mSeed = seed,
             .mRiver = RiverSettings{.mDistanceM = wide->mRiver->mDistanceM, .mWidthM = 12.0},
             .mFirstPhase = {outline}});
        ASSERT_TRUE(moved.has_value());
        EXPECT_EQ(moved->mRiver->mCentreLine, wide->mRiver->mCentreLine);
    }
}

TEST(RiverAndRailway, SwitchingTheRailwayOnLeavesTheRiverAlone) {
    for (std::uint64_t seed = 0; seed < kSeedsOfOneCase; ++seed) {
        const Result<RiverAndRailway> alone =
            LayRiverAndRailway({.mSeed = seed, .mRiver = RiverSettings{}});
        const Result<RiverAndRailway> both = LayRiverAndRailway(
            {.mSeed = seed, .mRiver = RiverSettings{}, .mRailway = RailwaySettings{}});
        ASSERT_TRUE(alone.has_value());
        ASSERT_TRUE(both.has_value());
        EXPECT_EQ(alone->mRiver->mCentreLine, both->mRiver->mCentreLine);
        EXPECT_EQ(alone->mRiver->mLand, both->mRiver->mLand);
        EXPECT_EQ(alone->mRiver->mWater, both->mRiver->mWater);
    }
}

TEST(RiverAndRailway, ThinningLeavesOutAPointJustWithinItsToleranceAndKeepsOneJustBeyond) {
    using CityGrammar::Detail::PointM;
    for (const double toleranceM :
         {CityGrammar::Detail::kCentreLineThinM, CityGrammar::Detail::kRiverLandThinM,
          CityGrammar::Detail::kRailwayLandThinM}) {
        for (const auto& [offM, kept] :
             {std::pair{toleranceM - 0.001, false}, std::pair{toleranceM, false},
              std::pair{toleranceM + 0.001, true}}) {
            SCOPED_TRACE(std::format("{} m, {} m off", toleranceM, offM));
            const std::array<PointM, 3> points = {{{.mEastM = 0.0, .mNorthM = 0.0},
                                                   {.mEastM = 50.0, .mNorthM = offM},
                                                   {.mEastM = 100.0, .mNorthM = 0.0}}};
            const std::vector<PointM> thinned = CityGrammar::Detail::Thinned(points, toleranceM);
            EXPECT_EQ(thinned.size(), kept ? 3U : 2U);
            EXPECT_EQ(thinned.front().mEastM, 0.0);
            EXPECT_EQ(thinned.back().mEastM, 100.0);
        }
    }
}

TEST(RiverAndRailway, TheLinesReachFarOnBothSidesAndBend) {
    std::size_t bent = 0;
    for (std::uint64_t seed = 0; seed < kSeedsOfOneCase; ++seed) {
        const Result<RiverAndRailway> lines =
            LayRiverAndRailway({.mSeed = seed,
                                .mRiver = RiverSettings{.mSide = CompassSide::North},
                                .mRailway = RailwaySettings{.mSide = CompassSide::East}});
        ASSERT_TRUE(lines.has_value());
        const Line& river = *lines->mRiver;
        // From the east to the west, so that the Centre lies on its left.
        EXPECT_GE(GuToMetres(river.mCentreLine.front().mEast), 4600.0);
        EXPECT_LE(GuToMetres(river.mCentreLine.back().mEast), -4600.0);
        double nearestM = 1e9;
        double farthestM = 0.0;
        for (const GridPoint& point : river.mCentreLine) {
            const double northM = GuToMetres(point.mNorth);
            nearestM = std::min(nearestM, northM);
            farthestM = std::max(farthestM, northM);
        }
        bent += farthestM - nearestM > 10.0 ? 1U : 0U;
        // Fewer points for the land than for the centre line.
        EXPECT_LT(river.mLandLine.size(), river.mCentreLine.size());
        EXPECT_GT(lines->mRailway->mCentreLine.size(), 2U);
        EXPECT_EQ(lines->mCrossings.size(), 1U);
    }
    EXPECT_GT(bent, kSeedsOfOneCase / 2);
}

// ---- Over many seeds

TEST(RiverAndRailway, LinesAndTheirLandHoldOverManySeedsAndSettlements) {
    std::map<std::string_view, Counts> counts;
    std::size_t railwayClear = 0;
    std::size_t railwayCases = 0;
    std::size_t crossings = 0;
    for (const SettlementCase& settlement : kSettlements) {
        for (std::uint64_t seed = 0; seed < kSeeds; ++seed) {
            SCOPED_TRACE(std::format("{}, seed {}", settlement.mName, seed));
            const FirstPhase phase =
                settlement.mBorough
                    ? FirstPhase{}
                    : Grow(settlement.mKind, settlement.mMainBuildings, settlement.mRank, seed);
            const LinesInput input = InputOf(settlement, seed, phase);
            for (const Lines which : kLines) {
                SCOPED_TRACE(static_cast<int>(which));
                const std::optional<RiverAndRailway> lines =
                    LayAndCheck(WithLines(input, which), counts[settlement.mName]);
                if (!lines.has_value()) {
                    continue;
                }
                crossings += lines->mCrossings.size();
                if (settlement.mKind == "grown_town" && lines->mRailway.has_value()) {
                    ++railwayCases;
                    railwayClear += RailwayClear(*lines, input.mMainStreets) ? 1U : 0U;
                }
            }
        }
    }
    for (const SettlementCase& settlement : kSettlements) {
        const Counts& counted = counts[settlement.mName];
        EXPECT_EQ(counted.mCuts, 3 * kSeeds) << settlement.mName;
        EXPECT_EQ(counted.mLines, 4 * kSeeds) << settlement.mName;
        EXPECT_EQ(counted.mRivers, 2 * kSeeds) << settlement.mName;
    }
    std::printf("The railway keeps 20 degrees from every Main Street of a grown_town in %zu of %zu "
                "cases; the lines cross %zu times.\n",
                railwayClear, railwayCases, crossings);
    EXPECT_EQ(railwayCases, 2 * kSeeds);
    EXPECT_GE(static_cast<double>(railwayClear),
              kRailwayClearShare * static_cast<double>(railwayCases));
}

TEST(RiverAndRailway, RiversOfEveryWidthAndOnEverySideHold) {
    // Outside a Borough, the lines keep out of a first Phase, a village of 60, one for each seed.
    const SettlementCase& village = kSettlements[1];
    std::vector<FirstPhase> phases;
    for (std::uint64_t seed = 0; seed < kSeedsOfOneCase; ++seed) {
        phases.push_back(Grow(village.mKind, village.mMainBuildings, village.mRank, seed));
    }
    Counts counts;
    std::size_t keptOut = 0;
    for (const double widthM : {8.0, 12.0, 45.0, 90.0, 100.0}) {
        for (const CompassSide side :
             {CompassSide::North, CompassSide::East, CompassSide::South, CompassSide::West}) {
            for (const bool borough : {false, true}) {
                for (std::uint64_t seed = 0; seed < kSeedsOfOneCase; ++seed) {
                    SCOPED_TRACE(std::format("{} m, side {}, borough {}, seed {}", widthM,
                                             static_cast<int>(side), borough, seed));
                    LinesInput input = InputOf(borough ? kSettlements[0] : village, seed,
                                               borough ? FirstPhase{} : phases[seed]);
                    input.mRiver = RiverSettings{.mSide = side, .mWidthM = widthM};
                    input.mRailway = RailwaySettings{};
                    keptOut += input.mKeepOut.empty() ? 0U : 1U;
                    static_cast<void>(LayAndCheck(input, counts));
                }
            }
        }
    }
    EXPECT_EQ(counts.mRivers, kSeedsOfOneCase * 5U * 4U * 2U);
    EXPECT_EQ(keptOut, kSeedsOfOneCase * 5U * 4U * 2U);
}

TEST(RiverAndRailway, BothLinesGivenOnTheSameSideHold) {
    Counts counts;
    for (std::uint64_t seed = 0; seed < kSeedsOfOneCase; ++seed) {
        SCOPED_TRACE(seed);
        static_cast<void>(LayAndCheck({.mSeed = seed,
                                       .mRiver = RiverSettings{.mSide = CompassSide::West},
                                       .mRailway = RailwaySettings{.mSide = CompassSide::West}},
                                      counts));
    }
    EXPECT_EQ(counts.mLines, 2U * kSeedsOfOneCase);
}

// ---- The parts behind them

TEST(RiverAndRailway, PartsBehindALineCountFurtherAway) {
    // The river 300 m north, the railway 500 m south: of a square of 2 km, the middle lies in
    // front of both, the north behind the river and the south behind the railway.
    const Result<RiverAndRailway> lines = LayRiverAndRailway(
        {.mSeed = 5,
         .mRiver = RiverSettings{.mSide = CompassSide::North, .mDistanceM = 300.0},
         .mRailway = RailwaySettings{.mSide = CompassSide::South, .mDistanceM = 500.0}});
    ASSERT_TRUE(lines.has_value());
    const Ring square = SquareAround({}, 1000.0);
    const std::optional<std::vector<PartBehind>> parts =
        CutByLines(*lines, std::span<const Ring>(&square, 1));
    ASSERT_TRUE(parts.has_value());
    ASSERT_EQ(parts->size(), 3U);
    EXPECT_FALSE((*parts)[0].mBehindRiver);
    EXPECT_FALSE((*parts)[0].mBehindRailway);
    EXPECT_EQ((*parts)[0].mFurtherM, 0.0);
    EXPECT_TRUE((*parts)[1].mBehindRiver);
    EXPECT_EQ((*parts)[1].mFurtherM, 260.0);
    EXPECT_GT(GuToMetres(CityGrammar::Detail::Centroid((*parts)[1].mArea)->mNorth), 300.0);
    EXPECT_TRUE((*parts)[2].mBehindRailway);
    EXPECT_EQ((*parts)[2].mFurtherM, 150.0);
    EXPECT_LT(GuToMetres(CityGrammar::Detail::Centroid((*parts)[2].mArea)->mNorth), -500.0);
}

TEST(RiverAndRailway, PartsBehindBothLinesCountTheSumAndSmallPartsAreLeftOut) {
    // The river to the north and the railway to the east cross: the north-east lies behind both.
    const Result<RiverAndRailway> lines = LayRiverAndRailway(
        {.mSeed = 8,
         .mRiver = RiverSettings{.mSide = CompassSide::North, .mDistanceM = 300.0},
         .mRailway = RailwaySettings{.mSide = CompassSide::East, .mDistanceM = 300.0}});
    ASSERT_TRUE(lines.has_value());
    const Ring square = SquareAround({}, 1000.0);
    const std::optional<std::vector<PartBehind>> parts =
        CutByLines(*lines, std::span<const Ring>(&square, 1));
    ASSERT_TRUE(parts.has_value());
    ASSERT_EQ(parts->size(), 4U);
    EXPECT_TRUE(parts->back().mBehindRiver);
    EXPECT_TRUE(parts->back().mBehindRailway);
    EXPECT_EQ(parts->back().mFurtherM, 260.0 + 150.0);
    // A square of 30 m behind the river is smaller than 1,000 m², and is left out.
    const Ring small = SquareAround({.mEast = 0, .mNorth = MetresToGu(700.0)}, 15.0);
    const std::optional<std::vector<PartBehind>> none =
        CutByLines(*lines, std::span<const Ring>(&small, 1));
    ASSERT_TRUE(none.has_value());
    EXPECT_TRUE(none->empty());
    const Ring large = SquareAround({.mEast = 0, .mNorth = MetresToGu(700.0)}, 16.0);
    const std::optional<std::vector<PartBehind>> one =
        CutByLines(*lines, std::span<const Ring>(&large, 1));
    ASSERT_TRUE(one.has_value());
    EXPECT_EQ(one->size(), 1U);
}

// ---- The same on every system

// The same input gives the same lines and parts in Debug and Release, on Linux and Windows (ADR
// 0001).
TEST(RiverAndRailway, TheSameInputGivesTheSameLinesAndPartsOnEverySystem) {
    std::uint64_t hash = 0;
    for (const bool borough : {false, true}) {
        const Result<RiverAndRailway> lines = LayRiverAndRailway(
            {.mSeed = 42,
             .mCentre = {.mEast = MetresToGu(123.25), .mNorth = MetresToGu(-77.5)},
             .mBorough = borough,
             .mRiver = RiverSettings{},
             .mRailway = RailwaySettings{},
             .mMainStreets = {Normalised(1.0, 0.2), Normalised(-0.3, 1.0), Normalised(-1.0, -0.5)},
             .mKeepOut = {SquareAround({}, 150.0)}});
        ASSERT_TRUE(lines.has_value());
        hash = HashLine(hash, *lines->mRiver);
        hash = HashLine(hash, *lines->mRailway);
        hash = HashPoints(hash, lines->mCrossings);
        const Ring square = SquareAround({}, kCutSideM / 2.0);
        const std::optional<std::vector<PartBehind>> parts =
            CutByLines(*lines, std::span<const Ring>(&square, 1));
        ASSERT_TRUE(parts.has_value());
        for (const PartBehind& part : *parts) {
            for (const Ring& ring : part.mArea) {
                hash = HashPoints(hash, ring);
            }
            hash = Hash(hash, StreamId::Choice, part.mBehindRiver, part.mBehindRailway,
                        MetresToGu(part.mFurtherM));
        }
    }
    EXPECT_EQ(hash, 0xbc900237063af037ULL) << std::format("{:#x}", hash);
}

// ---- Pictures

namespace {

constexpr CityGrammar::Rgb8 kWaterColour{.mRed = 110, .mGreen = 160, .mBlue = 215};
constexpr CityGrammar::Rgb8 kBankColour{.mRed = 170, .mGreen = 205, .mBlue = 150};
constexpr CityGrammar::Rgb8 kRailwayColour{.mRed = 150, .mGreen = 140, .mBlue = 135};
constexpr CityGrammar::Rgb8 kBehindRiverColour{.mRed = 60, .mGreen = 120, .mBlue = 220};
constexpr CityGrammar::Rgb8 kBehindRailwayColour{.mRed = 220, .mGreen = 120, .mBlue = 40};
constexpr CityGrammar::Rgb8 kBehindBothColour{.mRed = 160, .mGreen = 60, .mBlue = 160};
constexpr CityGrammar::Rgb8 kLineColour{.mRed = 40, .mGreen = 40, .mBlue = 40};
constexpr CityGrammar::Rgb8 kCentreColour{.mRed = 200, .mGreen = 190, .mBlue = 180};

// Adds a shape of `rings` or paths, in grid units, to `plan`.
void AddShape(CityGrammar::Plan& plan, CityGrammar::ShapeKind kind, CityGrammar::Rgb8 colour,
              double opacity, std::span<const Ring> rings, double widthM = 0.0) {
    CityGrammar::Shape shape{.mKind = kind,
                             .mColour = colour,
                             .mWidthM = widthM,
                             .mLines = {.mFirst = static_cast<std::uint32_t>(plan.mLines.size())},
                             .mOpacity = opacity};
    for (const Ring& ring : rings) {
        plan.mLines.push_back({.mFirst = static_cast<std::uint32_t>(plan.mPoints.size()),
                               .mCount = static_cast<std::uint32_t>(ring.size())});
        for (const GridPoint& point : ring) {
            plan.mPoints.push_back(
                {.mEast = GuToMetres(point.mEast), .mNorth = GuToMetres(point.mNorth)});
        }
        ++shape.mLines.mCount;
    }
    plan.mShapes.push_back(shape);
}

// `plan` with the lines of `lines`, their land and the parts of a square around `centre` behind
// them drawn over it.
void DrawLines(CityGrammar::Plan& plan, const RiverAndRailway& lines, const GridPoint& centre) {
    using CityGrammar::ShapeKind;
    const Ring square = SquareAround(centre, 1300.0);
    const std::optional<std::vector<PartBehind>> parts =
        CutByLines(lines, std::span<const Ring>(&square, 1));
    ASSERT_TRUE(parts.has_value());
    for (const PartBehind& part : *parts) {
        if (!part.mBehindRiver && !part.mBehindRailway) {
            continue;
        }
        const CityGrammar::Rgb8 colour = part.mBehindRiver && part.mBehindRailway
                                             ? kBehindBothColour
                                         : part.mBehindRiver ? kBehindRiverColour
                                                             : kBehindRailwayColour;
        AddShape(plan, ShapeKind::Area, colour, 0.18, part.mArea);
    }
    if (lines.mRailway.has_value()) {
        AddShape(plan, ShapeKind::Area, kRailwayColour, 0.85, lines.mRailway->mLand);
        AddShape(plan, ShapeKind::Stroke, kLineColour, 1.0,
                 std::span<const Ring>(&lines.mRailway->mCentreLine, 1), 1.5);
    }
    if (lines.mRiver.has_value()) {
        AddShape(plan, ShapeKind::Area, kBankColour, 0.85, lines.mRiver->mLand);
        AddShape(plan, ShapeKind::Area, kWaterColour, 1.0, lines.mRiver->mWater);
        AddShape(plan, ShapeKind::Stroke, kLineColour, 1.0,
                 std::span<const Ring>(&lines.mRiver->mCentreLine, 1), 0.8);
    }
    plan.mArea = {.mEast = GuToMetres(centre.mEast) - 1300.0,
                  .mNorth = GuToMetres(centre.mNorth) - 1300.0,
                  .mWidthM = 2600.0,
                  .mHeightM = 2600.0};
}

void WritePng(const CityGrammar::Plan& plan, const std::string& name) {
    const CityGrammar::PlanImage image = CityGrammar::RasterisePlan(plan, 1400);
    const Result<std::vector<std::uint8_t>> png = CityGrammar::EncodePng(image);
    ASSERT_TRUE(png.has_value());
    std::ofstream out(std::string(CITY_GRAMMAR_TEST_OUTPUT "/") + name, std::ios::binary);
    out.write(reinterpret_cast<const char*>(png->data()),
              static_cast<std::streamsize>(png->size()));
    EXPECT_TRUE(out.good());
}

// The texts of the built-in Rule Files.
std::vector<std::string_view> BuiltInTexts() {
    std::vector<std::string_view> texts;
    for (const CityGrammar::BuiltInRuleFile& file : CityGrammar::BuiltInRuleFiles()) {
        texts.push_back(file.mText);
    }
    return texts;
}

} // namespace

// Pictures of the lines, their land and the parts behind them over a finished village and town,
// and a Borough's Centre, for three seeds each: `river-railway-*.png` among the tests' pictures.
TEST(RiverAndRailway, DrawsTheLinesOverAVillageATownAndABoroughsCentre) {
    const std::vector<std::string_view> texts = BuiltInTexts();
    std::size_t drawn = 0;
    for (const SettlementCase& settlement : {kSettlements[1], kSettlements[3], kSettlements[0]}) {
        for (const std::uint64_t seed : {1U, 2U, 3U}) {
            SCOPED_TRACE(std::format("{}, seed {}", settlement.mName, seed));
            CityGrammar::Plan plan;
            FirstPhase phase;
            if (!settlement.mBorough) {
                const CityGrammar::SettlementSettings settings{
                    .mSeed = seed,
                    .mPhases = {CityGrammar::PhaseSettings{
                        .mEra = "Pre-industrial",
                        .mMainBuildings = settlement.mMainBuildings,
                        .mDistrictKind = std::string(settlement.mKind)}}};
                const Result<CityGrammar::Settlement> made =
                    CityGrammar::MakeSettlement(settings, texts, nullptr, nullptr);
                ASSERT_TRUE(made.has_value());
                phase = FirstPhaseOf(CityGrammar::Detail::LayoutOf(*made));
                plan = CityGrammar::Detail::DrawLayout(phase.mLayout);
            } else {
                plan.mPaper = {.mRed = 245, .mGreen = 242, .mBlue = 235};
                const Ring centre = SquareAround({}, kBoroughCentreHalfSideM);
                AddShape(plan, CityGrammar::ShapeKind::Area, kCentreColour, 1.0,
                         std::span<const Ring>(&centre, 1));
            }
            const LinesInput input = WithLines(InputOf(settlement, seed, phase), Lines::Both);
            const Result<RiverAndRailway> lines = LayRiverAndRailway(input);
            ASSERT_TRUE(lines.has_value());
            if (seed == 1U) {
                CityGrammar::Plan before = plan;
                before.mArea = {.mEast = GuToMetres(input.mCentre.mEast) - 1300.0,
                                .mNorth = GuToMetres(input.mCentre.mNorth) - 1300.0,
                                .mWidthM = 2600.0,
                                .mHeightM = 2600.0};
                WritePng(before, std::format("river-railway-{}-before.png", settlement.mName));
            }
            DrawLines(plan, *lines, input.mCentre);
            WritePng(plan, std::format("river-railway-{}-{}.png", settlement.mName, seed));
            ++drawn;
        }
    }
    EXPECT_EQ(drawn, 9U);
}

// ---- In the Layout

namespace {

using CityGrammar::Detail::Passage;

// The widths of the water that the tests over many seeds take over.
constexpr std::array<double, 3> kTakenOverWidthsM = {8.0, 45.0, 100.0};

// How many seeds the test of taking the lines over tries.
constexpr std::uint64_t kTakenOverSeeds = 200;

// The input for a river on `side` of `width` and a railway, beside the first Phase of `layout`,
// which they keep out of.
LinesInput BesideVillage(const FirstPhase& phase, std::uint64_t seed, CompassSide side,
                         double widthM) {
    return {.mSeed = seed,
            .mCentre = phase.mLayout.mCentre,
            .mRiver = RiverSettings{.mSide = side, .mWidthM = widthM},
            .mRailway = RailwaySettings{},
            .mFirstPhase = phase.mOutline,
            .mMainStreets = phase.mMainStreets,
            .mKeepOut = phase.mOutline};
}

// What the check of the lines in a Layout counted.
struct TakenOver {
    std::size_t mLayouts = 0;
    std::size_t mBridges = 0;
    std::size_t mRailwayPassages = 0;
};

// Lays the lines of `input` out, takes them over into `layout`, and checks it: CheckLayout finds
// no mistake, and every Main Street whose centre line crosses the river's, or the railway's, has a
// Passage over it.
void TakeOverAndCheck(Layout& layout, const LinesInput& input, TakenOver& counts) {
    const Result<RiverAndRailway> lines = LayRiverAndRailway(input);
    ASSERT_TRUE(lines.has_value()) << lines.error().mMessage;
    ASSERT_TRUE(CityGrammar::Detail::TakeOverLines(layout, *lines));
    ASSERT_TRUE(layout.mRiver.has_value());
    ASSERT_TRUE(layout.mRailway.has_value());
    EXPECT_EQ(layout.mRiver->mCentreLine, lines->mRiver->mCentreLine);
    EXPECT_EQ(layout.mRiver->mLand, lines->mRiver->mLand);
    EXPECT_EQ(layout.mRailway->mLand, lines->mRailway->mLand);
    EXPECT_EQ(layout.mLinesInBorough, input.mBorough);
    std::vector<std::string> mistakes;
    for (const CityGrammar::Detail::LayoutMistake& mistake :
         CityGrammar::Detail::CheckLayout(layout)) {
        mistakes.push_back(CityGrammar::Detail::Describe(mistake));
    }
    EXPECT_EQ(mistakes, std::vector<std::string>{});
    ++counts.mLayouts;
    for (std::size_t s = 0; s < layout.mStreets.size(); ++s) {
        const CityGrammar::Detail::Street& street = layout.mStreets[s];
        if (!street.mIsMainStreet) {
            continue;
        }
        for (const auto& [kind, line] :
             {std::pair{CityGrammar::Detail::LineKind::River, &layout.mRiver->mCentreLine},
              std::pair{CityGrammar::Detail::LineKind::Railway, &layout.mRailway->mCentreLine}}) {
            if (CountCrossings(street.mCentreLine, *line) == 0) {
                continue;
            }
            const bool passage = std::ranges::any_of(layout.mPassages, [&](const Passage& each) {
                return each.mStreet == s && each.mLine == kind;
            });
            EXPECT_TRUE(passage) << "Main Street " << s << " crosses line "
                                 << static_cast<int>(kind) << " without a Passage";
            ++(kind == CityGrammar::Detail::LineKind::River ? counts.mBridges
                                                            : counts.mRailwayPassages);
        }
    }
}

// The Layout of a finished village of `mainBuildings` and `seed`.
Layout MadeVillage(std::int64_t mainBuildings, std::uint64_t seed) {
    const CityGrammar::SettlementSettings settings{
        .mSeed = seed,
        .mPhases = {CityGrammar::PhaseSettings{.mEra = "Pre-industrial",
                                               .mMainBuildings = mainBuildings,
                                               .mDistrictKind = "village"}}};
    const std::vector<std::string_view> texts = BuiltInTexts();
    const Result<CityGrammar::Settlement> made =
        CityGrammar::MakeSettlement(settings, texts, nullptr, nullptr);
    EXPECT_TRUE(made.has_value());
    return made.has_value() ? CityGrammar::Detail::LayoutOf(*made) : Layout{};
}

// The village of 150 that the pictures show, by its seed, and the side of its river: two of its
// Main Streets cross the river, and one the railway.
constexpr std::uint64_t kPictureSeed = 14;
constexpr CompassSide kPictureSide = CompassSide::East;

// The village of 150 of the pictures with its river and railway taken over, its last Phase of
// `rank`.
Layout VillageWithLines(std::string_view rank) {
    FirstPhase phase = FirstPhaseOf(MadeVillage(150, kPictureSeed));
    phase.mLayout.mPhases.back().mRank = std::string(rank);
    const Result<RiverAndRailway> lines = LayRiverAndRailway(
        BesideVillage(phase, kPictureSeed, kPictureSide, CityGrammar::Detail::kWaterWidthM));
    EXPECT_TRUE(lines.has_value());
    if (lines.has_value()) {
        EXPECT_TRUE(CityGrammar::Detail::TakeOverLines(phase.mLayout, *lines));
    }
    return std::move(phase.mLayout);
}

// Whether `point` lies within `area`, less `insetM` on every side, to a micrometre.
bool Within(const CityGrammar::Point& point, const CityGrammar::PlanArea& area, double insetM) {
    constexpr double kSlackM = 1e-6;
    return point.mEast >= area.mEast + insetM - kSlackM &&
           point.mEast <= area.mEast + area.mWidthM - insetM + kSlackM &&
           point.mNorth >= area.mNorth + insetM - kSlackM &&
           point.mNorth <= area.mNorth + area.mHeightM - insetM + kSlackM;
}

} // namespace

TEST(LinesInLayout, AVillageOf150TakesOverItsRiverAndRailwayWithoutAMistake) {
    TakenOver counts;
    Layout layout = MadeVillage(150, kPictureSeed);
    const FirstPhase phase = FirstPhaseOf(layout);
    ASSERT_NO_FATAL_FAILURE(TakeOverAndCheck(
        layout, BesideVillage(phase, kPictureSeed, kPictureSide, CityGrammar::Detail::kWaterWidthM),
        counts));
    EXPECT_EQ(counts.mLayouts, 1U);
    EXPECT_GT(counts.mBridges, 0U);
    EXPECT_FALSE(layout.mPassages.empty());
    // Taking the same lines over again adds nothing.
    const Layout once = layout;
    const Result<RiverAndRailway> lines = LayRiverAndRailway(
        BesideVillage(phase, kPictureSeed, kPictureSide, CityGrammar::Detail::kWaterWidthM));
    ASSERT_TRUE(lines.has_value());
    ASSERT_TRUE(CityGrammar::Detail::TakeOverLines(layout, *lines));
    EXPECT_EQ(layout, once);
}

TEST(LinesInLayout, LinesLaidOutForABoroughLookLikeACitysInAVillage) {
    TakenOver counts;
    Layout layout = MadeVillage(150, kPictureSeed);
    const FirstPhase phase = FirstPhaseOf(layout);
    LinesInput input =
        BesideVillage(phase, kPictureSeed, kPictureSide, CityGrammar::Detail::kWaterWidthM);
    input.mBorough = true;
    ASSERT_NO_FATAL_FAILURE(TakeOverAndCheck(layout, input, counts));
    EXPECT_TRUE(layout.mLinesInBorough);
    EXPECT_TRUE(CityGrammar::Detail::LookOfLines(layout).mEmbankment);
}

TEST(LinesInLayout, VillagesOf150TakeOverTheirLinesOnEverySideAndAtEveryWidth) {
    TakenOver counts;
    for (std::uint64_t seed = 0; seed < kTakenOverSeeds; ++seed) {
        const FirstPhase phase = Grow("village", 150, Rank::Village, seed);
        for (const CompassSide side :
             {CompassSide::North, CompassSide::East, CompassSide::South, CompassSide::West}) {
            for (const double widthM : kTakenOverWidthsM) {
                SCOPED_TRACE(
                    std::format("seed {}, side {}, {} m", seed, static_cast<int>(side), widthM));
                Layout layout = phase.mLayout;
                ASSERT_NO_FATAL_FAILURE(
                    TakeOverAndCheck(layout, BesideVillage(phase, seed, side, widthM), counts));
            }
        }
    }
    std::printf("Main Streets cross the river %zu times and the railway %zu times in %zu "
                "Layouts.\n",
                counts.mBridges, counts.mRailwayPassages, counts.mLayouts);
    EXPECT_EQ(counts.mLayouts, kTakenOverSeeds * 4U * kTakenOverWidthsM.size());
    EXPECT_GT(counts.mBridges, kTakenOverSeeds);
    EXPECT_GT(counts.mRailwayPassages, kTakenOverSeeds / 2);
}

TEST(LinesInLayout, ThePlanShowsTheSameAreaWithTheLinesAndNothingReachesBeyondIt) {
    const Layout without = MadeVillage(150, kPictureSeed);
    const CityGrammar::Plan before = CityGrammar::Detail::DrawLayout(without);
    for (const std::string_view rank : {"village", "big_city"}) {
        SCOPED_TRACE(rank);
        Layout layout = VillageWithLines(rank);
        const CityGrammar::Plan plan = CityGrammar::Detail::DrawLayout(layout);
        EXPECT_EQ(plan.mArea, before.mArea);
        std::size_t shapes = 0;
        for (const CityGrammar::Shape& shape : plan.mShapes) {
            if (shape.mLayer != CityGrammar::PlanLayer::WaterAndRailway) {
                continue;
            }
            ++shapes;
            const double insetM =
                shape.mKind == CityGrammar::ShapeKind::Stroke ? shape.mWidthM / 2.0 : 0.0;
            for (const CityGrammar::Range& line : CityGrammar::Span(plan.mLines, shape.mLines)) {
                for (const CityGrammar::Point& point : CityGrammar::Span(plan.mPoints, line)) {
                    ASSERT_TRUE(Within(point, plan.mArea, insetM))
                        << point.mEast << ", " << point.mNorth;
                }
            }
        }
        // Bank, water, railway's land, tracks and bridges at least.
        EXPECT_GE(shapes, 5U);
        // Without the lines, the Plan is what it was.
        layout.mRiver.reset();
        layout.mRailway.reset();
        layout.mPassages.clear();
        layout.mPhases.back().mRank = without.mPhases.back().mRank;
        EXPECT_EQ(CityGrammar::Detail::DrawLayout(layout), before);
    }
}

TEST(LinesInLayout, TheLegendOfAVillageAndOfABigCityNamesWhatTheirPlansShow) {
    const auto names = [](const Layout& layout) {
        std::vector<std::string> lines;
        for (const CityGrammar::Detail::LegendLine& line :
             CityGrammar::Detail::LegendOf(layout, CityGrammar::Detail::PlanStyle::Coloured)) {
            lines.push_back(line.mName);
        }
        return lines;
    };
    const auto has = [](const std::vector<std::string>& lines, std::string_view name) {
        return std::ranges::find(lines, name) != lines.end();
    };
    const std::vector<std::string> village = names(VillageWithLines("village"));
    const std::vector<std::string> city = names(VillageWithLines("big_city"));
    const std::vector<std::string> without = names(MadeVillage(150, kPictureSeed));
    for (const std::string_view name :
         {"Bank", "Quay", "Land of the railway", "Embankment", "Track"}) {
        EXPECT_FALSE(has(without, name)) << name;
    }
    // In the order of the legend, each after Water, and Track among the lines.
    const auto after = [](const std::vector<std::string>& lines, std::string_view first,
                          std::string_view second) {
        return std::ranges::find(lines, first) < std::ranges::find(lines, second);
    };
    EXPECT_TRUE(has(village, "Water"));
    EXPECT_TRUE(has(village, "Bank"));
    EXPECT_FALSE(has(village, "Quay"));
    EXPECT_TRUE(has(village, "Land of the railway"));
    EXPECT_FALSE(has(village, "Embankment"));
    EXPECT_TRUE(has(village, "Track"));
    EXPECT_TRUE(after(village, "Water", "Bank"));
    EXPECT_TRUE(after(village, "Bank", "Land of the railway"));
    EXPECT_TRUE(after(village, "Footpath", "Track") || !has(village, "Footpath"));
    EXPECT_EQ(village.back(), "Track");

    EXPECT_TRUE(has(city, "Quay"));
    EXPECT_TRUE(has(city, "Land of the railway"));
    EXPECT_TRUE(has(city, "Embankment"));
    EXPECT_TRUE(has(city, "Track"));
    EXPECT_TRUE(after(city, "Water", "Quay"));
    EXPECT_TRUE(after(city, "Quay", "Land of the railway"));
    EXPECT_TRUE(after(city, "Land of the railway", "Embankment"));
    EXPECT_TRUE(after(city, "Embankment", "Tree"));
}

// Plans of the village of 150 before the lines, and with them at the Rank village and the Rank big
// city: `lines-in-layout-*.png` among the tests' pictures.
TEST(LinesInLayout, DrawsPlansOfAVillageWithItsRiverAndRailway) {
    const auto write = [](const Layout& layout, std::string_view name) {
        WritePng(CityGrammar::Detail::DrawLayout(layout, nullptr, {.mScaleBar = true}),
                 std::format("lines-in-layout-{}.png", name));
    };
    ASSERT_NO_FATAL_FAILURE(write(MadeVillage(150, kPictureSeed), "before"));
    ASSERT_NO_FATAL_FAILURE(write(VillageWithLines("village"), "village"));
    ASSERT_NO_FATAL_FAILURE(write(VillageWithLines("big_city"), "big-city"));
}

// The same input gives the same Layout with its lines and Passages, and the same Plan of them, in
// Debug and Release, on Linux and Windows (ADR 0001). The Layout is made by hand, so that only the
// lines and what this file's functions make of them change it.
TEST(LinesInLayout, TheSameInputGivesTheSameLayoutAndPlanOnEverySystem) {
    std::uint64_t hash = 0;
    for (const std::string_view rank : {"village", "big_city"}) {
        Layout layout;
        layout.mPhases.push_back({.mEra = "Pre-industrial", .mRank = std::string(rank)});
        layout.mDistricts.push_back({.mOutline = {SquareAround({}, 100.0)},
                                     .mEra = "Pre-industrial",
                                     .mDistrictKind = "village"});
        // Four streets leave the Centre, far enough to cross both lines.
        for (const GridPoint& end :
             {GridPoint{.mEast = MetresToGu(1500.0), .mNorth = MetresToGu(300.0)},
              GridPoint{.mEast = MetresToGu(-200.0), .mNorth = MetresToGu(1500.0)},
              GridPoint{.mEast = MetresToGu(-1500.0), .mNorth = MetresToGu(-450.0)},
              GridPoint{.mEast = MetresToGu(100.0), .mNorth = MetresToGu(-1500.0)}}) {
            layout.mStreets.push_back({.mCentreLine = {GridPoint{}, end},
                                       .mHalfWidthGu = MetresToGu(4.5),
                                       .mIsMainStreet = true});
        }
        const Result<RiverAndRailway> lines =
            LayRiverAndRailway({.mSeed = 42,
                                .mRiver = RiverSettings{},
                                .mRailway = RailwaySettings{},
                                .mKeepOut = {SquareAround({}, 100.0)}});
        ASSERT_TRUE(lines.has_value());
        ASSERT_TRUE(CityGrammar::Detail::TakeOverLines(layout, *lines));
        EXPECT_GE(layout.mPassages.size(), 4U);
        hash = Hash(hash, StreamId::Choice, CityGrammar::Detail::HashLayout(layout));
        const CityGrammar::Plan plan = CityGrammar::Detail::DrawLayout(layout);
        for (const CityGrammar::Point& point : plan.mPoints) {
            hash = Hash(hash, StreamId::Choice, std::bit_cast<std::uint64_t>(point.mEast),
                        std::bit_cast<std::uint64_t>(point.mNorth));
        }
        hash = Hash(hash, StreamId::Choice, plan.mShapes.size());
    }
    EXPECT_EQ(hash, 0xa259fc00fbbbe91bULL) << std::format("{:#x}", hash);
}
