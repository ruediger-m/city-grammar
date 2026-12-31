#include "Growth/Growth.hpp"

#include "Basics/Assert.hpp"
#include "Basics/Logging.hpp"
#include "Basics/Stop.hpp"
#include "Geometry/Clipper.hpp"
#include "Geometry/Grid.hpp"
#include "Geometry/Int128.hpp"
#include "Geometry/Polygon.hpp"
#include "Geometry/Rings.hpp"
#include "Growth/CentreForms.hpp"
#include "Growth/CentreLand.hpp"
#include "Growth/Directions.hpp"
#include "Growth/GrownLanes.hpp"
#include "Growth/LanesPhase.hpp"
#include "Growth/ParallelStreets.hpp"
#include "Growth/Phases.hpp"
#include "Growth/RiverAndRailway.hpp"
#include "Growth/RiverBank.hpp"
#include "Growth/StreetsValues.hpp"
#include "Layout/Layout.hpp"
#include "Layout/StreetLand.hpp"
#include "Rules/Evaluation.hpp"
#include "Rules/Facts.hpp"
#include "Rules/Notation.hpp"
#include "Rules/RuleFile.hpp"

#include <CityGrammar/Log.hpp>
#include <CityGrammar/Result.hpp>

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <format>
#include <functional>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

namespace CityGrammar::Detail {

namespace {

// The pond: how many points of the green's middle it lies from the Centre, and its half length
// and half width, each the least and how much more it can be, in metres.
constexpr std::size_t kPondFromCentre = 3;
constexpr double kPondHalfLengthM = 13.0;
constexpr double kPondHalfLengthSpreadM = 3.0;
constexpr double kPondHalfWidthM = 7.0;
constexpr double kPondHalfWidthSpreadM = 2.0;

// The largest `lane` and `junctions` that Growth reads, in metres: far beyond any street, and
// small enough that lanes laid out from them stay well inside the grid limit.
constexpr double kLargestLaneValueM = 2048.0;

// The most rows of `parallel_streets` that Growth reads.
constexpr double kMostRows = 12.0;

Unexpected Mistake(std::string message) {
    return Unexpected(Error{.mCode = ErrorCode::OutOfRange, .mMessage = std::move(message)});
}

// What Growth reads from the Rule File.
struct GrowthValues {
    CentreForm mForm = CentreForm::Road;
    double mStreetWidthM = 0.0;
    double mAskedFrontM = 0.0;
    std::optional<double> mChurchyardSquareM = std::nullopt;
    // What lanes need, for a Phase with lanes.
    std::optional<LanesValues> mLanes = std::nullopt;
    // What parallel streets need, for a Phase with `parallel_streets`.
    std::optional<ParallelValues> mParallel = std::nullopt;
};

// The area of the `church` at the Centre of `kind`, none when it has none there or its `when`
// doesn't hold, or the mistake GrowFirstPhase returns.
Result<std::optional<double>> ChurchyardArea(const DistrictKind& kind, ValueReader& reader) {
    for (const AmenityDefinition& amenity : kind.mAmenities) {
        if (amenity.mKind != AmenityKind::Church || amenity.mWhere.mValue != AmenityWhere::Centre) {
            continue;
        }
        if (amenity.mWhen.has_value() && reader.Holds(amenity.mWhen->mValue) != true) {
            continue;
        }
        const std::optional<double> areaSquareM = reader.Calculate(amenity.mAreaSquareM, "area");
        if (!areaSquareM.has_value() || !(*areaSquareM > 0.0) ||
            !MetresFitGrid(std::sqrt(*areaSquareM))) {
            return Mistake(std::format("The {} of the District Kind {} gives no area above 0",
                                       amenity.mName, kind.mName));
        }
        return areaSquareM;
    }
    return std::optional<double>();
}

// The number that `key` of the streets of `kind` gives, none when it lacks the key, or the mistake
// GrowFirstPhase returns when it gives no number from `lowest` to `highest`, or one of 0 when
// `aboveLowest` is set.
Result<std::optional<double>> StreetsNumber(const DistrictKind& kind, ValueReader& reader,
                                            std::string_view key, double lowest, double highest,
                                            bool aboveLowest) {
    const Cases<Value>* cases = CasesOf(kind.mStreets, key);
    if (cases == nullptr) {
        return std::optional<double>();
    }
    const std::optional<NumberOrWord> result = reader.ResultOf(*cases, key);
    const double* number = result.has_value() ? std::get_if<double>(&*result) : nullptr;
    if (number == nullptr || *number < lowest || *number > highest ||
        (aboveLowest && !(*number > lowest))) {
        return Mistake(std::format("The {} of the streets of the District Kind {} gives no number "
                                   "{} {} up to {}",
                                   key, kind.mName, aboveLowest ? "above" : "from", lowest,
                                   highest));
    }
    return std::optional<double>(*number);
}

// The size of the market square at the Centre of `kind`, or the mistake GrowFirstPhase returns,
// which says that `needs`, such as the form market, needs one.
Result<MarketSquareSize> MarketSquare(const DistrictKind& kind, ValueReader& reader,
                                      std::string_view needs) {
    for (const AmenityDefinition& amenity : kind.mAmenities) {
        if (amenity.mKind != AmenityKind::MarketSquare ||
            amenity.mWhere.mValue != AmenityWhere::Centre) {
            continue;
        }
        const std::optional<double> areaSquareM = reader.Calculate(amenity.mAreaSquareM, "area");
        if (!areaSquareM.has_value() || !(*areaSquareM > 0.0) ||
            !MetresFitGrid(std::sqrt(*areaSquareM))) {
            return Mistake(std::format("The {} of the District Kind {} gives no area above 0",
                                       amenity.mName, kind.mName));
        }
        const std::optional<double> lengthM = amenity.mLengthM.empty()
                                                  ? std::optional<double>(kMarketSquareLengthM)
                                                  : reader.Calculate(amenity.mLengthM, "length");
        const std::optional<double> widthM = amenity.mWidthM.empty()
                                                 ? std::optional<double>(kMarketSquareWidthM)
                                                 : reader.Calculate(amenity.mWidthM, "width");
        if (!lengthM.has_value() || !widthM.has_value() || !(*lengthM > 0.0) || !(*widthM > 0.0)) {
            return Mistake(std::format("The {} of the District Kind {} gives no length and width "
                                       "above 0",
                                       amenity.mName, kind.mName));
        }
        return MarketSquareSize{.mAreaSquareM = *areaSquareM,
                                .mLengthM = std::max(*lengthM, *widthM),
                                .mWidthM = std::min(*lengthM, *widthM)};
    }
    return Mistake(std::format("The District Kind {} has {}, but no market_square at the Centre",
                               kind.mName, needs));
}

// What a Phase with parallel streets reads from the streets and Amenities of `kind`, besides the
// width of the Main Street, which `values` holds, or the mistake GrowFirstPhase returns.
Result<ParallelValues> ReadParallelValues(const DistrictKind& kind, ValueReader& reader,
                                          const GrowthValues& values) {
    ParallelValues parallel{.mMainStreetWidthM = values.mStreetWidthM,
                            .mTargetFrontM = values.mAskedFrontM,
                            .mChurchyardSquareM = values.mChurchyardSquareM};
    double rows = 0.0;
    struct Read {
        std::string_view mKey;
        double mLowest;
        double mHighest;
        bool mAboveLowest;
        double* mInto;
    };
    const std::array<Read, 4> reads = {{
        {"rows", 2.0, kMostRows, false, &rows},
        {"row_distance", 0.0, kLargestLaneValueM, true, &parallel.mRowDistanceM},
        {"cross_streets", 0.0, kLargestLaneValueM, true, &parallel.mCrossStreetsM},
        {"lane", 0.0, kLargestLaneValueM, true, &parallel.mLaneWidthM},
    }};
    for (const Read& read : reads) {
        const Result<std::optional<double>> number =
            StreetsNumber(kind, reader, read.mKey, read.mLowest, read.mHighest, read.mAboveLowest);
        if (!number.has_value()) {
            return Unexpected(number.error());
        }
        if (!number.value().has_value()) {
            return Mistake(
                std::format("The streets of the District Kind {} lack {}", kind.mName, read.mKey));
        }
        *read.mInto = *number.value();
    }
    if (rows != std::floor(rows)) {
        return Mistake(std::format("The rows of the streets of the District Kind {} give no whole "
                                   "number",
                                   kind.mName));
    }
    parallel.mRows = static_cast<std::size_t>(rows);
    if (!(parallel.mRowDistanceM > (parallel.mMainStreetWidthM + parallel.mLaneWidthM) / 2.0)) {
        return Mistake(std::format("The row_distance of the streets of the District Kind {} leaves "
                                   "no land between the rows: it is at most half of main_street "
                                   "and lane together",
                                   kind.mName));
    }
    const Result<MarketSquareSize> square =
        MarketSquare(kind, reader, "the streets parallel_streets");
    if (!square.has_value()) {
        return Unexpected(square.error());
    }
    parallel.mMarketSquareM = square.value().mAreaSquareM;
    return parallel;
}

// What a Phase with lanes reads from the streets and Amenities of `kind`, or the mistake
// GrowFirstPhase returns.
Result<LanesValues> ReadLanesValues(const DistrictKind& kind, ValueReader& reader,
                                    const GrowthValues& values, std::int64_t mainBuildings) {
    if (StreetTechnique(kind, reader) != "grown_lanes") {
        return Mistake(std::format("The first Phase asks for {} Main Buildings of the form {}, but "
                                   "Growth lays out more than {}, and the form market, only with "
                                   "the streets grown_lanes, which the District Kind {} lacks",
                                   mainBuildings,
                                   values.mForm == CentreForm::Market ? "market" : "crossing",
                                   kMostMainBuildingsWithoutLanes, kind.mName));
    }
    if (values.mForm != CentreForm::Crossing && values.mForm != CentreForm::Market) {
        return Mistake(std::format("The first Phase asks for {} Main Buildings, but Growth lays "
                                   "out lanes only round the forms crossing and market",
                                   mainBuildings));
    }
    if (mainBuildings > kMostMainBuildingsWithLanes) {
        return Mistake(std::format("The first Phase asks for {} Main Buildings, but Growth lays "
                                   "out lanes for up to {}",
                                   mainBuildings, kMostMainBuildingsWithLanes));
    }
    LanesValues lanes{.mForm = values.mForm,
                      .mStreetWidthM = values.mStreetWidthM,
                      .mChurchyardSquareM = values.mChurchyardSquareM};
    lanes.mLanes.mTargetFrontM = values.mAskedFrontM;
    struct Read {
        std::string_view mKey;
        double mHighest;
        bool mRequired;
        double* mInto;
        double mScale;
    };
    const std::array<Read, 4> reads = {{
        {"lane", kLargestLaneValueM, true, &lanes.mLanes.mWidthM, 1.0},
        {"junctions", kLargestLaneValueM, true, &lanes.mLanes.mJunctionsM, 1.0},
        {"follow_centre", 100.0, false, &lanes.mLanes.mFollowCentre, 0.01},
        {"dead_ends", 100.0, false, &lanes.mLanes.mDeadEnds, 0.01},
    }};
    for (const Read& read : reads) {
        const Result<std::optional<double>> number =
            StreetsNumber(kind, reader, read.mKey, 0.0, read.mHighest, read.mRequired);
        if (!number.has_value()) {
            return Unexpected(number.error());
        }
        if (!number.value().has_value() && read.mRequired) {
            return Mistake(
                std::format("The streets of the District Kind {} lack {}", kind.mName, read.mKey));
        }
        *read.mInto = number.value().value_or(0.0) * read.mScale;
    }
    if (values.mForm == CentreForm::Market) {
        const Result<MarketSquareSize> square = MarketSquare(kind, reader, "the form market");
        if (!square.has_value()) {
            return Unexpected(square.error());
        }
        lanes.mSquare = square.value();
    }
    return lanes;
}

// The values that Growth reads for `phase` from `file`, or the mistake GrowFirstPhase returns.
Result<GrowthValues> ReadValues(const ResolvedPhase& phase, const RuleFile& file,
                                std::uint64_t seed, const Place& place) {
    const DistrictKind& kind = file.mDistrictKinds[phase.mDistrictKind];
    if (!kind.mMainBuildingsFit.has_value() ||
        kind.mMainBuildingsFit->mPer != MainBuildingsPer::HundredMetresOfStreetFront) {
        return Mistake(
            std::format("The District Kind {} doesn't say how many Main Buildings fit on "
                        "100 m of street front: it has no main_buildings_per_100_m",
                        kind.mName));
    }
    ValueReader reader(file, phase.mDistrictKind, seed,
                       EverywhereFacts(phase.mRank, phase.mRegion,
                                       static_cast<double>(phase.mMainBuildings),
                                       static_cast<double>(phase.mSettlementMainBuildings)),
                       place);
    GrowthValues values;
    const bool parallel = StreetTechnique(kind, reader) == "parallel_streets";
    if (!parallel) {
        const Cases<Value>* centre = CasesOf(kind.mStreets, "centre");
        if (centre == nullptr) {
            return Mistake(
                std::format("The streets of the District Kind {} lack centre", kind.mName));
        }
        const std::optional<NumberOrWord> form = reader.ResultOf(*centre, "centre");
        const std::string* word = form.has_value() ? std::get_if<std::string>(&*form) : nullptr;
        const std::optional<CentreForm> found =
            word != nullptr ? FindCentreForm(*word) : std::optional<CentreForm>();
        if (!found.has_value()) {
            return Mistake(std::format(
                "The centre of the streets of the District Kind {} gives {}, but Growth builds "
                "only the forms green, road, crossing and market",
                kind.mName, word != nullptr ? *word : std::string("no word")));
        }
        values.mForm = *found;
    }
    const Result<double> widthM = MainStreetWidth(kind, reader);
    if (!widthM.has_value()) {
        return Unexpected(widthM.error());
    }
    values.mStreetWidthM = widthM.value();
    values.mAskedFrontM =
        static_cast<double>(phase.mMainBuildings) / kind.mMainBuildingsFit->mCount.mValue * 100.0;
    Result<std::optional<double>> churchyard = ChurchyardArea(kind, reader);
    if (!churchyard.has_value()) {
        return Unexpected(std::move(churchyard).error());
    }
    values.mChurchyardSquareM = churchyard.value();
    if (parallel) {
        Result<ParallelValues> read = ReadParallelValues(kind, reader, values);
        if (!read.has_value()) {
            return Unexpected(std::move(read).error());
        }
        values.mParallel = std::move(read).value();
    } else if (values.mForm == CentreForm::Market ||
               phase.mMainBuildings > kMostMainBuildingsWithoutLanes) {
        Result<LanesValues> lanes = ReadLanesValues(kind, reader, values, phase.mMainBuildings);
        if (!lanes.has_value()) {
            return Unexpected(std::move(lanes).error());
        }
        values.mLanes = std::move(lanes).value();
    }
    return values;
}

// What Growth lays out besides the streets.
struct CentreLand {
    Rings mGreen = {};
    Rings mChurchyard = {};
    Rings mPond = {};
    Rings mOutline = {};
};

// Lays out the green, its churchyard and its pond. False when Clipper2 failed.
bool LayOutGreen(const GreenSketch& green, const std::optional<Churchyard>& churchyard,
                 const Rings& streetLand, std::uint64_t seed, std::size_t phase, CentreLand& land) {
    const std::optional<Rings> greenLand =
        Largest(BooleanAreas(BooleanOperation::Difference,
                             std::span<const Ring>(&green.mBetweenStreets, 1), streetLand));
    if (!greenLand) {
        return false;
    }
    land.mGreen = *greenLand;
    if (greenLand->empty()) {
        return true;
    }
    const std::vector<PointM>& middle = green.mMiddle;
    if (churchyard.has_value()) {
        const std::optional<Rings> inside =
            OffsetRings(*greenLand, -MetresToGu(kChurchyardInGreenM), OffsetJoin::Mitre);
        if (!inside) {
            return false;
        }
        // Along the green, the way that faces east rather than west, as in the prototype.
        Direction along = DirectionFrom(middle[green.mCentre - 1], middle[green.mCentre + 1]);
        if (along.mEast < 0.0) {
            along = Opposite(along);
        }
        const std::optional<Rings> fitted =
            churchyard->Fit(middle[green.mCentre], along, [&](const Ring& ring) {
                return Largest(BooleanAreas(BooleanOperation::Intersection,
                                            std::span<const Ring>(&ring, 1), *inside));
            });
        if (!fitted) {
            return false;
        }
        land.mChurchyard = *fitted;
        if (!land.mChurchyard.empty()) {
            const std::optional<Rings> rest =
                Largest(BooleanAreas(BooleanOperation::Difference, *greenLand, land.mChurchyard));
            if (!rest) {
                return false;
            }
            land.mGreen = *rest;
        }
    }

    // The pond lies along the green, a few points of its middle from the Centre.
    const std::size_t at = green.mCentre + kPondFromCentre;
    const Direction along = DirectionFrom(middle[at], middle[at + 1]);
    std::optional<Rings> room =
        OffsetRings(*greenLand, -MetresToGu(kPondInGreenM), OffsetJoin::Mitre);
    if (!room) {
        return false;
    }
    if (!land.mChurchyard.empty()) {
        const std::optional<Rings> away =
            OffsetRings(land.mChurchyard, MetresToGu(kPondInGreenM), OffsetJoin::Mitre);
        if (!away) {
            return false;
        }
        room = Boolean(BooleanOperation::Difference, *room, *away);
        if (!room) {
            return false;
        }
    }
    const Ring pond = Oval(
        middle[at], along,
        [&](std::size_t corner) {
            return kPondHalfLengthM +
                   (kPondHalfLengthSpreadM * RollOf(seed, phase, GrowthRoll::PondLength, corner));
        },
        [&](std::size_t corner) {
            return kPondHalfWidthM +
                   (kPondHalfWidthSpreadM * RollOf(seed, phase, GrowthRoll::PondWidth, corner));
        });
    const std::optional<Rings> water = Largest(
        BooleanAreas(BooleanOperation::Intersection, std::span<const Ring>(&pond, 1), *room));
    if (!water) {
        return false;
    }
    land.mPond = *water;
    return true;
}

// The District's outline round the built Main Streets and the churchyard, as GrowFirstPhase says;
// std::nullopt when Clipper2 failed.
std::optional<Rings> Outline(const CentreSketch& sketch, std::int64_t halfWidthGu,
                             const Rings& churchyard) {
    std::vector<Path> built;
    for (const SketchedStreet& street : sketch.mStreets) {
        if (street.mBuiltPoints >= 2) {
            built.emplace_back(street.mCentreLine.begin(),
                               street.mCentreLine.begin() +
                                   static_cast<std::ptrdiff_t>(street.mBuiltPoints));
        }
    }
    std::optional<Rings> covered = WidenPaths(built, halfWidthGu + MetresToGu(kOutlineDepthM),
                                              OffsetJoin::Mitre, PathCap::Square);
    if (!covered) {
        return std::nullopt;
    }
    if (!churchyard.empty()) {
        const std::optional<Rings> beyond =
            OffsetRings(churchyard, MetresToGu(kOutlineBeyondChurchyardM), OffsetJoin::Mitre);
        if (!beyond) {
            return std::nullopt;
        }
        covered = Boolean(BooleanOperation::Union, *covered, *beyond);
        if (!covered) {
            return std::nullopt;
        }
    }
    return CloseOutline(*covered);
}

// Lays out the land of `sketch` besides its streets; std::nullopt when Clipper2 failed.
std::optional<CentreLand> LayOut(const CentreSketch& sketch, const GrowthValues& values,
                                 std::span<const Street> streets, std::uint64_t seed,
                                 std::size_t phase, LogSink* logSink) {
    const std::optional<Rings> streetLand = StreetLand(streets);
    if (!streetLand) {
        return std::nullopt;
    }
    CentreLand land;
    std::optional<Churchyard> churchyard;
    if (values.mChurchyardSquareM.has_value()) {
        churchyard.emplace(seed, phase, *values.mChurchyardSquareM,
                           sketch.mGreen.has_value() ? kChurchyardLongOnGreen
                                                     : kChurchyardLongBeside);
    }
    if (sketch.mGreen.has_value()) {
        if (!LayOutGreen(*sketch.mGreen, churchyard, *streetLand, seed, phase, land)) {
            return std::nullopt;
        }
    } else if (churchyard.has_value()) {
        std::optional<Rings> beside =
            ChurchyardBeside(sketch, *churchyard, *streetLand, seed, phase);
        if (!beside) {
            return std::nullopt;
        }
        land.mChurchyard = std::move(*beside);
    }
    if (churchyard.has_value() && land.mChurchyard.empty()) {
        Log(logSink, LogLevel::Warning, LogSource::Settlement,
            "Growth found no place for the churchyard at the Centre, so it has none.");
    }
    std::optional<Rings> outline = Outline(sketch, streets.front().mHalfWidthGu, land.mChurchyard);
    if (!outline) {
        return std::nullopt;
    }
    land.mOutline = std::move(*outline);
    return land;
}

// The Main Streets of `sketch`, each `halfWidthGu` either side of its centre line.
std::vector<Street> MainStreetsOf(const CentreSketch& sketch, std::int64_t halfWidthGu) {
    std::vector<Street> streets;
    for (const SketchedStreet& street : sketch.mStreets) {
        streets.push_back({.mCentreLine = street.mCentreLine,
                           .mHalfWidthGu = halfWidthGu,
                           .mIsMainStreet = true});
    }
    return streets;
}

// Whether every Block that `sketch` leaves is at most kMaxBlockSquareM (BlocksFit), with the land
// LayOut gives it; std::nullopt when Clipper2 failed.
std::optional<bool> SketchBlocksFit(const CentreSketch& sketch, const GrowthValues& values,
                                    std::uint64_t seed, std::size_t phase) {
    const std::vector<Street> streets =
        MainStreetsOf(sketch, MetresToGu(values.mStreetWidthM / 2.0));
    const std::optional<CentreLand> land = LayOut(sketch, values, streets, seed, phase, nullptr);
    if (!land) {
        return std::nullopt;
    }
    if (land->mOutline.empty()) {
        return false;
    }
    const std::array<const Rings*, 2> amenities = {&land->mGreen, &land->mChurchyard};
    return BlocksFit(streets, land->mOutline, amenities);
}

// A sketch and the size factor it was made with.
struct SizedSketch {
    CentreSketch mSketch = {};
    double mFactor = 1.0;
};

// The sketch of `values` at `factor`, whose roads that leave the green, for the form `green`, are
// built `roadBuiltM` each, and whose side roads `sideRoadBuiltM` each, none when it is 0.
CentreSketch SketchAt(const GrowthValues& values, std::uint64_t seed, std::size_t phase,
                      double factor, double roadBuiltM, double sideRoadBuiltM) {
    return SketchCentre(values.mForm, {.mSeed = seed,
                                       .mPhase = phase,
                                       .mFactor = factor,
                                       .mStreetWidthM = values.mStreetWidthM,
                                       .mRoadBuiltM = roadBuiltM,
                                       .mSideRoadBuiltM = sideRoadBuiltM});
}

// The longest of the lengths from `fullM` down, in steps of kStreetStepM, whose sketch
// (`sketchOf` the length) has Main Streets that meet only at shared points and Blocks that fit, and
// its sketch; none when no length above 0 does. Sets `clipperFailed` when Clipper2 failed.
std::optional<std::pair<double, CentreSketch>>
LongestThatFits(double fullM, const std::function<CentreSketch(double)>& sketchOf,
                const GrowthValues& values, std::uint64_t seed, std::size_t phase,
                bool& clipperFailed) {
    const auto steps = static_cast<std::size_t>(std::ceil(fullM / kStreetStepM));
    for (std::size_t step = 0; step < steps; ++step) {
        const double lengthM = fullM - (static_cast<double>(step) * kStreetStepM);
        CentreSketch sketch = sketchOf(lengthM);
        if (!MeetOnlyAtSharedPoints(sketch.mStreets)) {
            continue;
        }
        const std::optional<bool> fit = SketchBlocksFit(sketch, values, seed, phase);
        if (!fit) {
            clipperFailed = true;
            return std::nullopt;
        }
        if (*fit) {
            return std::pair<double, CentreSketch>(lengthM, std::move(sketch));
        }
    }
    return std::nullopt;
}

// For the form `green`, `sized` with its roads built, as GrowFirstPhase says, or as it is when
// `stop` is set; std::nullopt when Clipper2 failed.
std::optional<SizedSketch> BuildRoads(SizedSketch sized, const GrowthValues& values,
                                      std::uint64_t seed, std::size_t phase,
                                      const std::atomic<bool>* stop) {
    const double missingM = values.mAskedFrontM - StreetFrontM(sized.mSketch);
    if (!(missingM > 0.0) || IsStopped(stop)) {
        return sized;
    }
    bool clipperFailed = false;
    // Each road has Main Buildings on both sides, and there are two of each kind.
    const double fullM = missingM / 4.0;
    std::optional<std::pair<double, CentreSketch>> ends = LongestThatFits(
        fullM,
        [&](double lengthM) { return SketchAt(values, seed, phase, sized.mFactor, lengthM, 0.0); },
        values, seed, phase, clipperFailed);
    if (clipperFailed) {
        return std::nullopt;
    }
    const double endsM = ends.has_value() ? ends->first : 0.0;
    if (ends.has_value()) {
        sized.mSketch = std::move(ends->second);
    }
    if (endsM >= fullM) {
        return sized;
    }
    std::optional<std::pair<double, CentreSketch>> sides = LongestThatFits(
        fullM - endsM,
        [&](double lengthM) {
            return SketchAt(values, seed, phase, sized.mFactor, endsM, lengthM);
        },
        values, seed, phase, clipperFailed);
    if (clipperFailed) {
        return std::nullopt;
    }
    if (sides.has_value()) {
        sized.mSketch = std::move(sides->second);
    }
    return sized;
}

// The sketch that GrowFirstPhase takes for `values`, of the sizes it tries, or none when no size
// has Main Streets that meet only at shared points. Sets `clipperFailed` when Clipper2 failed.
std::optional<SizedSketch> PickSize(const GrowthValues& values, std::uint64_t seed,
                                    std::size_t phase, const std::atomic<bool>* stop,
                                    bool& clipperFailed) {
    const bool green = values.mForm == CentreForm::Green;
    const double largest = green ? kLargestSize : kRoadsLargestSize;
    const auto sizes = static_cast<std::size_t>(std::round((largest - kSmallestSize) / kSizeStep));
    // The green takes its share of the street front, and its roads the rest.
    const double targetM = green ? values.mAskedFrontM * kGreenFrontShare : values.mAskedFrontM;
    std::optional<SizedSketch> best;
    double bestOffM = 0.0;
    for (std::size_t size = 0; size <= sizes; ++size) {
        if (size > 0 && IsStopped(stop)) {
            break;
        }
        const double factor = kSmallestSize + (static_cast<double>(size) * kSizeStep);
        // Up to kLargestSize, every Block of these forms fits; beyond, only some do, and the road
        // is tried with side roads too, which cut its long Blocks in two.
        const bool beyond = factor > kLargestSize;
        const std::size_t tries = beyond && values.mForm == CentreForm::Road ? 2 : 1;
        for (std::size_t sideRoads = 0; sideRoads < tries; ++sideRoads) {
            // Each side road is built half as far as it lies from the Centre.
            const double sideRoadM = sideRoads == 1 ? kRoadLengthM * factor / 8.0 : 0.0;
            CentreSketch sketch = SketchAt(values, seed, phase, factor, 0.0, sideRoadM);
            if (!MeetOnlyAtSharedPoints(sketch.mStreets)) {
                continue;
            }
            const double offM = std::abs(StreetFrontM(sketch) - targetM);
            if (best.has_value() && offM >= bestOffM) {
                continue;
            }
            if (beyond) {
                const std::optional<bool> fit = SketchBlocksFit(sketch, values, seed, phase);
                if (!fit) {
                    clipperFailed = true;
                    return std::nullopt;
                }
                if (!*fit) {
                    continue;
                }
            }
            best = SizedSketch{.mSketch = std::move(sketch), .mFactor = factor};
            bestOffM = offM;
        }
    }
    if (best.has_value() && green) {
        best = BuildRoads(std::move(*best), values, seed, phase, stop);
        clipperFailed = !best.has_value();
    }
    return best;
}

// The GrowthValues of `values` with the street front `targetM` asked for, in metres, wherever
// Growth reads it.
GrowthValues WithTarget(GrowthValues values, double targetM) {
    values.mAskedFrontM = targetM;
    if (values.mLanes.has_value()) {
        values.mLanes->mLanes.mTargetFrontM = targetM;
    }
    if (values.mParallel.has_value()) {
        values.mParallel->mTargetFrontM = targetM;
    }
    return values;
}

// What one try of Growth laid out, before it goes into the Layout.
struct Grown {
    GrowthChoice mChoice = {};
    GridPoint mCentre = {};
    std::vector<Street> mStreets = {};
    CentreLand mLand = {};
    Rings mMarketSquare = {};
};

Unexpected LandMistake(LogSink* logSink) {
    Log(logSink, LogLevel::Error, LogSource::Settlement,
        "The land of the first Phase could not be worked out, so Growth made nothing.");
    return Mistake("Growth could not work out the land of the first Phase");
}

// Lays out the first Phase of `values`, as GrowFirstPhase says, without the river.
Result<Grown> GrowAt(const GrowthValues& values, std::uint64_t seed, std::size_t phaseIndex,
                     LogSink* logSink, const std::atomic<bool>* stop) {
    Grown grown{.mChoice = {.mAskedFrontM = values.mAskedFrontM}};
    GrowthChoice& choice = grown.mChoice;
    if (!values.mParallel.has_value()) {
        choice.mForm = values.mForm;
    }
    if (values.mParallel.has_value()) {
        Result<ParallelLand> made =
            GrowParallelStreets(*values.mParallel, seed, phaseIndex, logSink, stop);
        if (!made.has_value()) {
            return Unexpected(std::move(made).error());
        }
        ParallelLand& parallel = made.value();
        choice.mFactor = parallel.mFactor;
        choice.mStreetFrontM = parallel.mStreetFrontM;
        choice.mRows = values.mParallel->mRows;
        grown.mCentre = parallel.mCentre;
        grown.mStreets = std::move(parallel.mStreets);
        grown.mLand.mChurchyard = std::move(parallel.mChurchyard);
        grown.mLand.mOutline = std::move(parallel.mOutline);
        grown.mMarketSquare = std::move(parallel.mMarketSquare);
        return grown;
    }
    if (values.mLanes.has_value()) {
        Result<LanesLand> made = GrowWithLanes(*values.mLanes, seed, phaseIndex, logSink, stop);
        if (!made.has_value()) {
            return Unexpected(std::move(made).error());
        }
        LanesLand& lanes = made.value();
        choice.mFactor = lanes.mFactor;
        choice.mStreetFrontM = lanes.mStreetFrontM;
        choice.mLanes = lanes.mLanes;
        grown.mCentre = lanes.mCentre;
        grown.mStreets = std::move(lanes.mStreets);
        grown.mLand.mChurchyard = std::move(lanes.mChurchyard);
        grown.mLand.mOutline = std::move(lanes.mOutline);
        grown.mMarketSquare = std::move(lanes.mMarketSquare);
        return grown;
    }
    bool clipperFailed = false;
    const std::optional<SizedSketch> sized =
        PickSize(values, seed, phaseIndex, stop, clipperFailed);
    if (clipperFailed) {
        return LandMistake(logSink);
    }
    if (!sized.has_value()) {
        return Mistake(
            "Growth found no size whose Main Streets meet only where they share a point");
    }
    const CentreSketch& sketch = sized->mSketch;
    choice.mFactor = sized->mFactor;
    if (sketch.mGreen.has_value()) {
        choice.mGreenMiddle = sketch.mGreen->mMiddle;
    }
    choice.mStreetFrontM = StreetFrontM(sketch);
    grown.mCentre = sketch.mCentre;
    grown.mStreets = MainStreetsOf(sketch, MetresToGu(values.mStreetWidthM / 2.0));
    // The warning that it found no place for the churchyard comes once, from GrowFirstPhase.
    std::optional<CentreLand> laidOut =
        LayOut(sketch, values, grown.mStreets, seed, phaseIndex, nullptr);
    if (!laidOut || laidOut->mOutline.empty()) {
        return LandMistake(logSink);
    }
    grown.mLand = std::move(*laidOut);
    return grown;
}

// The directions in which the Main Streets of `grown` leave the Centre: each towards the end of
// its centre line farther from the Centre.
std::vector<Direction> MainStreetDirections(const Grown& grown) {
    const PointM centre = ToMetres(grown.mCentre);
    std::vector<Direction> directions;
    for (const Street& street : grown.mStreets) {
        if (!street.mIsMainStreet) {
            continue;
        }
        const PointM first = ToMetres(street.mCentreLine.front());
        const PointM last = ToMetres(street.mCentreLine.back());
        const PointM far =
            DistanceBetweenM(centre, last) >= DistanceBetweenM(centre, first) ? last : first;
        directions.push_back(DirectionFrom(centre, far));
    }
    return directions;
}

// The land of the Amenities at the Centre of `grown`, the green, the market square and the
// churchyard, grown by `byM`, in metres: kRiverClearOfAmenitiesM for the land the river keeps out
// of, so that the streets round them stay too; std::nullopt when Clipper2 failed.
std::optional<Rings> AmenitiesLand(const Grown& grown, double byM) {
    Rings amenities;
    for (const Rings* land :
         {&grown.mLand.mGreen, &grown.mMarketSquare, &grown.mLand.mChurchyard}) {
        amenities.insert(amenities.end(), land->begin(), land->end());
    }
    if (amenities.empty()) {
        return amenities;
    }
    std::optional<Rings> joined = Boolean(BooleanOperation::Union, amenities, {});
    if (!joined.has_value()) {
        return std::nullopt;
    }
    if (byM == 0.0) {
        return joined;
    }
    return OffsetRings(*joined, MetresToGu(byM), OffsetJoin::Mitre);
}

// A LogSink that passes every record on to another sink, if there is one, and remembers whether
// an error came by. Growth beside the river gives it to each round, to tell a round that found no
// size from one where Clipper2 failed. Whether an error came by doesn't depend on the other sink,
// so a Settlement stays the same with any sink or none.
class ErrorWatch final : public LogSink {
public:
    explicit ErrorWatch(LogSink* passOn) noexcept : mPassOn(passOn) {}

    [[nodiscard]] LogLevel HighestLevel() const noexcept override {
        return mPassOn != nullptr ? std::max(mPassOn->HighestLevel(), LogLevel::Error)
                                  : LogLevel::Error;
    }

    void Write(const LogRecord& record) noexcept override {
        mSawError = mSawError || record.mLevel == LogLevel::Error;
        if (mPassOn != nullptr && record.mLevel <= mPassOn->HighestLevel()) {
            mPassOn->Write(record);
        }
    }

    [[nodiscard]] bool SawError() const noexcept { return mSawError; }

private:
    LogSink* mPassOn = nullptr;
    bool mSawError = false;
};

// One try of Growth beside the river, and what the river leaves of it.
struct GrownBesideRiver {
    Grown mGrown = {};
    RiverAndRailway mLines = {};
    BesideRiver mLeft = {};
    double mKeptFrontM = 0.0;
};

// The first Phase of `values` beside `river`, as GrowFirstPhase says.
Result<GrownBesideRiver> GrowBesideRiver(const GrowthValues& values, const FirstPhaseLines& lines,
                                         std::uint64_t seed, std::size_t phaseIndex,
                                         LogSink* logSink, const std::atomic<bool>* stop) {
    const double askedM = values.mAskedFrontM;
    double targetM = askedM;
    std::optional<GrownBesideRiver> best;
    double bestOffM = 0.0;
    double lastFactor = 0.0;
    double lastFrontM = 0.0;
    for (std::size_t round = 0; round < kRiverRounds; ++round) {
        if (round > 0 && IsStopped(stop)) {
            break;
        }
        ErrorWatch watch(logSink);
        Result<Grown> grown = GrowAt(WithTarget(values, targetM), seed, phaseIndex, &watch, stop);
        if (!grown.has_value()) {
            // A larger target than the first may find no size; then the best so far stays. When
            // Clipper2 failed instead, the round logged that Growth made nothing, and so it is.
            if (best.has_value() && !watch.SawError()) {
                break;
            }
            return Unexpected(std::move(grown).error());
        }
        const std::optional<Rings> amenities = AmenitiesLand(grown.value(), 0.0);
        const std::optional<Rings> keepOut = AmenitiesLand(grown.value(), kRiverClearOfAmenitiesM);
        if (!amenities.has_value() || !keepOut.has_value()) {
            return LandMistake(logSink);
        }
        Result<RiverAndRailway> laid =
            LayRiverAndRailway({.mSeed = seed,
                                .mCentre = grown.value().mCentre,
                                .mBorough = lines.mBorough,
                                .mRiver = lines.mRiver,
                                .mFirstPhase = grown.value().mLand.mOutline,
                                .mMainStreets = MainStreetDirections(grown.value()),
                                .mKeepOut = *keepOut});
        if (!laid.has_value()) {
            return Unexpected(std::move(laid).error());
        }
        const Grown& made = grown.value();
        const std::optional<Line>& river = laid.value().mRiver;
        if (!river.has_value()) {
            // LayRiverAndRailway lays out the river it was asked for.
            return LandMistake(logSink);
        }
        std::optional<BesideRiver> left =
            CutAtRiver(*river, made.mLand.mOutline, made.mStreets, made.mCentre);
        if (!left.has_value()) {
            return LandMistake(logSink);
        }
        double keptM = made.mChoice.mStreetFrontM;
        if (left->mChanged) {
            const std::optional<double> beforeM =
                DistrictFrontM(made.mStreets, made.mLand.mOutline, *amenities);
            const std::optional<double> afterM =
                DistrictFrontM(left->mStreets, left->mOutline, *amenities);
            if (!beforeM.has_value() || !afterM.has_value()) {
                return LandMistake(logSink);
            }
            keptM = *beforeM > 0.0 ? keptM * *afterM / *beforeM : 0.0;
        }
        Log(logSink, LogLevel::Debug, LogSource::Settlement,
            "Growth beside the river, round {}: a street front of {:.0f} m for {:.0f} m, of which "
            "{:.0f} m are left on the Centre's side.",
            round + 1, made.mChoice.mStreetFrontM, targetM, keptM);
        const double offM = std::abs(keptM - askedM);
        const bool changed = left->mChanged;
        // A larger target that gives the same size and street front lays out the same Phase, and
        // so would every larger one: Growth has reached the most it lays out.
        const bool same = round > 0 && made.mChoice.mFactor == lastFactor &&
                          made.mChoice.mStreetFrontM == lastFrontM;
        lastFactor = made.mChoice.mFactor;
        lastFrontM = made.mChoice.mStreetFrontM;
        if (!best.has_value() || offM < bestOffM) {
            best = GrownBesideRiver{.mGrown = std::move(grown).value(),
                                    .mLines = std::move(laid).value(),
                                    .mLeft = std::move(*left),
                                    .mKeptFrontM = keptM};
            bestOffM = offM;
        }
        if (same || !changed || !(keptM > 0.0) || offM <= askedM * kRiverFrontWithin) {
            break;
        }
        const double nextM = targetM * askedM / keptM;
        if (nextM == targetM) {
            break;
        }
        targetM = nextM;
    }
    // The first round either returns a mistake or keeps what it laid out.
    if (!best.has_value()) {
        return LandMistake(logSink);
    }
    return std::move(*best);
}

} // namespace

Result<GrowthChoice> GrowFirstPhase(Layout& layout, const ResolvedPhase& phase,
                                    const RuleFile& file, std::uint64_t seed, LogSink* logSink,
                                    const std::atomic<bool>* stop,
                                    const FirstPhaseLines& lines) noexcept {
    CITY_GRAMMAR_ASSERT(layout.mPhases.empty(), "Growth builds only the first Phase");
    const std::size_t phaseIndex = 0;
    const auto districtIndex = static_cast<std::uint32_t>(layout.mDistricts.size());
    const Result<GrowthValues> values =
        ReadValues(phase, file, seed, {.mPhase = phaseIndex, .mDistrict = districtIndex});
    if (!values.has_value()) {
        return Unexpected(values.error());
    }
    Grown grown;
    std::optional<RiverAndRailway> laidLines;
    if (lines.mRiver.has_value()) {
        Result<GrownBesideRiver> beside =
            GrowBesideRiver(values.value(), lines, seed, phaseIndex, logSink, stop);
        if (!beside.has_value()) {
            return Unexpected(std::move(beside).error());
        }
        grown = std::move(beside.value().mGrown);
        grown.mChoice.mAskedFrontM = values.value().mAskedFrontM;
        grown.mChoice.mKeptFrontM = beside.value().mKeptFrontM;
        grown.mLand.mOutline = std::move(beside.value().mLeft.mOutline);
        grown.mStreets = std::move(beside.value().mLeft.mStreets);
        if (grown.mLand.mOutline.empty() || grown.mStreets.empty()) {
            return Mistake("The river leaves no land of the first Phase on the Centre's side");
        }
        if (const std::optional<Line>& river = beside.value().mLines.mRiver;
            river.has_value() && river->mMovedOutM > 0.0) {
            Log(logSink, LogLevel::Info, LogSource::Settlement,
                "The river had to move {:.0f} m outwards, away from the Amenities at the Centre: "
                "its middle lies {:.0f} m from the Centre.",
                river->mMovedOutM, river->mDistanceM);
        }
        laidLines = std::move(beside.value().mLines);
    } else {
        Result<Grown> made = GrowAt(values.value(), seed, phaseIndex, logSink, stop);
        if (!made.has_value()) {
            return Unexpected(std::move(made).error());
        }
        grown = std::move(made).value();
        grown.mChoice.mKeptFrontM = grown.mChoice.mStreetFrontM;
    }
    GrowthChoice& choice = grown.mChoice;
    CentreLand& land = grown.mLand;
    if (values.value().mChurchyardSquareM.has_value() && land.mChurchyard.empty()) {
        Log(logSink, LogLevel::Warning, LogSource::Settlement,
            "Growth found no place for the churchyard at the Centre, so it has none.");
    }
    Log(logSink, LogLevel::Debug, LogSource::Settlement,
        "Growth laid out a street front of {:.0f} m for {:.0f} m, at the size {:.2f}.",
        choice.mStreetFrontM, choice.mAskedFrontM, choice.mFactor);

    const DistrictKind& kind = file.mDistrictKinds[phase.mDistrictKind];
    layout.mPhases.push_back(
        {.mEra = phase.mEra,
         .mRank = std::string(RankWord(phase.mRank)),
         .mMainBuildingsAsked = static_cast<std::uint32_t>(phase.mMainBuildings),
         .mMainBuildingsMade = 0});
    layout.mCentre = grown.mCentre;
    layout.mStreets.insert(layout.mStreets.end(), grown.mStreets.begin(), grown.mStreets.end());
    layout.mDistricts.push_back({.mOutline = std::move(land.mOutline),
                                 .mEra = phase.mEra,
                                 .mDistrictKind = kind.mName,
                                 .mPhase = static_cast<std::uint32_t>(phaseIndex)});
    if (!land.mGreen.empty()) {
        layout.mBlocks.push_back({.mDistrict = districtIndex,
                                  .mArea = std::move(land.mGreen),
                                  .mAmenity = AmenityKind::Green});
    }
    if (!grown.mMarketSquare.empty()) {
        layout.mBlocks.push_back({.mDistrict = districtIndex,
                                  .mArea = std::move(grown.mMarketSquare),
                                  .mAmenity = AmenityKind::MarketSquare});
    }
    if (!land.mChurchyard.empty()) {
        layout.mBlocks.push_back({.mDistrict = districtIndex,
                                  .mArea = std::move(land.mChurchyard),
                                  .mAmenity = AmenityKind::Church});
    }
    if (!land.mPond.empty()) {
        layout.mWater.push_back(std::move(land.mPond));
    }
    if (laidLines.has_value() && !TakeOverLines(layout, *laidLines)) {
        // The Layout was empty, and stays so when Growth fails.
        layout = Layout{};
        return LandMistake(logSink);
    }
    return std::move(choice);
}

} // namespace CityGrammar::Detail
