#include "Growth/LaterPhase.hpp"

#include "Basics/Assert.hpp"
#include "Basics/Logging.hpp"
#include "Basics/Stop.hpp"
#include "Geometry/Clipper.hpp"
#include "Geometry/Grid.hpp"
#include "Geometry/Polygon.hpp"
#include "Geometry/Rings.hpp"
#include "Growth/BesideOlderRoads.hpp"
#include "Growth/CentreForms.hpp"
#include "Growth/CentreSquare.hpp"
#include "Growth/ConvexPieces.hpp"
#include "Growth/CutInTwo.hpp"
#include "Growth/Directions.hpp"
#include "Growth/FillLand.hpp"
#include "Growth/GridStreets.hpp"
#include "Growth/MainStreetThroughCentre.hpp"
#include "Growth/MainStreets.hpp"
#include "Growth/PhaseOutline.hpp"
#include "Growth/PhasePark.hpp"
#include "Growth/PhaseStreets.hpp"
#include "Growth/Phases.hpp"
#include "Growth/PieceStreets.hpp"
#include "Growth/PlainRows.hpp"
#include "Growth/SeparateAreas.hpp"
#include "Growth/StreetNet.hpp"
#include "Growth/StreetsValues.hpp"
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
#include <map>
#include <numbers>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

namespace CityGrammar::Detail {

namespace {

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
    // Whether the short sides of its Blocks get no Lots.
    bool mShortSidesGetNoLots = false;
    // Main Buildings for each square metre of District.
    double mMainBuildingsPerSquareM = 0.0;
    // The width of its park, for `cut_in_two` alone (ParkWidthOf).
    std::optional<double> mParkWidthM = std::nullopt;
};

// The number that `key` of the streets of `kind` gives, above 0, or from 0 when `fromZero` is
// set, or the mistake that GrowLaterPhase returns.
Result<double> StreetsNumber(const DistrictKind& kind, ValueReader& reader, std::string_view key,
                             bool fromZero = false) {
    const Cases<Value>* cases = CasesOf(kind.mStreets, key);
    const std::optional<NumberOrWord> result =
        cases != nullptr ? reader.ResultOf(*cases, key) : std::optional<NumberOrWord>();
    const double* number = result.has_value() ? std::get_if<double>(&*result) : nullptr;
    if (number == nullptr || !(fromZero ? *number >= 0.0 : *number > 0.0) ||
        !MetresFitGrid(*number)) {
        return Mistake(std::format("The {} of the streets of the District Kind {} gives no "
                                   "number {} 0",
                                   key, kind.mName, fromZero ? "from" : "above"));
    }
    return *number;
}

// The street technique of `kind`, or the mistake GrowLaterPhase returns.
Result<PieceTechnique> ReadTechnique(const DistrictKind& kind, ValueReader& reader) {
    const std::string technique = StreetTechnique(kind, reader);
    // Each value in the order of the table of the ticket; the first mistake is returned.
    const auto read = [&](std::string_view key, double& to, bool fromZero = false) {
        Result<double> number = StreetsNumber(kind, reader, key, fromZero);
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
                                       kind.mName));
        }
        cut.mFirstRounds = static_cast<std::size_t>(std::floor(rounds));
        return PieceTechnique(cut);
    }
    if (technique == "plain_rows") {
        PlainRowsValues plain;
        for (Result<double> number :
             {read("block_length", plain.mBlockLengthM), read("street", plain.mStreetM)}) {
            if (!number.has_value()) {
                return Unexpected(std::move(number).error());
            }
        }
        return PieceTechnique(plain);
    }
    return Mistake(std::format("The District Kind {} lays out its streets as {}, but a Phase after "
                               "the first builds only grids_between_main_streets, cut_in_two and "
                               "plain_rows",
                               kind.mName, technique.empty() ? std::string("nothing") : technique));
}

// Main Buildings for each square metre of District of `kind`, as GrowLaterPhase says.
double MainBuildingsPerSquareMOf(const PieceTechnique& technique, const MainBuildingsFit& fit,
                                 bool shortSidesGetNoLots) {
    double lengthM = 0.0;
    double depthM = 0.0;
    if (const auto* grid = std::get_if<GridValues>(&technique)) {
        lengthM = grid->mBlockLengthM;
        depthM = grid->mBlockDepthM;
    } else if (const auto* cut = std::get_if<CutValues>(&technique)) {
        lengthM = cut->mBlockLengthM;
        depthM = cut->mBlockDepthM;
    } else if (const auto* plain = std::get_if<PlainRowsValues>(&technique)) {
        lengthM = plain->mBlockLengthM;
        depthM = kPlainBlockDepthM;
    }
    const double streetM = StreetWidthM(technique);
    const double withStreetsSquareM = (lengthM + streetM) * (depthM + streetM);
    if (fit.mPer == MainBuildingsPer::HundredMetresOfStreetFront) {
        const double frontM = 2.0 * (shortSidesGetNoLots ? lengthM : lengthM + depthM);
        return fit.mCount.mValue / 100.0 * frontM / withStreetsSquareM;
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
        ValueReader reader(file, index, seed, facts, place);
        Result<PieceTechnique> technique = ReadTechnique(kind, reader);
        if (!technique.has_value()) {
            return Unexpected(std::move(technique).error());
        }
        const Result<double> mainStreetM = MainStreetWidth(kind, reader);
        if (!mainStreetM.has_value()) {
            return Unexpected(mainStreetM.error());
        }
        PhaseKind read{.mKind = index,
                       .mShare = phase.mShares[index],
                       .mTechnique = std::move(technique).value(),
                       .mMainStreetM = mainStreetM.value(),
                       .mShortSidesGetNoLots = ShortSidesGetNoLots(kind)};
        read.mMainBuildingsPerSquareM = MainBuildingsPerSquareMOf(
            read.mTechnique, *kind.mMainBuildingsFit, read.mShortSidesGetNoLots);
        if (std::holds_alternative<CutValues>(read.mTechnique)) {
            read.mParkWidthM = ParkWidthOf(kind, reader);
        }
        kinds.push_back(read);
    }
    return kinds;
}

// The road through the fields of a Main Street whose built part is `line`: from its last point on
// along `way`, kFieldRoadM long.
Path FieldRoad(const Path& line, const Path& way) {
    const PointM end = ToMetres(line.back());
    const std::size_t nearest = NearestSegment(way, end).first;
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

// What Growth writes of a later Phase besides the Phase itself.
struct PhaseWrite {
    std::vector<District> mDistricts = {};
    std::vector<Street> mStreets = {};
    // The Blocks of the green, each with the index of its District among mDistricts.
    std::vector<std::pair<std::size_t, Rings>> mGreen = {};
    // The Block of the park, with the index of its District among mDistricts.
    std::optional<std::pair<std::size_t, Rings>> mPark = std::nullopt;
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
                for (Rings& part : SeparateAreas(area)) {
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

// Whether every District Kind of `kinds` lays out `plain_rows`.
bool AllPlainRows(std::span<const PhaseKind> kinds) {
    return !kinds.empty() && std::ranges::all_of(kinds, [](const PhaseKind& kind) {
        return std::holds_alternative<PlainRowsValues>(kind.mTechnique);
    });
}

// The values of the outline of a later Phase of `kinds`: kPlainRowsOutline when all lay out
// `plain_rows`, else kBlockOutline.
OutlineValues PhaseOutlineValues(std::span<const PhaseKind> kinds) {
    return AllPlainRows(kinds) ? kPlainRowsOutline : kBlockOutline;
}

// What GrowLaterPhase lays out for one outline, besides the Phase.
class TryLayout {
public:
    TryLayout(const Layout& layout, const LaterMainStreets& mainStreets,
              const PhaseOutline& outline, std::span<const PhaseKind> kinds, const RuleFile& file,
              std::uint64_t seed, std::size_t phase, bool borough)
        : mLayout(&layout), mMain(&mainStreets), mOutline(&outline), mKinds(kinds), mFile(&file),
          mSeed(seed), mPhase(phase), mBorough(borough),
          mPieceLimits(AllPlainRows(kinds) ? kPlainPieceLimits : PieceLimits{}),
          mOlder(layout.mStreets, layout.mFootprints) {}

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
        LeadToCentre(borderEnds);
        mRound.insert(mRound.end(), mOutline->mLedOn.begin(), mOutline->mLedOn.end());
        for (Street& street : mRound) {
            mOlder.MoveEndsBeside(street.mCentreLine);
        }
        if (!FillSides()) {
            return std::nullopt;
        }
        HoldEdgePoints();
        LinkToOlder();
        MergeNearPoints(mLayout->mStreets, mRound, mFill);
        CutCrossingRunOuts(mLayout->mStreets, mRound, mFill, mOutline->mOutline);
        if (!TurnOntoOlderStreets(mLayout->mStreets, mRound, mFill, mLayout->mFootprints)) {
            return std::nullopt;
        }
        return Districts();
    }

private:
    // The Main Streets that the Phase builds, and the stretches of them that older ones keep.
    void AddMainStreets() {
        mMainHalfGu = MetresToGu(mMain->mWidthM / 2.0);
        for (std::size_t i = 0; i < mMain->mStreets.size(); ++i) {
            const std::optional<std::size_t>& of = mOutline->mStreetOf[i];
            if (!of.has_value()) {
                continue;
            }
            const LaterMainStreet& later = mMain->mStreets[i];
            const Street& outlined = mOutline->mStreets[*of];
            Path line = outlined.mCentreLine;
            if (later.mStart == MainStreetStart::GoesOn && later.mTakenPoints > 0 &&
                later.mOlder.has_value()) {
                // The older road through the fields stays as it is: the Main Street starts at its
                // last point, if the Phase reaches beyond it.
                const GridPoint& last = later.mWay[later.mTakenPoints];
                const auto at = std::ranges::find(line, last);
                const bool reaches = at != line.end();
                OlderStretch stretch{.mLine = Path(line.begin(), reaches ? at + 1 : at),
                                     .mOlder = *later.mOlder};
                line = Path(at, line.end());
                if (line.size() >= 2) {
                    stretch.mNewFrom = last;
                }
                mOlder.Add(std::move(stretch));
            }
            if (line.size() < 2) {
                continue;
            }
            if (later.mOfCentre && mBorough) {
                mCentreRoads.push_back(mRound.size());
            } else if (later.mStart == MainStreetStart::NewRoad) {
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

    // In a Borough, a Main Street of the Centre runs on from where it meets the border street to
    // the Centre, where it meets the others: the Centre is an ordinary junction.
    void LeadToCentre(std::span<const GridPoint> borderEnds) {
        for (const std::size_t index : mCentreRoads) {
            Path& line = mRound[index].mCentreLine;
            const auto at = std::ranges::find_if(line, [&](const GridPoint& point) {
                return std::ranges::find(borderEnds, point) != borderEnds.end();
            });
            Path led{mMain->mCentre};
            led.insert(led.end(), at != line.end() ? at : line.begin(), line.end());
            if (led[1] == led[0]) {
                led.erase(led.begin());
            }
            line = std::move(led);
        }
    }

    // Adds the links (StreetBeside::mLink) that the new streets need so that each connects to the
    // older ones through points they share: where a new street beside an older road has no
    // connection yet, its link, in their order.
    void LinkToOlder() {
        // The streets by the network they are in, each named by its first street, and one for the
        // older ones together.
        std::map<GridPoint, std::size_t> networkOf;
        std::vector<std::size_t> joined;
        const auto root = [&](std::size_t network) {
            while (joined[network] != network) {
                network = joined[network];
            }
            return network;
        };
        const auto add = [&](const Path& line, std::size_t network) {
            for (const GridPoint& point : line) {
                const auto [at, isNew] = networkOf.emplace(point, network);
                const std::size_t a = root(at->second);
                const std::size_t b = root(network);
                joined[std::max(a, b)] = std::min(a, b);
            }
        };
        joined.push_back(0);
        for (const Street& street : mLayout->mStreets) {
            add(street.mCentreLine, 0);
        }
        for (const std::vector<Street>* streets : {&mRound, &mFill}) {
            for (const Street& street : *streets) {
                joined.push_back(joined.size());
                add(street.mCentreLine, joined.size() - 1);
            }
        }
        for (Street& link : mLinks) {
            if (root(networkOf.at(link.mCentreLine.front())) != 0) {
                add(link.mCentreLine, root(networkOf.at(link.mCentreLine.front())));
                mRound.push_back(std::move(link));
            }
        }
    }

    // Fills the sides in order round the Centre. False when Clipper2 failed.
    [[nodiscard]] bool FillSides() {
        const std::size_t count = mMain->mStreets.size();
        if (mOutline->mSides.empty()) {
            return true;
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
        // The land of each side, shared out, before any is filled, so that the park is chosen
        // among the pieces of all of them (Growth/PhasePark.hpp).
        std::vector<NewLand> lands;
        lands.reserve(order.size());
        std::vector<SharedLand> shares;
        std::vector<ParkSideLand> parkSides;
        for (const SideLand* side : order) {
            std::optional<LandBeside> beside =
                mOlder.Beside(side->mLand, mMainHalfGu - MetresToGu(kShortOfOlderM));
            if (!beside.has_value()) {
                return false;
            }
            for (StreetBeside& street : beside->mStreets) {
                mRound.push_back(std::move(street.mStreet));
                mLinks.push_back(std::move(street.mLink));
            }
            lands.push_back(std::move(beside->mLand));
            const NewLand& land = lands.back();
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
            shares.emplace_back(land, landKinds,
                                LandKey{.mSeed = mSeed,
                                        .mPhase = mPhase,
                                        .mCentre = mMain->mCentre,
                                        .mFirstPiece = firstPiece},
                                mPieceLimits);
            firstPiece += shares.back().PieceCount();
            parkSides.push_back({.mLand = nullptr, .mKindOf = std::move(kindOf)});
        }
        std::vector<ParkKind> parkKinds;
        for (const PhaseKind& kind : mKinds) {
            const auto* cut = std::get_if<CutValues>(&kind.mTechnique);
            parkKinds.push_back(
                {.mWidthM = kind.mParkWidthM, .mValues = cut != nullptr ? *cut : CutValues{}});
        }
        for (std::size_t i = 0; i < shares.size(); ++i) {
            parkSides[i].mLand = &shares[i];
        }
        std::optional<PhasePark> park = ChoosePark(parkSides, parkKinds, mPhase == 0);
        for (std::size_t i = 0; i < shares.size(); ++i) {
            const NewLand& land = lands[i];
            const std::vector<std::size_t>& kindOf = parkSides[i].mKindOf;
            const bool hasPark = park.has_value() && park->mSide == i;
            const FilledLand filled =
                shares[i].Fill(hasPark ? std::optional<PieceFill>(park->mFill) : std::nullopt);
            const std::size_t firstFill = mFill.size();
            mFill.insert(mFill.end(), filled.mStreets.begin(), filled.mStreets.end());
            if (hasPark) {
                if (const std::optional<std::size_t>& axis = park->mFill.mStreets.mGreenAxis;
                    axis.has_value()) {
                    mFill[firstFill + filled.mPieces[park->mFill.mPiece].mFirstStreet + *axis]
                        .mIsGreenAxis = true;
                }
                mParkArea = std::move(park->mArea);
            }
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
        return true;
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
            for (std::size_t s = 0; s < mRound.size(); ++s) {
                const Path& line = mRound[s].mCentreLine;
                const std::optional<std::size_t> i = SegmentBetween(line, edge.mFrom, edge.mTo);
                if (!i.has_value()) {
                    continue;
                }
                if (edge.mPoint != line[*i] && edge.mPoint != line[*i + 1]) {
                    inserts[s].push_back({.mSegment = *i,
                                          .mSquaredFrom = SquaredLength(line[*i], edge.mPoint),
                                          .mPoint = edge.mPoint});
                }
                break;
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
        if (!mParkArea.empty()) {
            std::vector<Street> all = mLayout->mStreets;
            all.insert(all.end(), write.mStreets.begin(), write.mStreets.end());
            std::optional<std::optional<std::pair<std::size_t, Rings>>> park =
                ParkBlockOf(mParkArea, all, write.mDistricts, write.mGreen);
            if (!park.has_value()) {
                return std::nullopt;
            }
            write.mPark = std::move(*park);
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
                    OffsetRings(piece, -MetresToGu(kThinPieceShrinkM), OffsetJoin::Mitre);
                if (!shrunk.has_value()) {
                    return false;
                }
                if (shrunk->empty()) {
                    continue;
                }
                for (Rings& part : SeparateAreas(piece)) {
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
    bool mBorough;
    PieceLimits mPieceLimits;
    // The streets round the land of the sides: the Main Streets, the border streets, the older
    // streets led on and the streets beside older roads, each holding where new streets end on it.
    std::vector<Street> mRound;
    // The indices in mRound of the new roads, and of the Main Streets of the Centre in a Borough.
    std::vector<std::size_t> mNewRoads;
    std::vector<std::size_t> mCentreRoads;
    // The streets of the sides.
    std::vector<Street> mFill;
    // The older roads that Main Streets of the Phase take over.
    OlderRoads mOlder;
    // For each street beside an older road, the one that would link it to the road.
    std::vector<Street> mLinks;
    // Half the width of a Main Street of the Phase, in grid units.
    std::int64_t mMainHalfGu = 0;
    std::vector<EdgePoint> mEdgePoints;
    std::vector<std::pair<std::size_t, Ring>> mPieces;
    std::vector<Ring> mGreen;
    // The park's area as ParkAndAxis gives it, empty without a park.
    Rings mParkArea;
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
    if (write.mPark.has_value()) {
        const auto& [district, area] = *write.mPark;
        const auto block = static_cast<std::uint32_t>(layout.mBlocks.size());
        layout.mBlocks.push_back({.mDistrict = static_cast<std::uint32_t>(firstDistrict + district),
                                  .mArea = area,
                                  .mAmenity = AmenityKind::Park});
        layout.mOpenLand.push_back(
            {.mKind = OpenLandKind::Green, .mBlock = block, .mLot = std::nullopt, .mArea = area});
    }
}

// The District Kinds of a Phase with their shares of its land, the land it asks for and the width
// of its Main Streets, as GrowLaterPhase says.
struct KindsAndLand {
    std::vector<PhaseKind> mKinds = {};
    double mLandSquareM = 0.0;
    double mMainStreetM = 0.0;
};

// The District Kinds of `phase`, Phase `phaseIndex` whose first District is `firstDistrict`, or the
// mistake GrowLaterPhase returns.
Result<KindsAndLand> ReadKindsAndLand(const ResolvedPhase& phase, const RuleFile& file,
                                      std::uint64_t seed, std::size_t phaseIndex,
                                      std::size_t firstDistrict) {
    Result<std::vector<PhaseKind>> read =
        ReadKinds(phase, file, seed, {.mPhase = phaseIndex, .mDistrict = firstDistrict});
    if (!read.has_value()) {
        return Unexpected(std::move(read).error());
    }
    KindsAndLand result{.mKinds = std::move(read).value()};
    if (result.mKinds.empty()) {
        return Mistake(std::format("No District Kind of the Era {} has a share of Phase {}.",
                                   file.mEra, phaseIndex + 1));
    }
    const auto asked = static_cast<double>(phase.mMainBuildings);
    double landShares = 0.0;
    for (PhaseKind& kind : result.mKinds) {
        result.mLandSquareM += asked * kind.mShare / kind.mMainBuildingsPerSquareM;
        kind.mLandShare = kind.mShare / kind.mMainBuildingsPerSquareM;
        landShares += kind.mLandShare;
        result.mMainStreetM = std::max(result.mMainStreetM, kind.mMainStreetM);
    }
    for (PhaseKind& kind : result.mKinds) {
        kind.mLandShare /= landShares;
    }
    return result;
}

// Whether a District Kind of `file` has an Amenity line `church`.
bool BuildsChurches(const RuleFile& file) {
    return std::ranges::any_of(file.mDistrictKinds, [](const DistrictKind& kind) {
        return std::ranges::any_of(kind.mAmenities, [](const AmenityDefinition& amenity) {
            return amenity.mKind == AmenityKind::Church;
        });
    });
}

// What GrowOutwards grows from besides the Layout.
struct GrowFrom {
    // The index of the Phase in Layout::mPhases.
    std::size_t mPhase = 0;
    // The directions of the Main Streets of the Centre, for a first Phase that grows as a later
    // one; else empty.
    std::vector<Direction> mCentreStreets = {};
    OutlineValues mValues = kBlockOutline;
    // For a first Phase that grows along one Main Street through the Centre, its sketch; else none.
    const MainStreetSketch* mMainStreet = nullptr;
};

// Steps 1 to 5 of GrowLaterPhase for `kinds`, from the old edge of `layout` outwards.
Result<LaterPhaseChoice> GrowOutwards(Layout& layout, const ResolvedPhase& phase,
                                      KindsAndLand kinds, const GrowFrom& from,
                                      std::span<const RuleFile> files,
                                      const SettlementSettings& settings, PhaseEstimate estimate,
                                      Executor* executor, LogSink* logSink,
                                      const std::atomic<bool>* stop) {
    const std::size_t phaseIndex = from.mPhase;
    const RuleFile& file = files[phase.mRuleFile];
    const std::uint64_t seed = settings.mSeed;
    const auto asked = static_cast<double>(phase.mMainBuildings);
    double landSquareM = kinds.mLandSquareM;

    const Ring oldEdge = from.mMainStreet != nullptr ? Ring{} : OldEdgeOf(layout);
    if (from.mMainStreet == nullptr && oldEdge.size() < 3) {
        Log(logSink, LogLevel::Error, LogSource::Settlement,
            "The old edge of Phase {} could not be worked out, so Growth made nothing.",
            phaseIndex + 1);
        return Mistake("Growth could not work out the old edge of the later Phase");
    }
    const double oldSquareM = TwiceAreaToSquareMetres(TwiceSignedArea(oldEdge));
    const LaterMainStreets mainStreets =
        from.mMainStreet != nullptr
            ? ArmsOfMainStreet(*from.mMainStreet, layout.mCentre, kinds.mMainStreetM)
            : PlanMainStreets(layout,
                              {.mSeed = seed,
                               .mPhase = phaseIndex,
                               .mWidthM = kinds.mMainStreetM,
                               .mReachM = kPlannedReach *
                                          std::sqrt((landSquareM + oldSquareM) / std::numbers::pi),
                               .mCentreStreets = from.mCentreStreets});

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
        const OutlineRequest request{.mLandSquareM = landSquareM,
                                     .mSeed = seed,
                                     .mPhase = phaseIndex,
                                     .mIsBorough = settings.mBorough,
                                     .mValues = from.mValues};
        const Result<PhaseOutline> outline =
            from.mMainStreet != nullptr
                ? OutlineAlongMainStreet(*from.mMainStreet, mainStreets, request)
                : OutlinePhase(layout, mainStreets, request);
        if (!outline.has_value()) {
            if (!best.has_value()) {
                return Unexpected(outline.error());
            }
            break;
        }
        std::optional<PhaseWrite> write =
            TryLayout(layout, mainStreets, outline.value(), kinds.mKinds, file, seed, phaseIndex,
                      settings.mBorough)
                .Make();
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
    choice.mOutlineValues = from.mValues;
    return choice;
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
    Result<KindsAndLand> kinds = ReadKindsAndLand(phase, files[phase.mRuleFile], settings.mSeed,
                                                  phaseIndex, layout.mDistricts.size());
    if (!kinds.has_value()) {
        return Unexpected(std::move(kinds).error());
    }
    const OutlineValues values = PhaseOutlineValues(kinds.value().mKinds);
    return GrowOutwards(layout, phase, std::move(kinds).value(),
                        {.mPhase = phaseIndex, .mValues = values}, files, settings, estimate,
                        executor, logSink, stop);
}

Result<LaterPhaseChoice> GrowFirstPhaseAsLater(Layout& layout, const ResolvedPhase& phase,
                                               std::span<const RuleFile> files,
                                               const SettlementSettings& settings,
                                               PhaseEstimate estimate, Executor* executor,
                                               LogSink* logSink,
                                               const std::atomic<bool>* stop) noexcept {
    CITY_GRAMMAR_ASSERT(layout.mPhases.empty() && layout.mDistricts.empty() &&
                            layout.mStreets.empty() && layout.mBlocks.empty(),
                        "the first Phase grows into an empty Layout");
    CITY_GRAMMAR_ASSERT(estimate != nullptr, "the Phase needs an estimate of its Main Buildings");
    CITY_GRAMMAR_ASSERT(phase.mRuleFile < files.size(), "the Phase's Rule File is among the files");
    const RuleFile& file = files[phase.mRuleFile];
    Result<KindsAndLand> kinds = ReadKindsAndLand(phase, file, settings.mSeed, 0, 0);
    if (!kinds.has_value()) {
        return Unexpected(std::move(kinds).error());
    }
    if (AllPlainRows(kinds.value().mKinds)) {
        // The village edge grows along one Main Street through the Centre, without a square.
        const MainStreetSketch mainStreet = SketchMainStreet(settings.mSeed);
        return GrowOutwards(layout, phase, std::move(kinds).value(),
                            {.mPhase = 0, .mValues = kPlainRowsOutline, .mMainStreet = &mainStreet},
                            files, settings, estimate, executor, logSink, stop);
    }
    Layout grown = layout;
    const CentreSquareSketch centre = SketchCentreSquare(settings.mSeed, grown.mCentre);
    grown.mDistricts.push_back(
        {.mOutline = {centre.mSquare},
         .mEra = file.mEra,
         .mDistrictKind = file.mDistrictKinds[kinds.value().mKinds.front().mKind].mName,
         .mPhase = 0});
    if (!settings.mBorough) {
        // The square, with its church where the Era builds churches: the first square and the
        // first church of the Settlement.
        grown.mBlocks.push_back(
            {.mDistrict = 0, .mArea = {centre.mSquare}, .mAmenity = AmenityKind::Square});
        if (BuildsChurches(file)) {
            grown.mLots.push_back(
                {.mBlock = 0, .mArea = {centre.mSquare}, .mAmenity = AmenityKind::Church});
        }
        grown.mOpenLand.push_back({.mKind = OpenLandKind::Square,
                                   .mBlock = 0,
                                   .mLot = std::nullopt,
                                   .mArea = {centre.mSquare}});
    }
    Result<LaterPhaseChoice> choice =
        GrowOutwards(grown, phase, std::move(kinds).value(),
                     {.mPhase = 0, .mCentreStreets = centre.mStreets, .mValues = kCentreOutline},
                     files, settings, estimate, executor, logSink, stop);
    if (choice.has_value()) {
        layout = std::move(grown);
    }
    return choice;
}

} // namespace CityGrammar::Detail
