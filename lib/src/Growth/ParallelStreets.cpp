#include "Growth/ParallelStreets.hpp"

#include "Basics/Assert.hpp"
#include "Basics/Logging.hpp"
#include "Geometry/Clipper.hpp"
#include "Geometry/Grid.hpp"
#include "Geometry/Rings.hpp"
#include "Growth/CentreForms.hpp"
#include "Growth/CentreLand.hpp"
#include "Growth/Directions.hpp"
#include "Growth/Growth.hpp"
#include "Growth/StreetNet.hpp"
#include "Layout/Layout.hpp"
#include "Layout/StreetLand.hpp"

#include <CityGrammar/Log.hpp>
#include <CityGrammar/Result.hpp>

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <utility>
#include <vector>

namespace CityGrammar::Detail {

namespace {

// How far the rows bow at most, as a share of their length, for the largest roll: the roll less a
// half, times kBowSpread, times kBowShare, as in the prototype.
constexpr double kBowShare = 0.28;
constexpr double kBowSpread = 0.5;
// How far a row lies off its place, and a cross street between the ends, for the largest roll, in
// metres, as in the prototype. A cross street moves at most a quarter of the distance between two.
constexpr double kRowShiftSpreadM = 1.5;
constexpr double kCrossShiftSpreadM = 10.0;
// How near a point of a row may come to one where a street meets it, in metres; a nearer one is
// left out. A lane at the end of the churchyard nearer a cross street than this doesn't fit.
constexpr double kNearRowPointM = 3.0;
// How often the market square and the churchyard are laid out again to come close to their
// areas, and how close, as a share of them.
constexpr std::size_t kFitRounds = 6;
constexpr double kFitShare = 0.002;

Unexpected Mistake(std::string message) {
    return Unexpected(Error{.mCode = ErrorCode::OutOfRange, .mMessage = std::move(message)});
}

// A Way of the half width `halfWidthGu` all along, built all along, with Main Buildings on both
// sides.
Way PlainWay(Path line, std::int64_t halfWidthGu, bool isMainStreet) {
    const std::size_t segments = line.size() - 1;
    return {.mLine = std::move(line),
            .mHalfWidthGuOfEachSegment = std::vector<std::int64_t>(segments, halfWidthGu),
            .mBuiltSegments = segments,
            .mIsMainStreet = isMainStreet};
}

// Where the market square starts and which way the churchyard follows it.
struct MarketPlace {
    // The index of the cross street it starts from.
    std::size_t mCrossStreet = 0;
    // +1 when the churchyard follows it towards the end of the rows where x grows, else -1.
    double mWay = 1.0;
};

// One size laid out.
struct Attempt {
    StreetNet mNet = {};
    GridPoint mCentre = {};
    Ring mMarketRing = {};
    Ring mChurchyardRing = {};
};

// The rows and cross streets of one size, in a frame of their own: x along the rows from their
// middle, in metres, and the row's index across them.
class RowFrame {
public:
    RowFrame(const ParallelValues& values, std::uint64_t seed, std::size_t phase, double factor)
        : mLengthM(kRowLengthM * factor),
          mAlong(PickDirection(RollOf(seed, phase, GrowthRoll::FormDirection), 12)),
          mAcross(LeftOf(mAlong)), mBowM((RollOf(seed, phase, GrowthRoll::RowsBow) - 0.5) *
                                         kBowSpread * kBowShare * mLengthM),
          mMainRow(values.mRows / 2) {
        const double middle = static_cast<double>(values.mRows - 1) / 2.0;
        for (std::size_t row = 0; row < values.mRows; ++row) {
            mRowAcrossM.push_back(
                ((static_cast<double>(row) - middle) * values.mRowDistanceM) +
                ((RollOf(seed, phase, GrowthRoll::RowShift, row) - 0.5) * kRowShiftSpreadM));
        }
        const auto gaps =
            static_cast<std::size_t>(std::max(1.0, std::round(mLengthM / values.mCrossStreetsM)));
        const double gapM = mLengthM / static_cast<double>(gaps);
        const double spreadM = std::min(kCrossShiftSpreadM, gapM / 2.0);
        for (std::size_t street = 0; street <= gaps; ++street) {
            double x = (-mLengthM / 2.0) + (static_cast<double>(street) * gapM);
            if (street > 0 && street < gaps) {
                x += (RollOf(seed, phase, GrowthRoll::CrossStreetShift, street) - 0.5) * spreadM;
            }
            mCrossM.push_back(x);
        }
        const auto steps =
            static_cast<std::size_t>(std::max(1.0, std::round(mLengthM / kRowStepM)));
        for (std::size_t step = 0; step <= steps; ++step) {
            mStepsM.push_back((-mLengthM / 2.0) +
                              (static_cast<double>(step) * mLengthM / static_cast<double>(steps)));
        }
    }

    // The point at `x` on row `row`, in metres.
    [[nodiscard]] PointM At(double x, std::size_t row) const {
        const double t = 2.0 * x / mLengthM;
        const double across = mRowAcrossM[row] + (mBowM * (1.0 - (t * t)));
        return Moved(Moved(PointM{}, mAlong, x), mAcross, across);
    }

    [[nodiscard]] double LengthM() const noexcept { return mLengthM; }
    [[nodiscard]] std::size_t MainRow() const noexcept { return mMainRow; }
    [[nodiscard]] const std::vector<double>& CrossM() const noexcept { return mCrossM; }

    // Where along the rows they have points: where the cross streets and `laneM` meet them, and
    // about every kRowStepM between, none nearer kNearRowPointM to one of the first.
    [[nodiscard]] std::vector<double> RowPointsM(double laneM) const {
        std::vector<double> needed = mCrossM;
        needed.push_back(laneM);
        std::vector<double> points = needed;
        for (const double x : mStepsM) {
            if (std::ranges::none_of(
                    needed, [&](double at) { return std::abs(at - x) < kNearRowPointM; })) {
                points.push_back(x);
            }
        }
        std::ranges::sort(points);
        return points;
    }

private:
    double mLengthM;
    Direction mAlong;
    Direction mAcross;
    double mBowM;
    std::size_t mMainRow;
    std::vector<double> mRowAcrossM;
    std::vector<double> mCrossM;
    std::vector<double> mStepsM;
};

class ParallelGrower {
public:
    ParallelGrower(const ParallelValues& values, std::uint64_t seed, std::size_t phase)
        : mValues(values), mSeed(seed), mPhase(phase),
          mMainGu(MetresToGu(values.mMainStreetWidthM / 2.0)),
          mLaneGu(MetresToGu(values.mLaneWidthM / 2.0)),
          mDepthM(values.mRowDistanceM - ((values.mMainStreetWidthM + values.mLaneWidthM) / 2.0)) {
        CITY_GRAMMAR_ASSERT(values.mRows >= 2 && mDepthM > 0.0,
                            "Parallel streets have at least two rows with land between them");
        const std::size_t mainRow = values.mRows / 2;
        const bool before = RollOf(seed, phase, GrowthRoll::MarketPlace, 0) < 0.5;
        // The row beside the Main Street that the market square lies against.
        const std::size_t side =
            (before || mainRow + 1 == values.mRows) ? mainRow - 1 : mainRow + 1;
        mStrip = std::min(mainRow, side);
        mFirstWay = RollOf(seed, phase, GrowthRoll::MarketPlace, 1) < 0.5 ? 1.0 : -1.0;
    }

    [[nodiscard]] bool ClipperFailed() const noexcept { return mClipperFailed; }

    // What the size `factor` lays out, or none when it doesn't fit. Sets mClipperFailed when
    // Clipper2 failed.
    std::optional<ParallelLand> TrySize(double factor) {
        const RowFrame frame(mValues, mSeed, mPhase, factor);
        // The cross streets nearest the middle first.
        std::vector<std::size_t> order(frame.CrossM().size());
        for (std::size_t i = 0; i < order.size(); ++i) {
            order[i] = i;
        }
        std::ranges::stable_sort(order, [&](std::size_t a, std::size_t b) {
            return std::abs(frame.CrossM()[a]) < std::abs(frame.CrossM()[b]);
        });
        for (const std::size_t crossStreet : order) {
            for (const double way : {mFirstWay, -mFirstWay}) {
                std::optional<ParallelLand> land =
                    TryPlace(frame, {.mCrossStreet = crossStreet, .mWay = way}, factor);
                if (land.has_value() || mClipperFailed) {
                    return land;
                }
            }
        }
        return std::nullopt;
    }

private:
    // The size laid out with the market square at `place`, its length fitted to its area and the
    // churchyard's to its own; none when it doesn't fit.
    std::optional<ParallelLand> TryPlace(const RowFrame& frame, const MarketPlace& place,
                                         double factor) {
        const double laneM = GuToMetres(mLaneGu);
        double marketM = (mValues.mMarketSquareM / mDepthM) + laneM;
        const double churchyardSquareM = mValues.mChurchyardSquareM.value_or(0.0);
        double churchyardM =
            mValues.mChurchyardSquareM.has_value() ? (churchyardSquareM / mDepthM) + laneM : 0.0;
        ParallelLand land;
        for (std::size_t round = 0; round < kFitRounds; ++round) {
            const std::optional<Attempt> attempt = Lay(frame, place, marketM, churchyardM);
            if (!attempt.has_value()) {
                return std::nullopt;
            }
            std::optional<ParallelLand> laid = Land(*attempt, factor);
            if (!laid.has_value()) {
                mClipperFailed = true;
                return std::nullopt;
            }
            land = std::move(*laid);
            const double marketOffM =
                mValues.mMarketSquareM -
                TwiceAreaToSquareMetres(TwiceAreaSquareGu(land.mMarketSquare));
            const double churchyardOffM =
                mValues.mChurchyardSquareM.has_value()
                    ? churchyardSquareM -
                          TwiceAreaToSquareMetres(TwiceAreaSquareGu(land.mChurchyard))
                    : 0.0;
            const bool churchyardFits = !mValues.mChurchyardSquareM.has_value() ||
                                        std::abs(churchyardOffM) < churchyardSquareM * kFitShare;
            if (std::abs(marketOffM) < mValues.mMarketSquareM * kFitShare && churchyardFits) {
                break;
            }
            marketM += marketOffM / mDepthM;
            churchyardM += churchyardOffM / mDepthM;
        }
        if (land.mMarketSquare.empty() ||
            (mValues.mChurchyardSquareM.has_value() && land.mChurchyard.empty())) {
            return std::nullopt;
        }
        const std::array<const Rings*, 2> amenities = {&land.mMarketSquare, &land.mChurchyard};
        const std::optional<bool> blocksFit = BlocksFit(land.mStreets, land.mOutline, amenities);
        if (!blocksFit.has_value()) {
            mClipperFailed = true;
            return std::nullopt;
        }
        if (!*blocksFit || land.mOutline.empty()) {
            return std::nullopt;
        }
        return land;
    }

    // The streets, the market square's ring and the churchyard's, with the market square
    // `marketM` long from the cross street of `place` and the churchyard `churchyardM` long after
    // it, both along the rows; none when they don't fit.
    [[nodiscard]] std::optional<Attempt> Lay(const RowFrame& frame, const MarketPlace& place,
                                             double marketM, double churchyardM) const {
        const std::vector<double>& crossM = frame.CrossM();
        const double startM = crossM[place.mCrossStreet];
        const double betweenM = startM + (place.mWay * marketM);
        const double endM = betweenM + (place.mWay * churchyardM);
        const double halfM = frame.LengthM() / 2.0;
        if (std::abs(endM) > halfM - kCrossStreetsApartM) {
            return std::nullopt;
        }
        if (std::ranges::any_of(crossM,
                                [&](double x) { return std::abs(x - endM) < kNearRowPointM; })) {
            return std::nullopt;
        }
        const double lowM = std::min(startM, endM);
        const double highM = std::max(startM, endM);
        const auto inStrip = [&](std::size_t street) {
            const double x = crossM[street];
            if (street == place.mCrossStreet) {
                return true;
            }
            return !(x > lowM && x < highM) && std::abs(x - endM) >= kCrossStreetsApartM;
        };
        const std::vector<double> rowPointsM = frame.RowPointsM(endM);
        const std::size_t rows = mValues.mRows;
        const std::size_t mainRow = frame.MainRow();

        Attempt attempt;
        StreetNet& net = attempt.mNet;
        const auto rowLine = [&](std::size_t row) {
            Path line;
            for (const double x : rowPointsM) {
                line.push_back(ToGrid(frame.At(x, row)));
            }
            return line;
        };
        // The Main Street, then the roads through the fields it runs on as.
        const Path mainLine = rowLine(mainRow);
        if (!net.TryAdd(PlainWay(mainLine, mMainGu, true), {})) {
            return std::nullopt;
        }
        for (const bool atStart : {true, false}) {
            const GridPoint& end = atStart ? mainLine.front() : mainLine.back();
            const GridPoint& before = atStart ? mainLine[1] : mainLine[mainLine.size() - 2];
            const Direction out = DirectionFrom(ToMetres(before), ToMetres(end));
            Way road =
                PlainWay({end, ToGrid(Moved(ToMetres(end), out, kFieldRoadM))}, mMainGu, true);
            road.mBuiltSegments = 0;
            if (!net.TryAdd(std::move(road), {})) {
                return std::nullopt;
            }
        }
        for (std::size_t row = 0; row < rows; ++row) {
            if (row != mainRow && !net.TryAdd(PlainWay(rowLine(row), mLaneGu, false), {})) {
                return std::nullopt;
            }
        }
        // Each cross street, as one street for each run of strips it crosses.
        for (std::size_t street = 0; street < crossM.size(); ++street) {
            Path run;
            for (std::size_t row = 0; row < rows; ++row) {
                run.push_back(ToGrid(frame.At(crossM[street], row)));
                const bool cut = row + 1 == rows || (row == mStrip && !inStrip(street));
                if (cut) {
                    if (run.size() >= 2 && !net.TryAdd(PlainWay(run, mLaneGu, false), {})) {
                        return std::nullopt;
                    }
                    run.clear();
                }
            }
        }
        // The lane that closes the churchyard, or the market square without one.
        const Path lane = {ToGrid(frame.At(endM, mStrip)), ToGrid(frame.At(endM, mStrip + 1))};
        if (!net.TryAdd(PlainWay(lane, mLaneGu, false), {})) {
            return std::nullopt;
        }

        attempt.mMarketRing = Between(frame, rowPointsM, startM, betweenM);
        if (churchyardM > 0.0) {
            attempt.mChurchyardRing = Between(frame, rowPointsM, betweenM, endM);
        }
        const double middleM = (startM + betweenM) / 2.0;
        const PointM a = frame.At(middleM, mStrip);
        const PointM b = frame.At(middleM, mStrip + 1);
        attempt.mCentre = ToGrid(
            {.mEastM = (a.mEastM + b.mEastM) / 2.0, .mNorthM = (a.mNorthM + b.mNorthM) / 2.0});
        return attempt;
    }

    // The ring between the centre lines of the two rows of the market square's strip, from `fromM`
    // to `toM` along them, through the rows' points between.
    [[nodiscard]] Ring Between(const RowFrame& frame, std::span<const double> rowPointsM,
                               double fromM, double toM) const {
        const double lowM = std::min(fromM, toM);
        const double highM = std::max(fromM, toM);
        std::vector<double> along = {lowM};
        for (const double x : rowPointsM) {
            if (x > lowM + kNearRowPointM && x < highM - kNearRowPointM) {
                along.push_back(x);
            }
        }
        along.push_back(highM);
        Ring ring;
        for (const double x : along) {
            ring.push_back(ToGrid(frame.At(x, mStrip)));
        }
        for (auto x = along.rbegin(); x != along.rend(); ++x) {
            ring.push_back(ToGrid(frame.At(*x, mStrip + 1)));
        }
        return ring;
    }

    // What `attempt` lays out besides its streets, at `factor`; none when Clipper2 failed.
    [[nodiscard]] std::optional<ParallelLand> Land(const Attempt& attempt, double factor) const {
        ParallelLand land{.mCentre = attempt.mCentre,
                          .mStreets = attempt.mNet.Streets(),
                          .mFactor = factor,
                          .mStreetFrontM = attempt.mNet.FrontM()};
        const std::optional<Rings> streetLand = StreetLand(land.mStreets);
        if (!streetLand) {
            return std::nullopt;
        }
        const auto between = [&](const Ring& ring) {
            return Largest(BooleanAreas(BooleanOperation::Difference,
                                        std::span<const Ring>(&ring, 1), *streetLand));
        };
        std::optional<Rings> square = between(attempt.mMarketRing);
        if (!square) {
            return std::nullopt;
        }
        land.mMarketSquare = std::move(*square);
        if (!attempt.mChurchyardRing.empty()) {
            std::optional<Rings> churchyard = between(attempt.mChurchyardRing);
            if (!churchyard) {
                return std::nullopt;
            }
            land.mChurchyard = std::move(*churchyard);
        }
        std::optional<Rings> outline = Outline(attempt.mNet);
        if (!outline) {
            return std::nullopt;
        }
        land.mOutline = std::move(*outline);
        return land;
    }

    // The District's outline, as GrowParallelStreets says; none when Clipper2 failed.
    [[nodiscard]] std::optional<Rings> Outline(const StreetNet& net) const {
        const std::int64_t depthGu = MetresToGu(kPlannedOutlineDepthM);
        // The rows come first, the Main Street and its roads through the fields among them, and
        // reach beyond their ends. The cross streets and the lane end at the rows' edges, so that
        // their ends don't stick out where the rows bow.
        const std::size_t rowWays = mValues.mRows + 2;
        struct Group {
            std::vector<Path> mPaths;
            std::int64_t mHalfWidthGu;
            PathCap mCap;
        };
        std::array<Group, 3> groups = {{{{}, mMainGu, PathCap::Square},
                                        {{}, mLaneGu, PathCap::Square},
                                        {{}, mLaneGu, PathCap::Butt}}};
        const std::vector<Way>& ways = net.Ways();
        for (std::size_t i = 0; i < ways.size(); ++i) {
            const Way& way = ways[i];
            if (way.mBuiltSegments == 0) {
                continue;
            }
            const std::size_t group = i >= rowWays ? 2 : (way.mIsMainStreet ? 0 : 1);
            groups[group].mPaths.emplace_back(
                way.mLine.begin(),
                way.mLine.begin() + static_cast<std::ptrdiff_t>(way.mBuiltSegments + 1));
        }
        std::optional<Rings> covered = Rings{};
        for (const Group& group : groups) {
            const std::optional<Rings> widened = WidenPaths(
                group.mPaths, group.mHalfWidthGu + depthGu, OffsetJoin::Mitre, group.mCap);
            if (!widened) {
                return std::nullopt;
            }
            covered = Boolean(BooleanOperation::Union, *covered, *widened);
            if (!covered) {
                return std::nullopt;
            }
        }
        const std::int64_t closingGu = MetresToGu(kOutlineClosingM);
        const std::optional<Rings> grown = OffsetRings(*covered, closingGu, OffsetJoin::Mitre);
        if (!grown) {
            return std::nullopt;
        }
        const std::optional<Rings> closed = OffsetRings(*grown, -closingGu, OffsetJoin::Mitre);
        if (!closed) {
            return std::nullopt;
        }
        return Largest(BooleanAreas(BooleanOperation::Union, *closed, {}));
    }

    const ParallelValues& mValues;
    std::uint64_t mSeed;
    std::size_t mPhase;
    std::int64_t mMainGu;
    std::int64_t mLaneGu;
    // How deep the land between two rows is, between the edges of their streets, in metres.
    double mDepthM;
    // The strip between rows mStrip and mStrip + 1, where the market square lies.
    std::size_t mStrip = 0;
    // The way the churchyard follows the market square that is tried first.
    double mFirstWay = 1.0;
    bool mClipperFailed = false;
};

} // namespace

Result<ParallelLand> GrowParallelStreets(const ParallelValues& values, std::uint64_t seed,
                                         std::size_t phase, LogSink* logSink,
                                         const std::atomic<bool>* stop) {
    ParallelGrower grower(values, seed, phase);
    const auto sizes =
        static_cast<std::size_t>(std::round((kLargestSize - kSmallestSize) / kSizeStep));
    std::optional<ParallelLand> best;
    double bestOffM = 0.0;
    for (std::size_t size = 0; size <= sizes; ++size) {
        if (best.has_value() && stop != nullptr && stop->load(std::memory_order_relaxed)) {
            break;
        }
        const double factor = kSmallestSize + (static_cast<double>(size) * kSizeStep);
        std::optional<ParallelLand> land = grower.TrySize(factor);
        if (grower.ClipperFailed()) {
            Log(logSink, LogLevel::Error, LogSource::Settlement,
                "The land of the first Phase could not be worked out, so Growth made nothing.");
            return Mistake("Growth could not work out the land of the first Phase");
        }
        if (!land.has_value()) {
            continue;
        }
        const double offM = std::abs(land->mStreetFrontM - values.mTargetFrontM);
        if (!best.has_value() || offM < bestOffM) {
            best = std::move(land);
            bestOffM = offM;
        }
    }
    if (!best.has_value()) {
        return Mistake("Growth found no size whose parallel streets, market square and churchyard "
                       "fit together");
    }
    return std::move(*best);
}

} // namespace CityGrammar::Detail
