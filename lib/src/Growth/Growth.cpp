#include "Growth/Growth.hpp"

#include "Basics/Logging.hpp"
#include "Geometry/Clipper.hpp"
#include "Geometry/Grid.hpp"
#include "Geometry/Int128.hpp"
#include "Geometry/Polygon.hpp"
#include "Geometry/Rings.hpp"
#include "Growth/CentreForms.hpp"
#include "Growth/Directions.hpp"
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

// The corners of a churchyard or a pond: every second direction of the table round the circle.
constexpr std::size_t kOvalCorners = 12;
// How much the corners of a churchyard lie nearer or further than its oval, at most.
constexpr double kChurchyardCornerLeast = 0.9;
constexpr double kChurchyardCornerSpread = 0.2;
// How long a churchyard is for its width: beside the streets, and on the green, where it lies
// along the green.
constexpr double kChurchyardLongBeside = 1.25;
constexpr double kChurchyardLongOnGreen = 21.0 / 13.0;
// How far a churchyard beside the streets turns from east, at most, as a part of its left-hand
// direction.
constexpr double kChurchyardTurn = 0.125;
// How close the churchyard's area comes to the `area` of the `church`, and how often its size is
// worked out again to come so close.
constexpr double kChurchyardAreaShare = 0.002;
constexpr std::size_t kChurchyardFits = 8;
// The pond: how many points of the green's middle it lies from the Centre, and its half length
// and half width, each the least and how much more it can be, in metres.
constexpr std::size_t kPondFromCentre = 3;
constexpr double kPondHalfLengthM = 13.0;
constexpr double kPondHalfLengthSpreadM = 3.0;
constexpr double kPondHalfWidthM = 7.0;
constexpr double kPondHalfWidthSpreadM = 2.0;

Unexpected Mistake(std::string message) {
    return Unexpected(Error{.mCode = ErrorCode::OutOfRange, .mMessage = std::move(message)});
}

const Cases<Value>* Find(const std::optional<Technique>& technique, std::string_view key) noexcept {
    if (!technique.has_value()) {
        return nullptr;
    }
    const auto found = std::ranges::find(technique->mValues, key, &TechniqueValue::mKey);
    return found == technique->mValues.end() ? nullptr : &found->mValue;
}

// What Growth reads from the Rule File.
struct GrowthValues {
    CentreForm mForm = CentreForm::Road;
    double mStreetWidthM = 0.0;
    double mFrontM = 0.0;
    std::optional<double> mChurchyardSquareM = std::nullopt;
};

// Works out the values of one District Kind with the facts for everywhere of a Phase.
class ValueReader {
public:
    ValueReader(const RuleFile& file, std::size_t kind, std::uint64_t seed, FactValues facts,
                const Place& place)
        : mFile(file), mEvaluator(file, kind, seed), mFacts(std::move(facts)), mPlace(place) {}

    // What the first case of `cases` that applies gives: a number or a word, or none.
    std::optional<NumberOrWord> ResultOf(const Cases<Value>& cases, std::string_view key) {
        const std::optional<std::size_t> found = mEvaluator.FirstCase(cases, key, mFacts, mPlace);
        if (!found.has_value()) {
            return std::nullopt;
        }
        const Value& value = cases[*found].mDo.mValue;
        switch (value.mKind) {
        case ValueKind::Number:
            return value.mNumber;
        case ValueKind::Calculation:
            if (const std::optional<double> number =
                    mEvaluator.Calculate(value.mCalculation, mFacts, mPlace)) {
                return *number;
            }
            return std::nullopt;
        case ValueKind::Name:
            if (value.mName.mKind == NameKind::Slider) {
                return mFile.mSliders[value.mName.mIndex].mValue;
            }
            if (value.mName.mKind == NameKind::Choice) {
                return mEvaluator.ChoiceResult(value.mName.mIndex, mFacts, mPlace);
            }
            return std::nullopt;
        case ValueKind::Word:
            return value.mWord;
        }
        return std::nullopt;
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
    const RuleFile& mFile;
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
    ValueReader reader(
        file, phase.mDistrictKind, seed,
        EverywhereFacts(phase.mRank, phase.mRegion, static_cast<double>(phase.mMainBuildings)),
        place);
    const Cases<Value>* centre = Find(kind.mStreets, "centre");
    const Cases<Value>* mainStreet = Find(kind.mStreets, "main_street");
    if (centre == nullptr || mainStreet == nullptr) {
        return Mistake(std::format("The streets of the District Kind {} lack {}", kind.mName,
                                   centre == nullptr ? "centre" : "main_street"));
    }
    GrowthValues values;
    const std::optional<NumberOrWord> form = reader.ResultOf(*centre, "centre");
    const std::string* word = form.has_value() ? std::get_if<std::string>(&*form) : nullptr;
    const std::optional<CentreForm> found =
        word != nullptr ? FindCentreForm(*word) : std::optional<CentreForm>();
    if (!found.has_value()) {
        return Mistake(std::format(
            "The centre of the streets of the District Kind {} gives {}, but Growth builds only "
            "the forms green, road and crossing",
            kind.mName, word != nullptr ? *word : std::string("no word")));
    }
    values.mForm = *found;
    const std::optional<NumberOrWord> width = reader.ResultOf(*mainStreet, "main_street");
    const double* widthM = width.has_value() ? std::get_if<double>(&*width) : nullptr;
    if (widthM == nullptr || !(*widthM > 0.0) || !MetresFitGrid(*widthM)) {
        return Mistake(std::format("The main_street of the streets of the District Kind {} gives "
                                   "no width above 0",
                                   kind.mName));
    }
    values.mStreetWidthM = *widthM;
    values.mFrontM =
        static_cast<double>(phase.mMainBuildings) / kind.mMainBuildingsFit->mCount.mValue * 100.0;
    Result<std::optional<double>> churchyard = ChurchyardArea(kind, reader);
    if (!churchyard.has_value()) {
        return Unexpected(std::move(churchyard).error());
    }
    values.mChurchyardSquareM = churchyard.value();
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
        const double offM = std::abs(StreetFrontM(sketch) - values.mFrontM);
        if (!best.has_value() || offM < bestOffM) {
            best = SizedSketch{.mSketch = std::move(sketch), .mFactor = factor};
            bestOffM = offM;
        }
    }
    return best;
}

// Twice the area of `area`, in square grid units.
Int128 TwiceAreaOf(const Rings& area) {
    return TwiceSignedArea(std::span<const Ring>(area));
}

// The largest of `pieces`, the first of them when two are as large, tidied (TidyArea); empty when
// there is none; std::nullopt when Clipper2 failed.
std::optional<Rings> Largest(std::optional<std::vector<Rings>> pieces) {
    if (!pieces) {
        return std::nullopt;
    }
    Rings* largest = nullptr;
    for (Rings& piece : *pieces) {
        if (largest == nullptr || TwiceAreaOf(*largest) < TwiceAreaOf(piece)) {
            largest = &piece;
        }
    }
    if (largest == nullptr) {
        return Rings{};
    }
    Rings area = std::move(*largest);
    TidyArea(area);
    return area;
}

// The ring of an oval with kOvalCorners corners round `centre`, `halfLengthM` along `along` and
// `halfWidthM` across it, each corner moved out by its `scale`.
Ring Oval(const PointM& centre, const Direction& along, double halfLengthM, double halfWidthM,
          const std::function<double(std::size_t)>& scale) {
    const Direction across = LeftOf(along);
    Ring ring;
    for (std::size_t corner = 0; corner < kOvalCorners; ++corner) {
        const Direction round =
            DirectionRoundCircle(corner * kDirectionsRoundCircle / kOvalCorners);
        const double factor = scale(corner);
        ring.push_back(ToGrid(Moved(Moved(centre, along, round.mEast * halfLengthM * factor),
                                    across, round.mNorth * halfWidthM * factor)));
    }
    return ring;
}

// Lays out the churchyard and fits it to its area.
class Churchyard {
public:
    Churchyard(std::uint64_t seed, std::size_t phase, double areaSquareM, double longForWide)
        : mSeed(seed), mPhase(phase), mAreaSquareM(areaSquareM), mLongForWide(longForWide),
          // An oval of 12 corners round an ellipse has 3 times the product of its half axes as
          // its area.
          mHalfWidthM(std::sqrt(areaSquareM / (3.0 * longForWide))) {}

    // The ring of the churchyard round `centre`, along `along`, `scale` times its first size.
    [[nodiscard]] Ring RingAt(const PointM& centre, const Direction& along, double scale) const {
        return Oval(centre, along, mHalfWidthM * mLongForWide * scale, mHalfWidthM * scale,
                    [this](std::size_t corner) {
                        return kChurchyardCornerLeast +
                               (kChurchyardCornerSpread *
                                RollOf(mSeed, mPhase, GrowthRoll::ChurchyardCorner, corner));
                    });
    }

    // The churchyard round `centre` that `cut` leaves of its ring, as large as its area up to
    // kChurchyardAreaShare, or as near as kChurchyardFits tries come; empty when nothing is left,
    // std::nullopt when Clipper2 failed.
    [[nodiscard]] std::optional<Rings>
    Fit(const PointM& centre, const Direction& along,
        const std::function<std::optional<Rings>(const Ring&)>& cut) const {
        double scale = 1.0;
        std::optional<Rings> fitted;
        for (std::size_t attempt = 0; attempt < kChurchyardFits; ++attempt) {
            fitted = cut(RingAt(centre, along, scale));
            if (!fitted || fitted->empty()) {
                return fitted;
            }
            const double areaSquareM = TwiceAreaToSquareMetres(TwiceAreaOf(*fitted));
            const double share = mAreaSquareM / areaSquareM;
            if (std::abs(share - 1.0) < kChurchyardAreaShare) {
                break;
            }
            scale *= std::sqrt(share);
        }
        return fitted;
    }

private:
    std::uint64_t mSeed;
    std::size_t mPhase;
    double mAreaSquareM;
    double mLongForWide;
    double mHalfWidthM;
};

// What Growth lays out besides the streets.
struct CentreLand {
    Rings mGreen = {};
    Rings mChurchyard = {};
    Rings mPond = {};
    Rings mOutline = {};
};

// Where `ring` lies against the land of the streets: whether it keeps clear of it.
std::optional<bool> KeepsClear(const Ring& ring, const Rings& streetLand) {
    const std::optional<Rings> common =
        Boolean(BooleanOperation::Intersection, std::span<const Ring>(&ring, 1), streetLand);
    if (!common) {
        return std::nullopt;
    }
    return common->empty();
}

// The churchyard beside the Main Streets of `sketch`: the first place, outwards from the Centre,
// where its ring keeps clear of the streets, moved one step back towards them and cut along their
// land, so that it reaches to them. Empty when no place keeps clear; std::nullopt when Clipper2
// failed.
std::optional<Rings> ChurchyardBeside(const CentreSketch& sketch, const Churchyard& churchyard,
                                      const Rings& streetLand, std::uint64_t seed,
                                      std::size_t phase) {
    const Direction along =
        Turn(Direction{},
             (RollOf(seed, phase, GrowthRoll::ChurchyardDirection) - 0.5) * 2.0 * kChurchyardTurn);
    const PointM from = ToMetres(sketch.mCentre);
    for (std::size_t step = 0; step < kChurchyardSteps; ++step) {
        for (const Direction& direction : sketch.mChurchDirections) {
            const PointM centre =
                Moved(from, direction, static_cast<double>(step) * kChurchyardStepM);
            const std::optional<bool> clear =
                KeepsClear(churchyard.RingAt(centre, along, 1.0), streetLand);
            if (!clear) {
                return std::nullopt;
            }
            if (!*clear) {
                continue;
            }
            const PointM placed =
                step == 0
                    ? centre
                    : Moved(from, direction, static_cast<double>(step - 1) * kChurchyardStepM);
            return churchyard.Fit(placed, along, [&](const Ring& ring) {
                return Largest(BooleanAreas(BooleanOperation::Difference,
                                            std::span<const Ring>(&ring, 1), streetLand));
            });
        }
    }
    return Rings{};
}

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
        Direction along =
            Normalised(middle[green.mCentre + 1].mEastM - middle[green.mCentre - 1].mEastM,
                       middle[green.mCentre + 1].mNorthM - middle[green.mCentre - 1].mNorthM);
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
    const Direction along = Normalised(middle[at + 1].mEastM - middle[at].mEastM,
                                       middle[at + 1].mNorthM - middle[at].mNorthM);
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
    const auto lengthOf = [&](std::size_t corner) {
        return kPondHalfLengthM +
               (kPondHalfLengthSpreadM * RollOf(seed, phase, GrowthRoll::PondLength, corner));
    };
    const auto widthOf = [&](std::size_t corner) {
        return kPondHalfWidthM +
               (kPondHalfWidthSpreadM * RollOf(seed, phase, GrowthRoll::PondWidth, corner));
    };
    const Direction across = LeftOf(along);
    Ring pond;
    for (std::size_t corner = 0; corner < kOvalCorners; ++corner) {
        const Direction round =
            DirectionRoundCircle(corner * kDirectionsRoundCircle / kOvalCorners);
        pond.push_back(ToGrid(Moved(Moved(middle[at], along, round.mEast * lengthOf(corner)),
                                    across, round.mNorth * widthOf(corner))));
    }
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
    if (!layout.mPhases.empty()) {
        return Mistake("Growth builds only the first Phase, but the Layout already has one");
    }
    if (phase.mMainBuildings > kMostMainBuildingsWithoutLanes) {
        return Mistake(std::format("The first Phase asks for {} Main Buildings, but Growth builds "
                                   "only villages without lanes, up to {}",
                                   phase.mMainBuildings, kMostMainBuildingsWithoutLanes));
    }
    const std::size_t phaseIndex = 0;
    const auto districtIndex = static_cast<std::uint32_t>(layout.mDistricts.size());
    const Result<GrowthValues> values =
        ReadValues(phase, file, seed, {.mPhase = phaseIndex, .mDistrict = districtIndex});
    if (!values.has_value()) {
        return Unexpected(values.error());
    }
    const std::optional<SizedSketch> sized = PickSize(values.value(), seed, phaseIndex, stop);
    if (!sized.has_value()) {
        return Mistake(
            "Growth found no size whose Main Streets meet only where they share a point");
    }
    const CentreSketch* sketch = &sized->mSketch;
    const GrowthChoice choice{.mForm = values.value().mForm,
                              .mFactor = sized->mFactor,
                              .mStreetFrontM = StreetFrontM(*sketch),
                              .mAskedFrontM = values.value().mFrontM};
    Log(logSink, LogLevel::Debug, LogSource::Settlement,
        "Growth laid out a street front of {:.0f} m for {:.0f} m, at the size {:.2f}.",
        choice.mStreetFrontM, choice.mAskedFrontM, choice.mFactor);

    std::vector<Street> streets;
    const std::int64_t halfWidthGu = MetresToGu(values.value().mStreetWidthM / 2.0);
    for (const SketchedStreet& street : sketch->mStreets) {
        streets.push_back({.mCentreLine = street.mCentreLine,
                           .mHalfWidthGu = halfWidthGu,
                           .mIsMainStreet = true});
    }
    std::optional<CentreLand> land =
        LayOut(*sketch, values.value(), streets, seed, phaseIndex, logSink);
    if (!land || land->mOutline.empty()) {
        Log(logSink, LogLevel::Error, LogSource::Settlement,
            "The land of the first Phase could not be worked out, so Growth made nothing.");
        return Mistake("Growth could not work out the land of the first Phase");
    }

    const DistrictKind& kind = file.mDistrictKinds[phase.mDistrictKind];
    layout.mPhases.push_back(
        {.mEra = phase.mEra,
         .mRank = std::string(RankWord(phase.mRank)),
         .mMainBuildingsAsked = static_cast<std::uint32_t>(phase.mMainBuildings),
         .mMainBuildingsMade = 0});
    layout.mCentre = sketch->mCentre;
    layout.mStreets.insert(layout.mStreets.end(), streets.begin(), streets.end());
    layout.mDistricts.push_back({.mOutline = std::move(land->mOutline),
                                 .mEra = phase.mEra,
                                 .mDistrictKind = kind.mName,
                                 .mPhase = static_cast<std::uint32_t>(phaseIndex)});
    if (!land->mGreen.empty()) {
        layout.mBlocks.push_back({.mDistrict = districtIndex,
                                  .mArea = std::move(land->mGreen),
                                  .mAmenity = AmenityKind::Green});
    }
    if (!land->mChurchyard.empty()) {
        layout.mBlocks.push_back({.mDistrict = districtIndex,
                                  .mArea = std::move(land->mChurchyard),
                                  .mAmenity = AmenityKind::Church});
    }
    if (!land->mPond.empty()) {
        layout.mWater.push_back(std::move(land->mPond));
    }
    return choice;
}

} // namespace CityGrammar::Detail
