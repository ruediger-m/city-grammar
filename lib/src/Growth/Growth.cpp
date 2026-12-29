#include "Growth/Growth.hpp"

#include "Basics/Assert.hpp"
#include "Basics/Logging.hpp"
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
#include "Layout/Layout.hpp"
#include "Layout/StreetLand.hpp"
#include "Rules/Evaluation.hpp"
#include "Rules/Facts.hpp"
#include "Rules/Notation.hpp"
#include "Rules/RuleFile.hpp"

#include <CityGrammar/Log.hpp>
#include <CityGrammar/Result.hpp>

#include <algorithm>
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

// Works out the values of one District Kind with the facts for everywhere of a Phase.
class ValueReader {
public:
    ValueReader(const RuleFile& file, std::size_t kind, std::uint64_t seed, FactValues facts,
                const Place& place)
        : mEvaluator(file, kind, seed), mFacts(std::move(facts)), mPlace(place) {}

    // What the first case of `cases` that applies gives: a number or a word, or none.
    std::optional<NumberOrWord> ResultOf(const Cases<Value>& cases, std::string_view key) {
        const std::optional<std::size_t> found = mEvaluator.FirstCase(cases, key, mFacts, mPlace);
        if (!found.has_value()) {
            return std::nullopt;
        }
        return mEvaluator.ValueResult(cases[*found].mDo.mValue, mFacts, mPlace);
    }

    // What the first case of `cases` that applies calculates, or none.
    std::optional<double> Calculate(const Cases<Calculation>& cases, std::string_view key) {
        const std::optional<std::size_t> found = mEvaluator.FirstCase(cases, key, mFacts, mPlace);
        if (!found.has_value()) {
            return std::nullopt;
        }
        return mEvaluator.Calculate(cases[*found].mDo.mValue, mFacts, mPlace);
    }

    // Whether `when` holds, or none.
    std::optional<bool> Holds(const Condition& when) {
        return mEvaluator.Holds(when, mFacts, mPlace);
    }

private:
    Evaluator mEvaluator;
    FactValues mFacts;
    Place mPlace;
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

// The word that the `technique` of the streets of `kind` gives, or empty.
std::string Technique(const DistrictKind& kind, ValueReader& reader) {
    const Cases<Value>* technique = CasesOf(kind.mStreets, "technique");
    const std::optional<NumberOrWord> word = technique != nullptr
                                                 ? reader.ResultOf(*technique, "technique")
                                                 : std::optional<NumberOrWord>();
    const std::string* text = word.has_value() ? std::get_if<std::string>(&*word) : nullptr;
    return text != nullptr ? *text : std::string();
}

// The width that `main_street` of the streets of `kind` gives, in metres, or the mistake
// GrowFirstPhase returns.
Result<double> MainStreetWidth(const DistrictKind& kind, ValueReader& reader) {
    const Cases<Value>* mainStreet = CasesOf(kind.mStreets, "main_street");
    if (mainStreet == nullptr) {
        return Mistake(
            std::format("The streets of the District Kind {} lack main_street", kind.mName));
    }
    const std::optional<NumberOrWord> width = reader.ResultOf(*mainStreet, "main_street");
    const double* widthM = width.has_value() ? std::get_if<double>(&*width) : nullptr;
    if (widthM == nullptr || !(*widthM > 0.0) || !MetresFitGrid(*widthM)) {
        return Mistake(std::format("The main_street of the streets of the District Kind {} gives "
                                   "no width above 0",
                                   kind.mName));
    }
    return *widthM;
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
    if (Technique(kind, reader) != "grown_lanes") {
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
    const bool parallel = Technique(kind, reader) == "parallel_streets";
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

// A sketch and the size factor it was made with.
struct SizedSketch {
    CentreSketch mSketch = {};
    double mFactor = 1.0;
};

// The sketch whose street front comes closest to `values`, of the sizes GrowFirstPhase tries, or
// none when no size has Main Streets that meet only at shared points.
std::optional<SizedSketch> PickSize(const GrowthValues& values, std::uint64_t seed,
                                    std::size_t phase, const std::atomic<bool>* stop) {
    const auto sizes =
        static_cast<std::size_t>(std::round((kLargestSize - kSmallestSize) / kSizeStep));
    std::optional<SizedSketch> best;
    double bestOffM = 0.0;
    for (std::size_t size = 0; size <= sizes; ++size) {
        if (size > 0 && stop != nullptr && stop->load(std::memory_order_relaxed)) {
            break;
        }
        const double factor = kSmallestSize + (static_cast<double>(size) * kSizeStep);
        CentreSketch sketch = SketchCentre(values.mForm, {.mSeed = seed,
                                                          .mPhase = phase,
                                                          .mFactor = factor,
                                                          .mStreetWidthM = values.mStreetWidthM});
        if (!MeetOnlyAtSharedPoints(sketch.mStreets)) {
            continue;
        }
        const double offM = std::abs(StreetFrontM(sketch) - values.mAskedFrontM);
        if (!best.has_value() || offM < bestOffM) {
            best = SizedSketch{.mSketch = std::move(sketch), .mFactor = factor};
            bestOffM = offM;
        }
    }
    return best;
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

} // namespace

Result<GrowthChoice> GrowFirstPhase(Layout& layout, const ResolvedPhase& phase,
                                    const RuleFile& file, std::uint64_t seed, LogSink* logSink,
                                    const std::atomic<bool>* stop) noexcept {
    CITY_GRAMMAR_ASSERT(layout.mPhases.empty(), "Growth builds only the first Phase");
    const std::size_t phaseIndex = 0;
    const auto districtIndex = static_cast<std::uint32_t>(layout.mDistricts.size());
    const Result<GrowthValues> values =
        ReadValues(phase, file, seed, {.mPhase = phaseIndex, .mDistrict = districtIndex});
    if (!values.has_value()) {
        return Unexpected(values.error());
    }
    GrowthChoice choice{.mAskedFrontM = values.value().mAskedFrontM};
    if (!values.value().mParallel.has_value()) {
        choice.mForm = values.value().mForm;
    }
    GridPoint centre;
    std::vector<Street> streets;
    CentreLand land;
    Rings marketSquare;
    if (values.value().mParallel.has_value()) {
        Result<ParallelLand> grown =
            GrowParallelStreets(*values.value().mParallel, seed, phaseIndex, logSink, stop);
        if (!grown.has_value()) {
            return Unexpected(std::move(grown).error());
        }
        ParallelLand& parallel = grown.value();
        choice.mFactor = parallel.mFactor;
        choice.mStreetFrontM = parallel.mStreetFrontM;
        choice.mRows = values.value().mParallel->mRows;
        centre = parallel.mCentre;
        streets = std::move(parallel.mStreets);
        land.mChurchyard = std::move(parallel.mChurchyard);
        land.mOutline = std::move(parallel.mOutline);
        marketSquare = std::move(parallel.mMarketSquare);
    } else if (values.value().mLanes.has_value()) {
        Result<LanesLand> grown =
            GrowWithLanes(*values.value().mLanes, seed, phaseIndex, logSink, stop);
        if (!grown.has_value()) {
            return Unexpected(std::move(grown).error());
        }
        LanesLand& lanes = grown.value();
        choice.mFactor = lanes.mFactor;
        choice.mStreetFrontM = lanes.mStreetFrontM;
        choice.mLanes = lanes.mLanes;
        centre = lanes.mCentre;
        streets = std::move(lanes.mStreets);
        land.mChurchyard = std::move(lanes.mChurchyard);
        land.mOutline = std::move(lanes.mOutline);
        marketSquare = std::move(lanes.mMarketSquare);
        if (values.value().mChurchyardSquareM.has_value() && land.mChurchyard.empty()) {
            Log(logSink, LogLevel::Warning, LogSource::Settlement,
                "Growth found no place for the churchyard at the Centre, so it has none.");
        }
    } else {
        const std::optional<SizedSketch> sized = PickSize(values.value(), seed, phaseIndex, stop);
        if (!sized.has_value()) {
            return Mistake(
                "Growth found no size whose Main Streets meet only where they share a point");
        }
        const CentreSketch& sketch = sized->mSketch;
        choice.mFactor = sized->mFactor;
        choice.mStreetFrontM = StreetFrontM(sketch);
        centre = sketch.mCentre;
        const std::int64_t halfWidthGu = MetresToGu(values.value().mStreetWidthM / 2.0);
        for (const SketchedStreet& street : sketch.mStreets) {
            streets.push_back({.mCentreLine = street.mCentreLine,
                               .mHalfWidthGu = halfWidthGu,
                               .mIsMainStreet = true});
        }
        std::optional<CentreLand> laidOut =
            LayOut(sketch, values.value(), streets, seed, phaseIndex, logSink);
        if (!laidOut || laidOut->mOutline.empty()) {
            Log(logSink, LogLevel::Error, LogSource::Settlement,
                "The land of the first Phase could not be worked out, so Growth made nothing.");
            return Mistake("Growth could not work out the land of the first Phase");
        }
        land = std::move(*laidOut);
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
    layout.mCentre = centre;
    layout.mStreets.insert(layout.mStreets.end(), streets.begin(), streets.end());
    layout.mDistricts.push_back({.mOutline = std::move(land.mOutline),
                                 .mEra = phase.mEra,
                                 .mDistrictKind = kind.mName,
                                 .mPhase = static_cast<std::uint32_t>(phaseIndex)});
    if (!land.mGreen.empty()) {
        layout.mBlocks.push_back({.mDistrict = districtIndex,
                                  .mArea = std::move(land.mGreen),
                                  .mAmenity = AmenityKind::Green});
    }
    if (!marketSquare.empty()) {
        layout.mBlocks.push_back({.mDistrict = districtIndex,
                                  .mArea = std::move(marketSquare),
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
    return choice;
}

} // namespace CityGrammar::Detail
