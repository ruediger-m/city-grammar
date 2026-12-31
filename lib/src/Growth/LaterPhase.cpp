#include "Growth/LaterPhase.hpp"

#include "Basics/Assert.hpp"
#include "Basics/Logging.hpp"
#include "Basics/Stop.hpp"
#include "Geometry/Clipper.hpp"
#include "Geometry/Grid.hpp"
#include "Geometry/Int128.hpp"
#include "Geometry/Polygon.hpp"
#include "Geometry/Predicates.hpp"
#include "Geometry/Rings.hpp"
#include "Growth/CentreForms.hpp"
#include "Growth/ConvexPieces.hpp"
#include "Growth/CutInTwo.hpp"
#include "Growth/Directions.hpp"
#include "Growth/FillLand.hpp"
#include "Growth/GridStreets.hpp"
#include "Growth/MainStreets.hpp"
#include "Growth/PhaseOutline.hpp"
#include "Growth/Phases.hpp"
#include "Growth/PieceStreets.hpp"
#include "Layout/Layout.hpp"
#include "Layout/StreetLand.hpp"
#include "Rules/Evaluation.hpp"
#include "Rules/Facts.hpp"
#include "Rules/Notation.hpp"
#include "Rules/RuleFile.hpp"

#include <CityGrammar/Executor.hpp>
#include <CityGrammar/Log.hpp>
#include <CityGrammar/Result.hpp>
#include <CityGrammar/SettlementSettings.hpp>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <format>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

namespace CityGrammar::Detail {

namespace {

constexpr double kPi = 3.141592653589793;

// How often the place where a street or an edge of land gets kShortOfOlderM off an older road is
// halved while it is looked for.
constexpr int kWalkSteps = 50;

// The least area of a part of a District, in square metres: what is smaller is a sliver that
// rounding left where Clipper2 joined pieces.
constexpr double kLeastDistrictPartSquareM = 1.0;

// How far an area that no piece covers is grown to measure the edge it shares with each District,
// in metres: the common area is about that edge's length times this.
constexpr double kSharedEdgeProbeM = 0.5;

Unexpected Mistake(std::string message) {
    return Unexpected(Error{.mCode = ErrorCode::OutOfRange, .mMessage = std::move(message)});
}

// A District Kind of the Phase with its values worked out.
struct PhaseKind {
    // Its index in the Rule File's District Kinds.
    std::size_t mKind = 0;
    // Its share of the Main Buildings of the Phase, and of its land.
    double mShare = 0.0;
    double mLandShare = 0.0;
    PieceTechnique mTechnique = GridValues{};
    double mMainStreetM = 0.0;
    // Main Buildings for each square metre of District.
    double mDensity = 0.0;
};

// Works out the values of the `streets` of one District Kind with the facts of the Phase.
class StreetsReader {
public:
    StreetsReader(const RuleFile& file, std::size_t kind, std::uint64_t seed, FactValues facts,
                  const Place& place)
        : mKind(&file.mDistrictKinds[kind]), mEvaluator(file, kind, seed), mFacts(std::move(facts)),
          mPlace(place) {}

    // What the first case of `key` that applies gives, or none when it has no case that applies
    // or the District Kind has no `streets` with `key`.
    std::optional<NumberOrWord> ResultOf(std::string_view key) {
        const Cases<Value>* cases = CasesOf(mKind->mStreets, key);
        if (cases == nullptr) {
            return std::nullopt;
        }
        const std::optional<std::size_t> found = mEvaluator.FirstCase(*cases, key, mFacts, mPlace);
        if (!found.has_value()) {
            return std::nullopt;
        }
        return mEvaluator.ValueResult((*cases)[*found].mDo.mValue, mFacts, mPlace);
    }

    // The number that `key` gives, above 0, or from 0 when `fromZero` is set, or the mistake that
    // GrowLaterPhase returns.
    Result<double> Number(std::string_view key, bool fromZero = false) {
        const std::optional<NumberOrWord> result = ResultOf(key);
        const double* number = result.has_value() ? std::get_if<double>(&*result) : nullptr;
        if (number == nullptr || !(fromZero ? *number >= 0.0 : *number > 0.0) ||
            !MetresFitGrid(*number)) {
            return Mistake(std::format("The {} of the streets of the District Kind {} gives no "
                                       "number {} 0",
                                       key, mKind->mName, fromZero ? "from" : "above"));
        }
        return *number;
    }

    // The word that `technique` gives, or empty.
    std::string Technique() {
        const std::optional<NumberOrWord> word = ResultOf("technique");
        const std::string* text = word.has_value() ? std::get_if<std::string>(&*word) : nullptr;
        return text != nullptr ? *text : std::string();
    }

    [[nodiscard]] const DistrictKind& Kind() const noexcept { return *mKind; }

private:
    const DistrictKind* mKind;
    Evaluator mEvaluator;
    FactValues mFacts;
    Place mPlace;
};

// The street technique of the District Kind of `reader`, or the mistake GrowLaterPhase returns.
Result<PieceTechnique> ReadTechnique(StreetsReader& reader) {
    const std::string technique = reader.Technique();
    // Each value in the order of the table of the ticket; the first mistake is returned.
    const auto read = [&reader](std::string_view key, double& to, bool fromZero = false) {
        Result<double> number = reader.Number(key, fromZero);
        if (number.has_value()) {
            to = number.value();
        }
        return number;
    };
    if (technique == "grids_between_main_streets") {
        GridValues grid;
        for (Result<double> number :
             {read("block_length", grid.mBlockLengthM), read("block_depth", grid.mBlockDepthM),
              read("side_street", grid.mSideStreetM), read("wide_street", grid.mWideStreetM)}) {
            if (!number.has_value()) {
                return Unexpected(std::move(number).error());
            }
        }
        return PieceTechnique(grid);
    }
    if (technique == "cut_in_two") {
        CutValues cut;
        double rounds = 0.0;
        for (Result<double> number :
             {read("block_length", cut.mBlockLengthM), read("block_depth", cut.mBlockDepthM),
              read("street", cut.mStreetM), read("first_streets", cut.mFirstStreetsM),
              read("first_rounds", rounds), read("green_axis", cut.mGreenAxisM, true),
              read("axis_lean", cut.mAxisLeanPercent, true)}) {
            if (!number.has_value()) {
                return Unexpected(std::move(number).error());
            }
        }
        if (rounds < 1.0) {
            return Mistake(std::format("The first_rounds of the streets of the District Kind {} "
                                       "gives no whole number from 1",
                                       reader.Kind().mName));
        }
        cut.mFirstRounds = static_cast<std::size_t>(std::floor(rounds));
        return PieceTechnique(cut);
    }
    return Mistake(std::format("The District Kind {} lays out its streets as {}, but a Phase after "
                               "the first builds only grids_between_main_streets and cut_in_two",
                               reader.Kind().mName,
                               technique.empty() ? std::string("nothing") : technique));
}

// Main Buildings for each square metre of District of `kind`, as GrowLaterPhase says.
double DensityOf(const PieceTechnique& technique, const MainBuildingsFit& fit) {
    double lengthM = 0.0;
    double depthM = 0.0;
    if (const auto* grid = std::get_if<GridValues>(&technique)) {
        lengthM = grid->mBlockLengthM;
        depthM = grid->mBlockDepthM;
    } else if (const auto* cut = std::get_if<CutValues>(&technique)) {
        lengthM = cut->mBlockLengthM;
        depthM = cut->mBlockDepthM;
    }
    const double streetM = StreetWidthM(technique);
    const double withStreetsSquareM = (lengthM + streetM) * (depthM + streetM);
    if (fit.mPer == MainBuildingsPer::HundredMetresOfStreetFront) {
        return fit.mCount.mValue / 100.0 * (2.0 * (lengthM + depthM)) / withStreetsSquareM;
    }
    return fit.mCount.mValue / 10000.0 * (lengthM * depthM) / withStreetsSquareM;
}

// The District Kinds of `phase` with a share, with their values, or the mistake GrowLaterPhase
// returns.
Result<std::vector<PhaseKind>> ReadKinds(const ResolvedPhase& phase, const RuleFile& file,
                                         std::uint64_t seed, const Place& place) {
    std::vector<PhaseKind> kinds;
    const FactValues facts =
        EverywhereFacts(phase.mRank, phase.mRegion, static_cast<double>(phase.mMainBuildings),
                        static_cast<double>(phase.mSettlementMainBuildings));
    for (std::size_t index = 0; index < phase.mShares.size() && index < file.mDistrictKinds.size();
         ++index) {
        if (!(phase.mShares[index] > 0.0)) {
            continue;
        }
        const DistrictKind& kind = file.mDistrictKinds[index];
        if (!kind.mMainBuildingsFit.has_value()) {
            return Mistake(std::format("The District Kind {} doesn't say how many Main Buildings "
                                       "fit: it has neither main_buildings_per_100_m nor "
                                       "main_buildings_per_hectare",
                                       kind.mName));
        }
        StreetsReader reader(file, index, seed, facts, place);
        Result<PieceTechnique> technique = ReadTechnique(reader);
        if (!technique.has_value()) {
            return Unexpected(std::move(technique).error());
        }
        const Result<double> mainStreetM = reader.Number("main_street");
        if (!mainStreetM.has_value()) {
            return Unexpected(mainStreetM.error());
        }
        PhaseKind read{.mKind = index,
                       .mShare = phase.mShares[index],
                       .mTechnique = std::move(technique).value(),
                       .mMainStreetM = mainStreetM.value()};
        read.mDensity = DensityOf(read.mTechnique, *kind.mMainBuildingsFit);
        kinds.push_back(read);
    }
    return kinds;
}

// Whether `a` and `b` follow each other on `line`, either way.
bool FollowEachOther(const Path& line, const GridPoint& a, const GridPoint& b) {
    for (std::size_t i = 0; i + 1 < line.size(); ++i) {
        if ((line[i] == a && line[i + 1] == b) || (line[i] == b && line[i + 1] == a)) {
            return true;
        }
    }
    return false;
}

bool Holds(const Path& line, const GridPoint& point) {
    return std::ranges::find(line, point) != line.end();
}

// The road through the fields of a Main Street whose built part is `line`: from its last point on
// along `way`, kFieldRoadM long.
Path FieldRoad(const Path& line, const Path& way) {
    const PointM end = ToMetres(line.back());
    // The segment of the way nearest the end.
    std::size_t nearest = 0;
    double nearestM = -1.0;
    for (std::size_t i = 0; i + 1 < way.size(); ++i) {
        const double distanceM =
            DistanceBetweenM(end, NearestOnSegment(end, ToMetres(way[i]), ToMetres(way[i + 1])));
        if (nearestM < 0.0 || distanceM < nearestM) {
            nearest = i;
            nearestM = distanceM;
        }
    }
    Path road;
    PointM from = end;
    double leftM = kFieldRoadM;
    for (std::size_t i = nearest + 1; i < way.size() && leftM > 0.0; ++i) {
        const PointM to = ToMetres(way[i]);
        const double lengthM = DistanceBetweenM(from, to);
        if (lengthM >= leftM) {
            road.push_back(ToGrid(Moved(from, DirectionFrom(from, to), leftM)));
            break;
        }
        road.push_back(way[i]);
        leftM -= lengthM;
        from = to;
    }
    Path whole = line;
    for (const GridPoint& point : road) {
        if (point != whole.back()) {
            whole.push_back(point);
        }
    }
    return whole;
}

// The stretch of a Main Street of the Phase that lies on the road through the fields of an older
// one, which the older one keeps.
struct OlderStretch {
    // The points of the Main Street's line there, up to the last point of the older road where the
    // Phase reaches it.
    Path mLine = {};
    // The older street.
    std::size_t mOlder = 0;
    // The last point of the older road, where the new Main Street starts, when it is written.
    std::optional<GridPoint> mNewFrom = std::nullopt;
};

// What Growth writes of a later Phase besides the Phase itself.
struct PhaseWrite {
    std::vector<District> mDistricts = {};
    std::vector<Street> mStreets = {};
    // The Blocks of the green, each with the index of its District among mDistricts.
    std::vector<std::pair<std::size_t, Rings>> mGreen = {};
};

// One try: the outline it was laid out on, and what it writes.
struct LaidOut {
    PhaseWrite mWrite = {};
    double mLandSquareM = 0.0;
    std::vector<std::size_t> mSides = {};
    bool mIsFullRing = false;
};

// The rings of all of `areas`, one after the other.
std::vector<Ring> Flattened(const std::vector<Rings>& areas) {
    std::vector<Ring> rings;
    for (const Rings& area : areas) {
        rings.insert(rings.end(), area.begin(), area.end());
    }
    return rings;
}

double SquareMOf(std::span<const Ring> rings) {
    return TwiceAreaToSquareMetres(TwiceSignedArea(rings));
}

// Splits `ring` where it passes a point twice, as Clipper2 leaves two parts that touch at a point,
// into rings that pass none twice, and adds those of at least kLeastDistrictPartSquareM to `out`:
// a smaller one is a sliver that rounding left.
void SplitRing(const Ring& ring, std::vector<Ring>& out) {
    for (std::size_t i = 0; i < ring.size(); ++i) {
        for (std::size_t j = i + 1; j < ring.size(); ++j) {
            if (ring[i] != ring[j]) {
                continue;
            }
            const Ring loop(ring.begin() + static_cast<std::ptrdiff_t>(i),
                            ring.begin() + static_cast<std::ptrdiff_t>(j));
            Ring rest(ring.begin(), ring.begin() + static_cast<std::ptrdiff_t>(i));
            rest.insert(rest.end(), ring.begin() + static_cast<std::ptrdiff_t>(j), ring.end());
            SplitRing(loop, out);
            SplitRing(rest, out);
            return;
        }
    }
    const double squareM = TwiceAreaToSquareMetres(TwiceSignedArea(ring));
    if (ring.size() >= 3 &&
        (squareM >= kLeastDistrictPartSquareM || squareM <= -kLeastDistrictPartSquareM)) {
        out.push_back(ring);
    }
}

// `area` as areas whose rings pass no point twice: each outer ring with the holes inside it.
std::vector<Rings> Separated(const Rings& area) {
    std::vector<Ring> rings;
    for (const Ring& ring : area) {
        SplitRing(ring, rings);
    }
    std::vector<Rings> areas;
    std::vector<Ring> holes;
    for (Ring& ring : rings) {
        if (TwiceSignedArea(ring) > Int128{0}) {
            areas.push_back({std::move(ring)});
        } else {
            holes.push_back(std::move(ring));
        }
    }
    for (Ring& hole : holes) {
        for (Rings& outer : areas) {
            const auto inside = std::ranges::find_if(hole, [&](const GridPoint& point) {
                return Locate(outer.front(), point) != RingSide::OnEdge;
            });
            if (inside != hole.end() && Locate(outer.front(), *inside) == RingSide::Inside) {
                outer.push_back(std::move(hole));
                break;
            }
        }
    }
    for (Rings& outer : areas) {
        MakeCanonicalArea(outer);
    }
    return areas;
}

// The Districts of the Phase, as GrowLaterPhase says.
class DistrictMaker {
public:
    explicit DistrictMaker(const std::vector<Rings>& outline) : mOutline(Flattened(outline)) {}

    // A District: its kind and area.
    struct KindArea {
        std::size_t mKind = 0;
        Rings mArea = {};
    };

    // Adds the areas of kind `kind` from its pieces. False when Clipper2 failed.
    bool AddKind(std::size_t kind, std::span<const Ring> pieces) {
        if (pieces.empty()) {
            return true;
        }
        const std::optional<Rings> inside =
            Boolean(BooleanOperation::Intersection, pieces, mOutline);
        if (!inside.has_value()) {
            return false;
        }
        const std::optional<std::vector<Rings>> areas =
            BooleanAreas(BooleanOperation::Difference, *inside, mTaken);
        if (!areas.has_value()) {
            return false;
        }
        for (const Rings& area : *areas) {
            mAreas.push_back({.mKind = kind, .mArea = area});
            mTaken.insert(mTaken.end(), area.begin(), area.end());
        }
        return true;
    }

    // Gives what no piece covers to the areas it shares the longest edge with, the green first,
    // and joins the areas of each kind that touch: the Districts, the kinds in their order. None
    // when Clipper2 failed. `firstKind` takes the whole outline when there is no area at all.
    std::optional<std::vector<KindArea>> Districts(std::span<const Ring> green,
                                                   std::size_t firstKind) {
        const std::optional<std::vector<Rings>> left =
            BooleanAreas(BooleanOperation::Difference, mOutline, mTaken);
        if (!left.has_value()) {
            return std::nullopt;
        }
        if (mAreas.empty()) {
            for (const Rings& area : *left) {
                mAreas.push_back({.mKind = firstKind, .mArea = area});
            }
        }
        std::vector<std::vector<Ring>> added(mAreas.size());
        // Each piece by the areas as the pieces made them, so that the order doesn't count.
        const auto give = [&](const std::vector<Rings>& pieces) {
            for (const Rings& piece : pieces) {
                const std::optional<std::size_t> to = Neighbour(piece);
                if (!to.has_value()) {
                    return false;
                }
                added[*to].insert(added[*to].end(), piece.begin(), piece.end());
            }
            return true;
        };
        const std::vector<Ring> leftRings = Flattened(*left);
        std::vector<Ring> greenRings;
        if (!green.empty() && !mTaken.empty()) {
            const std::optional<std::vector<Rings>> greenLeft =
                BooleanAreas(BooleanOperation::Intersection, green, leftRings);
            if (!greenLeft.has_value() || !give(*greenLeft)) {
                return std::nullopt;
            }
            greenRings = Flattened(*greenLeft);
        }
        if (!mTaken.empty()) {
            const std::optional<std::vector<Rings>> rest =
                BooleanAreas(BooleanOperation::Difference, leftRings, greenRings);
            if (!rest.has_value() || !give(*rest)) {
                return std::nullopt;
            }
        }
        std::vector<KindArea> districts;
        for (std::size_t kind = 0; kind <= MostKind(); ++kind) {
            std::vector<Ring> rings;
            for (std::size_t i = 0; i < mAreas.size(); ++i) {
                if (mAreas[i].mKind == kind) {
                    rings.insert(rings.end(), mAreas[i].mArea.begin(), mAreas[i].mArea.end());
                    rings.insert(rings.end(), added[i].begin(), added[i].end());
                }
            }
            if (rings.empty()) {
                continue;
            }
            const std::optional<std::vector<Rings>> joined =
                BooleanAreas(BooleanOperation::Union, rings, {});
            if (!joined.has_value()) {
                return std::nullopt;
            }
            for (const Rings& area : *joined) {
                for (Rings& part : Separated(area)) {
                    districts.push_back({.mKind = kind, .mArea = std::move(part)});
                }
            }
        }
        return districts;
    }

private:
    [[nodiscard]] std::size_t MostKind() const noexcept {
        std::size_t most = 0;
        for (const KindArea& area : mAreas) {
            most = std::max(most, area.mKind);
        }
        return most;
    }

    // The area that shares the longest edge with `piece`, the first of those as long; the first
    // area when it shares none. None when Clipper2 failed.
    [[nodiscard]] std::optional<std::size_t> Neighbour(const Rings& piece) const {
        const std::optional<Rings> grown =
            OffsetRings(piece, MetresToGu(kSharedEdgeProbeM), OffsetJoin::Mitre);
        if (!grown.has_value()) {
            return std::nullopt;
        }
        std::size_t best = 0;
        double bestSquareM = 0.0;
        for (std::size_t i = 0; i < mAreas.size(); ++i) {
            const std::optional<Rings> common =
                Boolean(BooleanOperation::Intersection, *grown, mAreas[i].mArea);
            if (!common.has_value()) {
                return std::nullopt;
            }
            const double squareM = SquareMOf(*common);
            if (squareM > bestSquareM) {
                best = i;
                bestSquareM = squareM;
            }
        }
        return best;
    }

    std::vector<Ring> mOutline;
    std::vector<KindArea> mAreas;
    std::vector<Ring> mTaken;
};

// What GrowLaterPhase lays out for one outline, besides the Phase.
class TryLayout {
public:
    TryLayout(const Layout& layout, const LaterMainStreets& mainStreets,
              const PhaseOutline& outline, std::span<const PhaseKind> kinds, const RuleFile& file,
              std::uint64_t seed, std::size_t phase)
        : mLayout(&layout), mMain(&mainStreets), mOutline(&outline), mKinds(kinds), mFile(&file),
          mSeed(seed), mPhase(phase) {}

    // What it writes; none when Clipper2 failed.
    std::optional<PhaseWrite> Make() {
        AddMainStreets();
        const auto built = static_cast<std::size_t>(std::ranges::count_if(
            mOutline->mStreetOf, [](const auto& at) { return at.has_value(); }));
        std::vector<GridPoint> borderEnds;
        for (std::size_t i = built; i < mOutline->mStreets.size(); ++i) {
            mRound.push_back(mOutline->mStreets[i]);
            borderEnds.push_back(mOutline->mStreets[i].mCentreLine.front());
            borderEnds.push_back(mOutline->mStreets[i].mCentreLine.back());
        }
        CutNewRoads(borderEnds);
        mRound.insert(mRound.end(), mOutline->mLedOn.begin(), mOutline->mLedOn.end());
        for (Street& street : mRound) {
            MoveEndsBeside(street.mCentreLine);
        }
        FillSides();
        HoldEdgePoints();
        return Districts();
    }

private:
    // The Main Streets that the Phase builds, and the stretches of them that older ones keep.
    void AddMainStreets() {
        mMainHalfGu = MetresToGu(mMain->mWidthM / 2.0);
        const auto isBuilt = [&](std::size_t street) {
            return mOutline->mStreetOf[street].has_value();
        };
        for (std::size_t i = 0; i < mMain->mStreets.size(); ++i) {
            const std::optional<std::size_t>& of = mOutline->mStreetOf[i];
            if (!of.has_value()) {
                continue;
            }
            const LaterMainStreet& later = mMain->mStreets[i];
            const Street& outlined = mOutline->mStreets[*of];
            Path line = outlined.mCentreLine;
            // The Main Street whose older road through the fields this one starts on: itself, or,
            // for a fork, the one it forks off when that isn't built, since its line then runs
            // along that road up to the fork.
            const LaterMainStreet* goesOn = nullptr;
            if (later.mStart == MainStreetStart::GoesOn) {
                goesOn = &later;
            } else if (later.mStart == MainStreetStart::Fork && later.mForkOf.has_value() &&
                       !isBuilt(*later.mForkOf) &&
                       mMain->mStreets[*later.mForkOf].mStart == MainStreetStart::GoesOn) {
                goesOn = &mMain->mStreets[*later.mForkOf];
            }
            if (goesOn != nullptr && goesOn->mTakenPoints > 0 && goesOn->mOlder.has_value()) {
                // The older road through the fields stays as it is: the Main Street starts at its
                // last point, if the Phase reaches beyond it, or a fork where it parts.
                const GridPoint& last = goesOn->mWay[goesOn->mTakenPoints];
                auto at = std::ranges::find(line, last);
                const bool reaches = at != line.end();
                if (!reaches && goesOn != &later) {
                    at = std::ranges::find(line, later.mWay.front());
                }
                OlderStretch stretch{.mLine = Path(line.begin(), at == line.end() ? at : at + 1),
                                     .mOlder = *goesOn->mOlder};
                line = at == line.end() ? Path() : Path(at, line.end());
                if (reaches && line.size() >= 2) {
                    stretch.mNewFrom = last;
                }
                mStretches.push_back(std::move(stretch));
            }
            if (line.size() < 2) {
                continue;
            }
            if (later.mStart == MainStreetStart::NewRoad) {
                mNewRoads.push_back(mRound.size());
            }
            mRound.push_back({.mCentreLine = FieldRoad(line, later.mWay),
                              .mHalfWidthGu = outlined.mHalfWidthGu,
                              .mIsMainStreet = true});
        }
    }

    // A new road starts where it meets the border street, not on the old edge, so that it stays
    // off the older District.
    void CutNewRoads(std::span<const GridPoint> borderEnds) {
        for (const std::size_t index : mNewRoads) {
            Path& line = mRound[index].mCentreLine;
            const auto at = std::ranges::find_if(line, [&](const GridPoint& point) {
                return std::ranges::find(borderEnds, point) != borderEnds.end();
            });
            if (at != line.end() && at != line.begin() && line.end() - at >= 2) {
                line.erase(line.begin(), at);
            }
        }
    }

    // The stretch that holds `point`, if any.
    [[nodiscard]] const OlderStretch* StretchOf(const GridPoint& point) const {
        for (const OlderStretch& stretch : mStretches) {
            if (Holds(stretch.mLine, point)) {
                return &stretch;
            }
        }
        return nullptr;
    }

    // The stretch along which the edge from `a` to `b` runs, if any.
    [[nodiscard]] const OlderStretch* StretchAlong(const GridPoint& a, const GridPoint& b) const {
        for (const OlderStretch& stretch : mStretches) {
            if (FollowEachOther(stretch.mLine, a, b)) {
                return &stretch;
            }
        }
        return nullptr;
    }

    // Whether `point` stays where it is on a stretch: where the new Main Street starts.
    [[nodiscard]] bool StaysOn(const GridPoint& point) const {
        return std::ranges::any_of(
            mStretches, [&](const OlderStretch& stretch) { return stretch.mNewFrom == point; });
    }

    // The segment of the older street of `stretch` nearest `point`, the first of those as near.
    [[nodiscard]] std::size_t OlderSegment(const OlderStretch& stretch,
                                           const GridPoint& point) const {
        const Path& older = mLayout->mStreets[stretch.mOlder].mCentreLine;
        const PointM at = ToMetres(point);
        std::size_t nearest = 0;
        double nearestM = -1.0;
        for (std::size_t i = 0; i + 1 < older.size(); ++i) {
            const double distanceM = DistanceBetweenM(
                at, NearestOnSegment(at, ToMetres(older[i]), ToMetres(older[i + 1])));
            if (nearestM < 0.0 || distanceM < nearestM) {
                nearest = i;
                nearestM = distanceM;
            }
        }
        return nearest;
    }

    // `point`, on the older road of `stretch`, moved kShortOfOlderM off it, to its left as the
    // road runs when `left` is set, else to its right.
    [[nodiscard]] GridPoint Beside(const GridPoint& point, const OlderStretch& stretch,
                                   bool left) const {
        const Path& older = mLayout->mStreets[stretch.mOlder].mCentreLine;
        const std::size_t segment = OlderSegment(stretch, point);
        const Direction along =
            DirectionFrom(ToMetres(older[segment]), ToMetres(older[segment + 1]));
        const Direction off = left ? LeftOf(along) : Opposite(LeftOf(along));
        return ToGrid(Moved(ToMetres(point), off, kShortOfOlderM));
    }

    // How far `point` lies from the older road of `stretch`, in metres.
    [[nodiscard]] double OffM(const PointM& point, const OlderStretch& stretch) const {
        const Path& older = mLayout->mStreets[stretch.mOlder].mCentreLine;
        double nearestM = -1.0;
        for (std::size_t i = 0; i + 1 < older.size(); ++i) {
            const double distanceM = DistanceBetweenM(
                point, NearestOnSegment(point, ToMetres(older[i]), ToMetres(older[i + 1])));
            if (nearestM < 0.0 || distanceM < nearestM) {
                nearestM = distanceM;
            }
        }
        return nearestM;
    }

    // Where `chain`, which starts on the older road of `stretch`, first lies kShortOfOlderM off
    // it, and how many of its points after the first lie nearer; none when it never does.
    [[nodiscard]] std::optional<std::pair<GridPoint, std::size_t>>
    WalkOff(std::span<const GridPoint> chain, const OlderStretch& stretch) const {
        for (std::size_t k = 1; k < chain.size(); ++k) {
            const PointM to = ToMetres(chain[k]);
            if (OffM(to, stretch) < kShortOfOlderM) {
                continue;
            }
            const PointM from = ToMetres(chain[k - 1]);
            double low = 0.0;
            double high = 1.0;
            for (int step = 0; step < kWalkSteps; ++step) {
                const double middle = (low + high) / 2.0;
                (OffM(Between(from, to, middle), stretch) < kShortOfOlderM ? low : high) = middle;
            }
            return std::pair{ToGrid(Between(from, to, high)), k - 1};
        }
        return std::nullopt;
    }

    // Moves an end of `line` that lies on a stretch, but where no new Main Street starts, along
    // the line until it lies kShortOfOlderM off the older road, as the land beside it moves
    // (Beside), and drops the points it passes.
    void MoveEndsBeside(Path& line) const {
        const auto move = [&](Path& points) {
            const OlderStretch* stretch = StretchOf(points.front());
            if (points.size() < 2 || stretch == nullptr || StaysOn(points.front())) {
                return;
            }
            const auto walked = WalkOff(points, *stretch);
            if (walked.has_value() && walked->second + 2 <= points.size()) {
                points.erase(points.begin() + 1,
                             points.begin() + 1 + static_cast<std::ptrdiff_t>(walked->second));
                points.front() = walked->first;
                return;
            }
            const Path& older = mLayout->mStreets[stretch->mOlder].mCentreLine;
            const std::size_t segment = OlderSegment(*stretch, points.front());
            points.front() = Beside(points.front(), *stretch,
                                    Orientation(older[segment], older[segment + 1], points[1]) > 0);
        };
        move(line);
        std::ranges::reverse(line);
        move(line);
        std::ranges::reverse(line);
    }

    // `land` with its edges along older roads moved kShortOfOlderM beside them, each run of them a
    // street of its own, which `streets` gets. A point between two such edges moves square to the
    // road; one at the end of a run moves along its other edge, as the street there moves
    // (MoveEndsBeside), and the points it passes go.
    NewLand Beside(const NewLand& land, std::vector<Street>& streets) const {
        const std::size_t count = land.mRing.size();
        std::vector<bool> along(count, false);
        for (std::size_t i = 0; i < count; ++i) {
            along[i] = StretchAlong(land.mRing[i], land.mRing[(i + 1) % count]) != nullptr &&
                       land.mEdges[i].mHalfWidthGu.has_value();
        }
        // In each run of such edges, the first point between two of them that the older road
        // holds stays on it, so that the street beside the road meets it there.
        std::vector<bool> stays(count, false);
        for (std::size_t i = 0; i < count; ++i) {
            if (!along[i] || along[(i + count - 1) % count]) {
                continue;
            }
            for (std::size_t step = 1; step < count && along[(i + step) % count]; ++step) {
                const GridPoint& point = land.mRing[(i + step) % count];
                const OlderStretch* stretch = StretchOf(point);
                // Its neighbours move, so that the street beside the road runs along it nowhere.
                if (stretch != nullptr &&
                    Holds(mLayout->mStreets[stretch->mOlder].mCentreLine, point) &&
                    !StaysOn(land.mRing[(i + step - 1) % count]) &&
                    !StaysOn(land.mRing[(i + step + 1) % count])) {
                    stays[(i + step) % count] = true;
                    break;
                }
            }
        }
        std::vector<GridPoint> ring = land.mRing;
        std::vector<bool> gone(count, false);
        for (std::size_t i = 0; i < count; ++i) {
            const GridPoint& point = land.mRing[i];
            const OlderStretch* stretch = StretchOf(point);
            const std::size_t before = (i + count - 1) % count;
            if (stretch == nullptr || StaysOn(point) || stays[i] || (!along[i] && !along[before])) {
                continue;
            }
            if (along[i] != along[before]) {
                // Along the other edge, away from the road.
                std::vector<GridPoint> chain;
                for (std::size_t step = 0; step < count; ++step) {
                    const std::size_t j =
                        along[i] ? (i + count - step) % count : (i + step) % count;
                    if (step > 0 && (along[j] || along[(j + count - 1) % count])) {
                        break;
                    }
                    chain.push_back(land.mRing[j]);
                }
                const auto walked = WalkOff(chain, *stretch);
                if (walked.has_value()) {
                    ring[i] = walked->first;
                    for (std::size_t step = 1; step <= walked->second; ++step) {
                        gone[along[i] ? (i + count - step) % count : (i + step) % count] = true;
                    }
                    continue;
                }
            }
            const Path& older = mLayout->mStreets[stretch->mOlder].mCentreLine;
            const std::size_t segment = OlderSegment(*stretch, point);
            // The land lies to the left of its ring.
            const GridPoint& from = along[i] ? point : land.mRing[before];
            const GridPoint& to = along[i] ? land.mRing[(i + 1) % count] : point;
            const Direction road =
                DirectionFrom(ToMetres(older[segment]), ToMetres(older[segment + 1]));
            ring[i] = Beside(point, *stretch,
                             Dot(DirectionFrom(ToMetres(from), ToMetres(to)), road) > 0.0);
        }
        const std::int64_t halfGu = mMainHalfGu - MetresToGu(kShortOfOlderM);
        NewLand moved{.mRing = {}, .mEdges = {}, .mOlderStreets = land.mOlderStreets};
        std::vector<bool> movedAlong;
        for (std::size_t i = 0; i < count; ++i) {
            if (gone[i]) {
                continue;
            }
            moved.mRing.push_back(ring[i]);
            moved.mEdges.push_back(land.mEdges[i]);
            if (along[i]) {
                moved.mEdges.back().mHalfWidthGu = halfGu;
            }
            movedAlong.push_back(along[i]);
        }
        // Each run of edges beside an older road is a street.
        const std::size_t left = moved.mRing.size();
        for (std::size_t i = 0; i < left; ++i) {
            if (!movedAlong[i] || movedAlong[(i + left - 1) % left]) {
                continue;
            }
            Path line = {moved.mRing[i]};
            for (std::size_t j = i; movedAlong[j % left] && line.size() <= left; ++j) {
                const GridPoint& next = moved.mRing[(j + 1) % left];
                if (next != line.back()) {
                    line.push_back(next);
                }
            }
            if (line.size() >= 2) {
                streets.push_back({.mCentreLine = std::move(line),
                                   .mHalfWidthGu = halfGu,
                                   .mIsMainStreet = false});
            }
        }
        return moved;
    }

    // Fills the sides in order round the Centre.
    void FillSides() {
        const std::size_t count = mMain->mStreets.size();
        if (mOutline->mSides.empty()) {
            return;
        }
        std::vector<const SideLand*> order;
        for (std::size_t step = 0; step < count; ++step) {
            const std::size_t side = (mOutline->mSides.front() + step) % count;
            const auto land = std::ranges::find(mOutline->mLands, side, &SideLand::mSide);
            if (land != mOutline->mLands.end()) {
                order.push_back(&*land);
            }
        }
        double totalSquareM = 0.0;
        for (const SideLand* land : order) {
            totalSquareM += land->mSquareM;
        }
        // Where each kind's stretch of the land ends, going round.
        std::vector<double> kindEnds;
        double sum = 0.0;
        for (std::size_t k = 0; k < mKinds.size(); ++k) {
            sum += mKinds[k].mLandShare * totalSquareM;
            kindEnds.push_back(k + 1 == mKinds.size() ? totalSquareM : sum);
        }
        double sideStart = 0.0;
        std::size_t firstPiece = 0;
        for (const SideLand* side : order) {
            const NewLand land = Beside(side->mLand, mRound);
            const double sideEnd = sideStart + side->mSquareM;
            std::vector<LandKind> landKinds;
            std::vector<std::size_t> kindOf;
            double kindStart = 0.0;
            for (std::size_t k = 0; k < mKinds.size(); ++k) {
                const double from = std::max(kindStart, sideStart);
                const double to = std::min(kindEnds[k], sideEnd);
                kindStart = kindEnds[k];
                if (!(to > from)) {
                    continue;
                }
                landKinds.push_back(
                    {.mTechnique = mKinds[k].mTechnique, .mShare = (to - from) / side->mSquareM});
                kindOf.push_back(k);
            }
            sideStart = sideEnd;
            if (landKinds.empty()) {
                // Rounding left the side outside every stretch: the last kind's.
                landKinds.push_back({.mTechnique = mKinds.back().mTechnique, .mShare = 1.0});
                kindOf.push_back(mKinds.size() - 1);
            }
            // The shares of the side add up to 1 exactly.
            double others = 0.0;
            for (std::size_t k = 0; k + 1 < landKinds.size(); ++k) {
                others += landKinds[k].mShare;
            }
            landKinds.back().mShare = 1.0 - others;
            const FilledLand filled = FillLand(land, landKinds,
                                               {.mSeed = mSeed,
                                                .mPhase = mPhase,
                                                .mCentre = mMain->mCentre,
                                                .mFirstPiece = firstPiece});
            firstPiece += filled.mPieces.size();
            mFill.insert(mFill.end(), filled.mStreets.begin(), filled.mStreets.end());
            for (const FilledPiece& piece : filled.mPieces) {
                mPieces.emplace_back(kindOf[piece.mKind], piece.mRing);
            }
            mGreen.insert(mGreen.end(), filled.mGreen.begin(), filled.mGreen.end());
            for (const LandEdgePoint& point : filled.mEdgePoints) {
                mEdgePoints.push_back({.mFrom = land.mRing[point.mEdge],
                                       .mTo = land.mRing[(point.mEdge + 1) % land.mRing.size()],
                                       .mPoint = point.mPoint});
            }
        }
    }

    // Each street round the land holds the points where a new street ends on it.
    void HoldEdgePoints() {
        struct Insert {
            std::size_t mSegment = 0;
            std::uint64_t mSquaredFrom = 0;
            GridPoint mPoint = {};
        };
        std::vector<std::vector<Insert>> inserts(mRound.size());
        for (const EdgePoint& edge : mEdgePoints) {
            bool found = false;
            for (std::size_t s = 0; s < mRound.size() && !found; ++s) {
                const Path& line = mRound[s].mCentreLine;
                for (std::size_t i = 0; i + 1 < line.size(); ++i) {
                    if ((line[i] == edge.mFrom && line[i + 1] == edge.mTo) ||
                        (line[i] == edge.mTo && line[i + 1] == edge.mFrom)) {
                        if (edge.mPoint != line[i] && edge.mPoint != line[i + 1]) {
                            inserts[s].push_back(
                                {.mSegment = i,
                                 .mSquaredFrom = SquaredLength(line[i], edge.mPoint),
                                 .mPoint = edge.mPoint});
                        }
                        found = true;
                        break;
                    }
                }
            }
        }
        for (std::size_t s = 0; s < mRound.size(); ++s) {
            if (inserts[s].empty()) {
                continue;
            }
            std::ranges::sort(inserts[s], [](const Insert& a, const Insert& b) {
                return a.mSegment < b.mSegment ||
                       (a.mSegment == b.mSegment &&
                        (a.mSquaredFrom < b.mSquaredFrom ||
                         (a.mSquaredFrom == b.mSquaredFrom && a.mPoint < b.mPoint)));
            });
            const Path& line = mRound[s].mCentreLine;
            Path held;
            std::size_t next = 0;
            for (std::size_t i = 0; i < line.size(); ++i) {
                held.push_back(line[i]);
                for (; next < inserts[s].size() && inserts[s][next].mSegment == i; ++next) {
                    if (held.back() != inserts[s][next].mPoint) {
                        held.push_back(inserts[s][next].mPoint);
                    }
                }
            }
            mRound[s].mCentreLine = std::move(held);
        }
    }

    // The Districts and their green. None when Clipper2 failed.
    std::optional<PhaseWrite> Districts() {
        DistrictMaker maker(mOutline->mOutline);
        for (std::size_t k = 0; k < mKinds.size(); ++k) {
            std::vector<Ring> rings;
            for (const auto& [kind, ring] : mPieces) {
                if (kind == k) {
                    rings.push_back(ring);
                }
            }
            if (!maker.AddKind(k, rings)) {
                return std::nullopt;
            }
        }
        const std::optional<std::vector<DistrictMaker::KindArea>> districts =
            maker.Districts(mGreen, 0);
        if (!districts.has_value()) {
            return std::nullopt;
        }
        PhaseWrite write;
        for (const DistrictMaker::KindArea& area : *districts) {
            write.mDistricts.push_back(
                {.mOutline = area.mArea,
                 .mEra = mFile->mEra,
                 .mDistrictKind = mFile->mDistrictKinds[mKinds[area.mKind].mKind].mName,
                 .mPhase = static_cast<std::uint32_t>(mPhase)});
        }
        write.mStreets = std::move(mRound);
        write.mStreets.insert(write.mStreets.end(), mFill.begin(), mFill.end());
        if (!mGreen.empty() && !AddGreen(write)) {
            return std::nullopt;
        }
        return write;
    }

    // The green, without the land of all streets, as Blocks of the District that it lies in most.
    // False when Clipper2 failed.
    bool AddGreen(PhaseWrite& write) const {
        std::vector<Street> all = mLayout->mStreets;
        all.insert(all.end(), write.mStreets.begin(), write.mStreets.end());
        const std::optional<Rings> streetLand = StreetLand(all);
        if (!streetLand.has_value()) {
            return false;
        }
        const std::optional<std::vector<Rings>> greenAreas =
            BooleanAreas(BooleanOperation::Difference, mGreen, *streetLand);
        if (!greenAreas.has_value()) {
            return false;
        }
        for (const Rings& green : *greenAreas) {
            std::optional<std::size_t> best;
            double bestSquareM = 0.0;
            for (std::size_t d = 0; d < write.mDistricts.size(); ++d) {
                const std::optional<Rings> common =
                    Boolean(BooleanOperation::Intersection, green, write.mDistricts[d].mOutline);
                if (!common.has_value()) {
                    return false;
                }
                const double squareM = SquareMOf(*common);
                if (squareM > bestSquareM) {
                    best = d;
                    bestSquareM = squareM;
                }
            }
            if (!best.has_value()) {
                continue;
            }
            const std::optional<std::vector<Rings>> pieces = BooleanAreas(
                BooleanOperation::Intersection, green, write.mDistricts[*best].mOutline);
            if (!pieces.has_value()) {
                return false;
            }
            for (const Rings& piece : *pieces) {
                const std::optional<Rings> shrunk =
                    OffsetRings(piece, -MetresToGu(kThinGreenShrinkM), OffsetJoin::Mitre);
                if (!shrunk.has_value()) {
                    return false;
                }
                if (shrunk->empty()) {
                    continue;
                }
                for (Rings& part : Separated(piece)) {
                    write.mGreen.emplace_back(*best, std::move(part));
                }
            }
        }
        return true;
    }

    struct EdgePoint {
        GridPoint mFrom = {};
        GridPoint mTo = {};
        GridPoint mPoint = {};
    };

    const Layout* mLayout;
    const LaterMainStreets* mMain;
    const PhaseOutline* mOutline;
    std::span<const PhaseKind> mKinds;
    const RuleFile* mFile;
    std::uint64_t mSeed;
    std::size_t mPhase;
    // The streets round the land of the sides: the Main Streets, the border streets, the older
    // streets led on and the streets beside older roads, each holding where new streets end on it.
    std::vector<Street> mRound;
    // The indices in mRound of the new roads.
    std::vector<std::size_t> mNewRoads;
    // The streets of the sides.
    std::vector<Street> mFill;
    std::vector<OlderStretch> mStretches;
    // Half the width of a Main Street of the Phase, in grid units.
    std::int64_t mMainHalfGu = 0;
    std::vector<EdgePoint> mEdgePoints;
    std::vector<std::pair<std::size_t, Ring>> mPieces;
    std::vector<Ring> mGreen;
};

// Writes `phase` and `write` into `layout`.
void Write(Layout& layout, const Phase& phase, const PhaseWrite& write) {
    layout.mPhases.push_back(phase);
    const std::size_t firstDistrict = layout.mDistricts.size();
    layout.mDistricts.insert(layout.mDistricts.end(), write.mDistricts.begin(),
                             write.mDistricts.end());
    layout.mStreets.insert(layout.mStreets.end(), write.mStreets.begin(), write.mStreets.end());
    for (const auto& [district, area] : write.mGreen) {
        const auto block = static_cast<std::uint32_t>(layout.mBlocks.size());
        layout.mBlocks.push_back({.mDistrict = static_cast<std::uint32_t>(firstDistrict + district),
                                  .mArea = area,
                                  .mAmenity = AmenityKind::Green});
        layout.mOpenLand.push_back(
            {.mKind = OpenLandKind::Green, .mBlock = block, .mLot = std::nullopt, .mArea = area});
    }
}

} // namespace

Result<LaterPhaseChoice> GrowLaterPhase(Layout& layout, const ResolvedPhase& phase,
                                        std::span<const RuleFile> files,
                                        const SettlementSettings& settings, PhaseEstimate estimate,
                                        Executor* executor, LogSink* logSink,
                                        const std::atomic<bool>* stop) noexcept {
    CITY_GRAMMAR_ASSERT(!layout.mPhases.empty(), "a later Phase grows from an earlier one");
    CITY_GRAMMAR_ASSERT(estimate != nullptr,
                        "a later Phase needs an estimate of its Main Buildings");
    CITY_GRAMMAR_ASSERT(phase.mRuleFile < files.size(), "the Phase's Rule File is among the files");
    const std::size_t phaseIndex = layout.mPhases.size();
    const RuleFile& file = files[phase.mRuleFile];
    const std::uint64_t seed = settings.mSeed;
    Result<std::vector<PhaseKind>> read =
        ReadKinds(phase, file, seed, {.mPhase = phaseIndex, .mDistrict = layout.mDistricts.size()});
    if (!read.has_value()) {
        return Unexpected(std::move(read).error());
    }
    std::vector<PhaseKind> kinds = std::move(read).value();
    if (kinds.empty()) {
        return Mistake(std::format("No District Kind of the Era {} has a share of Phase {}.",
                                   file.mEra, phaseIndex + 1));
    }
    const auto asked = static_cast<double>(phase.mMainBuildings);
    double landSquareM = 0.0;
    double landShares = 0.0;
    double mainStreetM = 0.0;
    for (PhaseKind& kind : kinds) {
        landSquareM += asked * kind.mShare / kind.mDensity;
        kind.mLandShare = kind.mShare / kind.mDensity;
        landShares += kind.mLandShare;
        mainStreetM = std::max(mainStreetM, kind.mMainStreetM);
    }
    for (PhaseKind& kind : kinds) {
        kind.mLandShare /= landShares;
    }

    const Ring oldEdge = OldEdgeOf(layout);
    if (oldEdge.size() < 3) {
        Log(logSink, LogLevel::Error, LogSource::Settlement,
            "The old edge of Phase {} could not be worked out, so Growth made nothing.",
            phaseIndex + 1);
        return Mistake("Growth could not work out the old edge of the later Phase");
    }
    const double oldSquareM = TwiceAreaToSquareMetres(TwiceSignedArea(oldEdge));
    const LaterMainStreets mainStreets = PlanMainStreets(
        layout, {.mSeed = seed,
                 .mPhase = phaseIndex,
                 .mWidthM = mainStreetM,
                 .mReachM = kPlannedReach * std::sqrt((landSquareM + oldSquareM) / kPi)});

    const Phase written{.mEra = phase.mEra,
                        .mRank = std::string(RankWord(phase.mRank)),
                        .mMainBuildingsAsked = static_cast<std::uint32_t>(phase.mMainBuildings),
                        .mMainBuildingsMade = 0};
    std::optional<LaidOut> best;
    double bestMiss = 0.0;
    LaterPhaseChoice choice;
    for (std::size_t attempt = 0; attempt < kLaterPhaseTries; ++attempt) {
        if (attempt > 0 && IsStopped(stop)) {
            break;
        }
        const Result<PhaseOutline> outline = OutlinePhase(layout, mainStreets,
                                                          {.mLandSquareM = landSquareM,
                                                           .mSeed = seed,
                                                           .mPhase = phaseIndex,
                                                           .mIsBorough = settings.mBorough,
                                                           .mValues = kBlockOutline});
        if (!outline.has_value()) {
            if (!best.has_value()) {
                return Unexpected(outline.error());
            }
            break;
        }
        std::optional<PhaseWrite> write =
            TryLayout(layout, mainStreets, outline.value(), kinds, file, seed, phaseIndex).Make();
        if (!write.has_value()) {
            Log(logSink, LogLevel::Error, LogSource::Settlement,
                "The land of Phase {} could not be worked out, so Growth made nothing.",
                phaseIndex + 1);
            return Mistake("Growth could not work out the land of the later Phase");
        }
        Layout tried = layout;
        Write(tried, written, *write);
        const double estimated = estimate(tried, static_cast<std::uint32_t>(phaseIndex), files,
                                          settings, executor, logSink);
        ++choice.mTries;
        const double miss = (estimated / asked) - 1.0;
        Log(logSink, LogLevel::Debug, LogSource::Settlement,
            "Growth tried {:.0f} m² for Phase {}: about {:.0f} of {} Main Buildings.", landSquareM,
            phaseIndex + 1, estimated, phase.mMainBuildings);
        if (!best.has_value() || std::abs(miss) < std::abs(bestMiss)) {
            best = LaidOut{.mWrite = std::move(*write),
                           .mLandSquareM = landSquareM,
                           .mSides = outline.value().mSides,
                           .mIsFullRing = outline.value().mIsFullRing};
            bestMiss = miss;
            choice.mEstimate = estimated;
        }
        if (std::abs(miss) < kLaterPhaseMiss) {
            break;
        }
        double correction = kLargestCorrection;
        if (estimated > 0.0) {
            correction = asked / estimated;
            if (attempt >= kWholeCorrections) {
                correction = std::sqrt(correction);
            }
        }
        landSquareM *= std::clamp(correction, kLeastCorrection, kLargestCorrection);
    }
    if (!best.has_value()) {
        // The first try either is kept or returns its error, so this can't happen.
        return Mistake("Growth laid out no try of the later Phase");
    }
    Write(layout, written, best->mWrite);
    choice.mLandSquareM = best->mLandSquareM;
    choice.mSides = best->mSides;
    choice.mIsFullRing = best->mIsFullRing;
    return choice;
}

} // namespace CityGrammar::Detail
