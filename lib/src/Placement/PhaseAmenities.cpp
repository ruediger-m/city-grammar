#include "Placement/PhaseAmenities.hpp"

#include "Basics/Assert.hpp"
#include "Basics/Hash.hpp"
#include "Basics/Logging.hpp"
#include "Geometry/Clipper.hpp"
#include "Geometry/Grid.hpp"
#include "Geometry/Polygon.hpp"
#include "Geometry/Rings.hpp"
#include "Growth/CentreLand.hpp"
#include "Growth/Phases.hpp"
#include "Layout/Layout.hpp"
#include "Layout/LayoutCheck.hpp"
#include "Layout/Rounding.hpp"
#include "Layout/StreetLand.hpp"
#include "Placement/Amenities.hpp"
#include "Placement/LotFrame.hpp"
#include "Rules/Evaluation.hpp"
#include "Rules/Facts.hpp"
#include "Rules/RuleFile.hpp"

#include <CityGrammar/Log.hpp>
#include <CityGrammar/SettlementSettings.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace CityGrammar::Detail {

namespace {

// The order in which the Amenities of a Phase find their Blocks.
constexpr std::array kOrder = {
    AmenityKind::Square,   AmenityKind::Church,     AmenityKind::School,
    AmenityKind::TownHall, AmenityKind::Court,      AmenityKind::Park,
    AmenityKind::Cemetery, AmenityKind::MarketHall, AmenityKind::Kindergarten};

// The Amenities that are squares, which a new square keeps away from and a town hall faces.
constexpr std::array kSquareKinds = {AmenityKind::Square, AmenityKind::MarketSquare};

// How far beyond a Block the rectangle that cuts a piece from it reaches, in metres, so that the
// cut, not the rectangle, gives its other edges.
constexpr double kCutBeyondM = 10.0;

// The roll of StreamId::PhaseAmenities that answers `roll` for the Amenity `kind` with the number
// `number` on `block`, from 0 to below 1.
double Roll(std::uint64_t seed, const PhaseBlock& block, AmenityKind kind, std::uint32_t number,
            AmenityRoll roll) {
    return ToUnitDouble(Hash(seed, StreamId::PhaseAmenities, block.mPhase, block.mNumber,
                             static_cast<std::uint32_t>(kind), number,
                             static_cast<std::uint32_t>(roll)));
}

double SquareMetresOf(std::span<const Ring> area) {
    return TwiceAreaToSquareMetres(TwiceSignedArea(area));
}

// Whether `line` is one that AddPhaseAmenities lays out.
bool IsLaidOut(const AmenityDefinition& line) {
    const AmenityWhere where = line.mWhere.mValue;
    if (where == AmenityWhere::Centre || where == AmenityWhere::FieldSide) {
        return false;
    }
    // The park of `apartments` and `inner_city`, a strip taken before there are streets.
    if (where == AmenityWhere::OuterEdge && !line.mWidthM.empty()) {
        return false;
    }
    // Those of the village edge, which take Lots.
    if (line.mKind == AmenityKind::Playground || line.mKind == AmenityKind::RainBasin ||
        (line.mKind == AmenityKind::Kindergarten && line.mLengthM.empty())) {
        return false;
    }
    return std::ranges::find(kOrder, line.mKind) != kOrder.end();
}

// The facts and the Evaluator that the sizes of a line are worked out with, for one District.
class LineValues {
public:
    LineValues(const Layout& layout, std::uint32_t district, const RuleFile& file, std::size_t kind,
               const SettlementSettings& settings)
        : mEvaluator(file, kind, settings.mSeed),
          mPlace{.mPhase = layout.mDistricts[district].mPhase, .mDistrict = district} {
        const std::uint32_t phase = layout.mDistricts[district].mPhase;
        double settlement = 0.0;
        for (std::uint32_t i = 0; i <= phase && i < layout.mPhases.size(); ++i) {
            settlement += static_cast<double>(layout.mPhases[i].mMainBuildingsAsked);
        }
        const Phase& thePhase = layout.mPhases[phase];
        mFacts =
            EverywhereFacts(RankOfWord(thePhase.mRank).value_or(Rank::Village), settings.mRegion,
                            static_cast<double>(thePhase.mMainBuildingsAsked), settlement);
    }

    // The first number above 0 that a case of `cases` that applies gives, or none.
    std::optional<double> Number(const Cases<Calculation>& cases, std::string_view key) {
        std::optional<std::size_t> at = mEvaluator.FirstCase(cases, key, mFacts, mPlace);
        while (at.has_value()) {
            const std::optional<double> number =
                mEvaluator.Calculate(cases[*at].mDo.mValue, mFacts, mPlace);
            if (number.has_value() && std::isfinite(*number) && *number > 0.0) {
                return number;
            }
            at = mEvaluator.FirstCase(cases, key, mFacts, mPlace, *at + 1);
        }
        return std::nullopt;
    }

private:
    Evaluator mEvaluator;
    Place mPlace;
    FactValues mFacts = {};
};

// A line of one District Kind with its sizes worked out, in metres and square metres.
struct KindLine {
    const AmenityDefinition* mDefinition = nullptr;
    std::optional<double> mWidthM = std::nullopt;
    std::optional<double> mLengthM = std::nullopt;
    std::optional<double> mAreaSquareM = std::nullopt;
};

// What a Block offers an Amenity.
struct Site {
    double mAreaSquareM = 0.0;
    GridPoint mCentroid = {};
    // How long its sides on a Main Street are, and those at the outer edge on none, in metres.
    double mMainSideM = 0.0;
    double mOuterSideM = 0.0;

    [[nodiscard]] bool OnMainStreet() const noexcept { return mMainSideM >= kLeastSideM; }
    [[nodiscard]] bool AtOuterEdge() const noexcept { return mOuterSideM >= kLeastSideM; }
};

// A piece cut from a Block, and the rest of it.
struct Cut {
    Rings mPiece = {};
    Rings mRest = {};
};

// Whether the cut that left `rest` of `area` left it a side shorter than kLeastSideBesideCutM
// beside the cut. The ends of the cut are the corners of `rest` that `area` doesn't have.
bool LeavesAStub(const Rings& area, const Rings& rest) {
    const auto isNew = [&area](const GridPoint& point) {
        return std::ranges::none_of(area, [&point](const Ring& ring) {
            return std::ranges::find(ring, point) != ring.end();
        });
    };
    const Ring& outline = rest.front();
    for (std::size_t i = 0; i < outline.size(); ++i) {
        const GridPoint& from = outline[i];
        const GridPoint& to = outline[(i + 1) % outline.size()];
        if (isNew(from) != isNew(to) && DistanceM(from, to) < kLeastSideBesideCutM) {
            return true;
        }
    }
    return false;
}

// The piece `widthM` wide at one end of `area`, along its longest edge, right across it, and the
// rest: at the far end of the edge's direction when `farEnd` holds. None when either is not one
// piece, or the cut leaves the rest a stub of a side; std::nullopt inside when Clipper2 failed.
std::optional<std::optional<Cut>> CutEnd(const Rings& area, double widthM, bool farEnd) {
    const Ring& outline = area.front();
    const LotFrame frame = FrameOfEdge(outline, LongestEdge(outline));
    const double atM = farEnd ? frame.mRightM - widthM : frame.mLeftM + widthM;
    const double fromM = farEnd ? atM : frame.mLeftM - kCutBeyondM;
    const double toM = farEnd ? frame.mRightM + kCutBeyondM : atM;
    const double frontM = frame.mFrontM - kCutBeyondM;
    const double backM = frame.mBackM + kCutBeyondM;
    // Counter-clockwise, as `across` and `back` turn as east and north do.
    const Ring rectangle = {frame.ToGrid(fromM, frontM), frame.ToGrid(toM, frontM),
                            frame.ToGrid(toM, backM), frame.ToGrid(fromM, backM)};
    const std::span<const Ring> clip(&rectangle, 1);
    const std::optional<std::vector<Rings>> piece =
        BooleanAreas(BooleanOperation::Intersection, area, clip);
    const std::optional<std::vector<Rings>> rest =
        BooleanAreas(BooleanOperation::Difference, area, clip);
    if (!piece.has_value() || !rest.has_value()) {
        return std::nullopt;
    }
    if (piece->size() != 1 || rest->size() != 1) {
        return std::optional<Cut>{};
    }
    Cut cut{.mPiece = piece->front(), .mRest = rest->front()};
    TidyArea(cut.mPiece);
    TidyArea(cut.mRest);
    if (cut.mPiece.empty() || cut.mRest.empty() || LeavesAStub(area, cut.mRest)) {
        return std::optional<Cut>{};
    }
    return std::optional<Cut>{std::move(cut)};
}

// Where the Lot of a line with `length` stands on its land.
enum class LotAt : std::uint8_t {
    // At the edge nearest a point, such as the nearest square.
    NearPoint,
    // At a corner, on a Main Street.
    MainStreetCorner,
    // At a street that is no Main Street.
    SideStreet,
    // At any street, the longest edge first.
    AnyStreet,
};

// The parts of a Lot of a line with `length` and its land.
struct LotAndGreen {
    Rings mLot = {};
    std::vector<Rings> mGreen = {};
};

// What the land of the streets is, for finding the edges of a Block at a street.
struct Reaches {
    Rings mAll = {};
    Rings mMain = {};
    // All Districts, shrunk by kOuterEdgeWithinM.
    Rings mInner = {};
};

// The Lot `widthM` wide and `lengthM` deep at a street of `land`, as AddPhaseAmenities says, and
// the rest of `land`: none when it doesn't fit; std::nullopt inside when Clipper2 failed.
std::optional<std::optional<LotAndGreen>> StreetLot(const Rings& land, const Reaches& reaches,
                                                    double widthM, double lengthM, LotAt at,
                                                    std::optional<GridPoint> near) {
    const Ring& outline = land.front();
    struct Edge {
        std::size_t mIndex = 0;
        double mKey = 0.0;
    };
    std::vector<Edge> edges;
    for (std::size_t i = 0; i < outline.size(); ++i) {
        const GridPoint& from = outline[i];
        const GridPoint& to = outline[(i + 1) % outline.size()];
        if (from == to || !MiddleOnLand(reaches.mAll, from, to)) {
            continue;
        }
        const bool main = MiddleOnLand(reaches.mMain, from, to);
        if ((at == LotAt::MainStreetCorner && !main) || (at == LotAt::SideStreet && main)) {
            continue;
        }
        double key = -DistanceM(from, to);
        if (at == LotAt::NearPoint && near.has_value()) {
            const GridPoint middle{.mEast = from.mEast + ((to.mEast - from.mEast) / 2),
                                   .mNorth = from.mNorth + ((to.mNorth - from.mNorth) / 2)};
            key = DistanceM(middle, *near);
        }
        edges.push_back({.mIndex = i, .mKey = key});
    }
    // A total order: ties keep the ring order (ADR 0001).
    std::ranges::stable_sort(edges, {}, &Edge::mKey);
    // The full size: the ticket lets the Block fail rather than take a smaller Lot.
    const double leastSquareM = (widthM * lengthM) - kLotRoundingSquareM;
    for (const Edge& edge : edges) {
        const LotFrame frame = FrameOfEdge(outline, edge.mIndex);
        const double edgeM = frame.AcrossOf(outline[(edge.mIndex + 1) % outline.size()]);
        std::vector<double> lefts;
        if (at == LotAt::MainStreetCorner) {
            lefts = {0.0, edgeM - widthM};
        } else {
            lefts = {(edgeM - widthM) / 2.0};
        }
        for (const double leftM : lefts) {
            const double rightM = leftM + widthM;
            const Ring rectangle = {frame.ToGrid(leftM, -kTownHallBeyondEdgeM),
                                    frame.ToGrid(rightM, -kTownHallBeyondEdgeM),
                                    frame.ToGrid(rightM, lengthM), frame.ToGrid(leftM, lengthM)};
            const std::span<const Ring> clip(&rectangle, 1);
            std::optional<Rings> lot =
                Largest(BooleanAreas(BooleanOperation::Intersection, land, clip));
            if (!lot.has_value()) {
                return std::nullopt;
            }
            if (lot->empty() || SquareMetresOf(*lot) < leastSquareM) {
                continue;
            }
            // The Lot grown by kRoundingGu, so that the green beside it doesn't pinch to a point
            // where the Lot's corner meets the edge of its land, as the Lots step does for its
            // leftover.
            const std::optional<Rings> grown = OffsetRings(*lot, kRoundingGu, OffsetJoin::Mitre);
            if (!grown.has_value()) {
                return std::nullopt;
            }
            std::optional<std::vector<Rings>> green =
                BooleanAreas(BooleanOperation::Difference, land, *grown);
            if (!green.has_value()) {
                return std::nullopt;
            }
            std::erase_if(*green, [](const Rings& piece) { return IsRounding(piece); });
            return std::optional<LotAndGreen>{
                LotAndGreen{.mLot = std::move(*lot), .mGreen = std::move(*green)}};
        }
    }
    return std::optional<LotAndGreen>{};
}

// Lays out the Amenities of one Phase.
class PhasePlanner {
public:
    PhasePlanner(Layout& layout, std::uint32_t phase, std::span<const RuleFile> files,
                 const SettlementSettings& settings, LogSink* logSink)
        : mLayout(layout), mPhase(phase), mFiles(files), mSettings(settings), mLogSink(logSink) {
        for (std::size_t i = 0; i < layout.mDistricts.size(); ++i) {
            const District& district = layout.mDistricts[i];
            std::optional<std::size_t> kind;
            if (district.mPhase == phase) {
                for (const RuleFile& file : files) {
                    if (file.mEra != district.mEra) {
                        continue;
                    }
                    const auto found = std::ranges::find(
                        file.mDistrictKinds, district.mDistrictKind, &DistrictKind::mName);
                    if (found != file.mDistrictKinds.end()) {
                        mFile = &file;
                        kind = static_cast<std::size_t>(found - file.mDistrictKinds.begin());
                    }
                    break;
                }
            }
            mKindOfDistrict.push_back(kind);
        }
        std::uint32_t number = 0;
        for (const Block& block : layout.mBlocks) {
            mNumberInPhase.push_back(number);
            if (block.mDistrict < layout.mDistricts.size() &&
                layout.mDistricts[block.mDistrict].mPhase == phase) {
                ++number;
            }
        }
        if (mFile != nullptr) {
            mLandSquareM.assign(mFile->mDistrictKinds.size(), 0.0);
            mUsedSquareM.assign(mFile->mDistrictKinds.size(), 0.0);
            for (std::size_t i = 0; i < layout.mDistricts.size(); ++i) {
                const std::optional<std::size_t>& kind = mKindOfDistrict[i];
                if (kind.has_value()) {
                    mLandSquareM[*kind] += SquareMetresOf(layout.mDistricts[i].mOutline);
                }
            }
        }
    }

    void Run() {
        if (mFile == nullptr || !MakeReaches()) {
            return;
        }
        const std::vector<DueAmenity> due = DueAmenities(mLayout, mFiles, mSettings);
        for (const AmenityKind kind : kOrder) {
            std::uint32_t number = 0;
            for (const DueAmenity& amenity : due) {
                if (amenity.mPhase != mPhase || amenity.mDefinition->mKind != kind) {
                    continue;
                }
                const std::vector<std::optional<KindLine>> lines = LinesOf(amenity);
                if (std::ranges::none_of(lines,
                                         [](const auto& line) { return line.has_value(); })) {
                    continue;
                }
                for (std::int64_t i = 0; i < amenity.mCount; ++i) {
                    PlaceOne(kind, lines, number);
                    ++number;
                }
            }
        }
        // A square that no church took is paved.
        for (const std::uint32_t block : mSquares) {
            const bool church = std::ranges::any_of(mLayout.mLots, [block](const Lot& lot) {
                return lot.mBlock == block && lot.mAmenity == AmenityKind::Church;
            });
            if (!church) {
                AddOpenLand(block, OpenLandKind::Square, {mLayout.mBlocks[block].mArea});
            }
        }
    }

private:
    bool MakeReaches() {
        std::optional<Rings> all = StreetReach(mLayout);
        std::vector<Street> mains;
        std::ranges::copy_if(mLayout.mStreets, std::back_inserter(mains),
                             [](const Street& street) { return street.mIsMainStreet; });
        std::optional<Rings> main = StreetLand(mains);
        if (main.has_value() && !main->empty()) {
            main = OffsetRings(*main, kStreetReachGu, OffsetJoin::Mitre);
        }
        Rings outlines;
        for (const District& district : mLayout.mDistricts) {
            outlines.insert(outlines.end(), district.mOutline.begin(), district.mOutline.end());
        }
        std::optional<Rings> inner = Boolean(BooleanOperation::Union, outlines, {});
        if (inner.has_value() && !inner->empty()) {
            inner = OffsetRings(*inner, -MetresToGu(kOuterEdgeWithinM), OffsetJoin::Mitre);
        }
        if (!all.has_value() || !main.has_value() || !inner.has_value()) {
            Log(mLogSink, LogLevel::Error, LogSource::Settlement,
                "The land of the streets of Phase {} could not be worked out, so its Amenities "
                "have no place.",
                mPhase + 1);
            return false;
        }
        mReaches = {
            .mAll = std::move(*all), .mMain = std::move(*main), .mInner = std::move(*inner)};
        return true;
    }

    // The line of each District Kind of `amenity`, by the index of the kind, its sizes worked out.
    std::vector<std::optional<KindLine>> LinesOf(const DueAmenity& amenity) {
        std::vector<std::optional<KindLine>> lines(mFile->mDistrictKinds.size());
        for (const AmenityLine& line : amenity.mLines) {
            if (!IsLaidOut(*line.mDefinition) || line.mKind >= lines.size()) {
                continue;
            }
            const auto district = std::ranges::find(mKindOfDistrict, line.mKind);
            if (district == mKindOfDistrict.end()) {
                continue;
            }
            LineValues values(mLayout,
                              static_cast<std::uint32_t>(district - mKindOfDistrict.begin()),
                              *mFile, line.mKind, mSettings);
            const std::string& name = line.mDefinition->mName;
            lines[line.mKind] = KindLine{
                .mDefinition = line.mDefinition,
                .mWidthM = values.Number(line.mDefinition->mWidthM, name + ".width"),
                .mLengthM = values.Number(line.mDefinition->mLengthM, name + ".length"),
                .mAreaSquareM = values.Number(line.mDefinition->mAreaSquareM, name + ".area")};
        }
        return lines;
    }

    // The District Kind of Block `block`, if it is one of this Phase.
    [[nodiscard]] std::optional<std::size_t> KindOfBlock(std::uint32_t block) const {
        const std::uint32_t district = mLayout.mBlocks[block].mDistrict;
        return district < mKindOfDistrict.size() ? mKindOfDistrict[district] : std::nullopt;
    }

    // Block `block`, one that was there before any piece was cut, by its place in the Phase.
    [[nodiscard]] PhaseBlock InPhase(std::uint32_t block) const {
        return {.mPhase = mPhase, .mNumber = mNumberInPhase[block]};
    }

    // What Block `block` offers, worked out once until it is cut.
    const Site& SiteOf(std::uint32_t block) {
        if (mSites.size() < mLayout.mBlocks.size()) {
            mSites.resize(mLayout.mBlocks.size());
        }
        std::optional<Site>& site = mSites[block];
        if (!site.has_value()) {
            const Rings& area = mLayout.mBlocks[block].mArea;
            Site made{.mAreaSquareM = SquareMetresOf(area),
                      .mCentroid = Centroid(area).value_or(GridPoint{})};
            for (const Ring& ring : area) {
                for (std::size_t i = 0; i < ring.size(); ++i) {
                    const GridPoint& from = ring[i];
                    const GridPoint& to = ring[(i + 1) % ring.size()];
                    if (from == to) {
                        continue;
                    }
                    if (MiddleOnLand(mReaches.mMain, from, to)) {
                        made.mMainSideM += DistanceM(from, to);
                    } else if (!MiddleInsideLand(mReaches.mInner, from, to)) {
                        made.mOuterSideM += DistanceM(from, to);
                    }
                }
            }
            site = made;
        }
        return *site;
    }

    // The centroids of the Blocks with one of `kinds`, of this Phase only when `ownPhase` holds.
    [[nodiscard]] std::vector<GridPoint> CentroidsOf(std::span<const AmenityKind> kinds,
                                                     bool ownPhase) {
        std::vector<GridPoint> found;
        for (std::size_t i = 0; i < mLayout.mBlocks.size(); ++i) {
            const Block& block = mLayout.mBlocks[i];
            if (!block.mAmenity.has_value() ||
                std::ranges::find(kinds, *block.mAmenity) == kinds.end()) {
                continue;
            }
            if (ownPhase && !KindOfBlock(static_cast<std::uint32_t>(i)).has_value()) {
                continue;
            }
            if (const std::optional<GridPoint> centroid = Centroid(block.mArea);
                centroid.has_value()) {
                found.push_back(*centroid);
            }
        }
        return found;
    }

    // The point of `points` nearest `to`, the first of them when two are as near.
    static std::optional<GridPoint> NearestPoint(std::span<const GridPoint> points,
                                                 const GridPoint& to) {
        std::optional<GridPoint> nearest;
        double nearestM = 0.0;
        for (const GridPoint& point : points) {
            const double distanceM = DistanceM(point, to);
            if (!nearest.has_value() || distanceM < nearestM) {
                nearest = point;
                nearestM = distanceM;
            }
        }
        return nearest;
    }

    // How far the point of `points` nearest `to` lies from it, in metres.
    static std::optional<double> Nearest(std::span<const GridPoint> points, const GridPoint& to) {
        const std::optional<GridPoint> nearest = NearestPoint(points, to);
        return nearest.has_value() ? std::optional<double>(DistanceM(*nearest, to)) : std::nullopt;
    }

    // Whether a line with `width` cuts a piece from a Block whose longest edge's frame is
    // `lengthM` long, rather than taking it whole.
    static bool Cuts(const KindLine& line, double lengthM) {
        return line.mWidthM.has_value() && lengthM >= *line.mWidthM + kCutLongerByM;
    }

    [[nodiscard]] double LengthOf(std::uint32_t block) const {
        const Ring& outline = mLayout.mBlocks[block].mArea.front();
        return FrameOfEdge(outline, LongestEdge(outline)).WidthM();
    }

    // The points of Block `block` for the Amenity `kind` by `line`, or none when it can't take it.
    std::optional<double> PointsOf(std::uint32_t block, AmenityKind kind, const KindLine& line,
                                   std::uint32_t number, double missingSquareM) {
        const Site& site = SiteOf(block);
        const double areaSquareM = site.mAreaSquareM;
        double points = 0.0;
        switch (line.mDefinition->mWhere.mValue) {
        case AmenityWhere::MainStreet:
            points += (site.OnMainStreet() ? 0.0 : kMainStreetWithoutPoints) +
                      (site.AtOuterEdge() ? kMainStreetOuterEdgePoints : 0.0);
            break;
        case AmenityWhere::SideStreet:
            points += site.OnMainStreet() ? kSideStreetOnMainPoints : 0.0;
            break;
        case AmenityWhere::Corner:
            if (!site.OnMainStreet()) {
                return std::nullopt;
            }
            break;
        case AmenityWhere::Square: {
            const std::vector<GridPoint> squares = CentroidsOf(kSquareKinds, true);
            points += std::min(Nearest(squares, site.mCentroid).value_or(kMostToSquareM),
                               kMostToSquareM) +
                      (site.OnMainStreet() ? 0.0 : kSquareWithoutMainPoints);
            break;
        }
        case AmenityWhere::Park: {
            constexpr std::array kParks = {AmenityKind::Park};
            points += Nearest(CentroidsOf(kParks, false), site.mCentroid).value_or(0.0) +
                      (site.OnMainStreet() ? kParkOnMainPoints : 0.0);
            break;
        }
        case AmenityWhere::OuterEdge:
            if (!site.AtOuterEdge()) {
                return std::nullopt;
            }
            points += site.OnMainStreet() ? kOuterEdgeOnMainPoints : 0.0;
            break;
        default:
            return std::nullopt;
        }
        switch (kind) {
        case AmenityKind::Square: {
            if (areaSquareM < kSquareLeastSquareM || areaSquareM > kSquareLargestSquareM) {
                return std::nullopt;
            }
            const std::optional<double> nearest =
                Nearest(CentroidsOf(kSquareKinds, false), site.mCentroid);
            if (nearest.has_value() && *nearest <= kSquaresApartM) {
                return std::nullopt;
            }
            points += std::abs(areaSquareM - kSquareMeantSquareM) / kSquareMPerPoint;
            break;
        }
        case AmenityKind::Park: {
            if (areaSquareM < kParkLeastSquareM) {
                return std::nullopt;
            }
            points += std::abs(areaSquareM - kParkMeantSquareM) / kSquareMPerPoint;
            const std::optional<std::size_t> districtKind = KindOfBlock(block);
            const DistrictKind& theKind = mFile->mDistrictKinds[districtKind.value_or(0)];
            if (theKind.mMainBuildingsFit.has_value() &&
                theKind.mMainBuildingsFit->mPer == MainBuildingsPer::HectareOfBlocks) {
                points -= kParkPerHectarePoints;
            }
            break;
        }
        default:
            if (line.mAreaSquareM.has_value()) {
                points += std::abs(areaSquareM - missingSquareM) / kSquareMPerPoint;
            } else if (line.mWidthM.has_value()) {
                const double lengthM = LengthOf(block);
                if (Cuts(line, lengthM)) {
                    if (areaSquareM < kCutLeastSquareM) {
                        return std::nullopt;
                    }
                } else if (areaSquareM < kWholeLeastSquareM ||
                           areaSquareM >= *line.mWidthM * kWholeShortBlockDepthM) {
                    return std::nullopt;
                }
            } else if (areaSquareM < kWholeLeastSquareM) {
                return std::nullopt;
            }
            break;
        }
        if (kind == AmenityKind::School) {
            constexpr std::array kSchools = {AmenityKind::School};
            points -= kSchoolPointsPerM *
                      Nearest(CentroidsOf(kSchools, false), site.mCentroid).value_or(0.0);
        }
        return points + ChancePoints(mSettings.mSeed, InPhase(block), kind, number);
    }

    // The Blocks of this Phase without an Amenity whose kind has a line in `lines`, by their
    // points, the first of them when two have as many.
    std::vector<std::uint32_t> Ranked(AmenityKind kind,
                                      std::span<const std::optional<KindLine>> lines,
                                      std::uint32_t number, double missingSquareM,
                                      std::span<const std::uint32_t> skip = {}) {
        std::vector<std::pair<double, std::uint32_t>> ranked;
        for (std::size_t i = 0; i < mLayout.mBlocks.size(); ++i) {
            const auto block = static_cast<std::uint32_t>(i);
            const std::optional<std::size_t> districtKind = KindOfBlock(block);
            if (!districtKind.has_value() || mLayout.mBlocks[i].mAmenity.has_value() ||
                mLayout.mBlocks[i].mArea.empty() || std::ranges::find(skip, block) != skip.end()) {
                continue;
            }
            const std::optional<KindLine>& line = lines[*districtKind];
            if (!line.has_value()) {
                continue;
            }
            if (const std::optional<double> points =
                    PointsOf(block, kind, *line, number, missingSquareM);
                points.has_value()) {
                ranked.emplace_back(*points, block);
            }
        }
        std::ranges::stable_sort(ranked, {}, &std::pair<double, std::uint32_t>::first);
        std::vector<std::uint32_t> blocks;
        for (const auto& entry : ranked) {
            blocks.push_back(entry.second);
        }
        return blocks;
    }

    // Whether the District Kind of `block` has room for `squareM` more of Amenities.
    [[nodiscard]] bool HasRoom(std::uint32_t block, double squareM) const {
        const std::size_t kind = KindOfBlock(block).value_or(0);
        return mUsedSquareM[kind] + squareM <= mLandSquareM[kind] * kAmenityLandShare;
    }

    void Use(std::uint32_t block, double squareM) {
        mUsedSquareM[KindOfBlock(block).value_or(0)] += squareM;
    }

    void AddOpenLand(std::uint32_t block, OpenLandKind kind, std::vector<Rings> pieces) {
        for (Rings& piece : pieces) {
            TidyArea(piece);
            if (!piece.empty()) {
                mLayout.mOpenLand.push_back({.mKind = kind,
                                             .mBlock = block,
                                             .mLot = std::nullopt,
                                             .mArea = std::move(piece)});
            }
        }
    }

    void LogFailure(std::uint32_t block, AmenityKind kind) {
        Log(mLogSink, LogLevel::Error, LogSource::Settlement,
            "The Amenity {} on Block {} could not be worked out, so the Block is not taken.",
            AmenityNames()[static_cast<std::size_t>(kind)], block);
    }

    void PlaceOne(AmenityKind kind, std::span<const std::optional<KindLine>> lines,
                  std::uint32_t number) {
        if (kind == AmenityKind::Church && PlaceChurch(lines)) {
            return;
        }
        for (const std::optional<KindLine>& line : lines) {
            if (line.has_value() && line->mAreaSquareM.has_value()) {
                PlaceArea(kind, lines, number, *line->mAreaSquareM);
                return;
            }
        }
        for (const std::uint32_t block : Ranked(kind, lines, number, 0.0)) {
            const std::optional<KindLine>& line = lines[KindOfBlock(block).value_or(0)];
            if (line.has_value() && TryBlock(block, kind, *line, number)) {
                return;
            }
        }
    }

    // A church on a square of this Phase, or on a small Block of its own; false when the lines
    // don't want it on a square and it should be placed as any other.
    bool PlaceChurch(std::span<const std::optional<KindLine>> lines) {
        const auto onSquare = [&](std::uint32_t block) {
            const std::optional<std::size_t> kind = KindOfBlock(block);
            return kind.has_value() && lines[*kind].has_value() &&
                   lines[*kind]->mDefinition->mWhere.mValue == AmenityWhere::Square;
        };
        bool wantsSquare = false;
        for (std::size_t i = 0; i < mLayout.mBlocks.size(); ++i) {
            const auto block = static_cast<std::uint32_t>(i);
            if (!onSquare(block)) {
                continue;
            }
            wantsSquare = true;
            const Block& theBlock = mLayout.mBlocks[i];
            if (theBlock.mAmenity != AmenityKind::Square ||
                SquareMetresOf(theBlock.mArea) <= kChurchSquareLeastSquareM) {
                continue;
            }
            const bool taken = std::ranges::any_of(
                mLayout.mLots, [block](const Lot& lot) { return lot.mBlock == block; });
            if (!taken) {
                mLayout.mLots.push_back(
                    {.mBlock = block, .mArea = theBlock.mArea, .mAmenity = AmenityKind::Church});
                return true;
            }
        }
        if (!wantsSquare) {
            return false;
        }
        std::vector<std::pair<double, std::uint32_t>> small;
        for (std::size_t i = 0; i < mLayout.mBlocks.size(); ++i) {
            const auto block = static_cast<std::uint32_t>(i);
            if (!onSquare(block) || mLayout.mBlocks[i].mAmenity.has_value() ||
                mLayout.mBlocks[i].mArea.empty()) {
                continue;
            }
            const double areaSquareM = SiteOf(block).mAreaSquareM;
            if (areaSquareM >= kChurchBlockLeastSquareM &&
                areaSquareM <= kChurchBlockLargestSquareM) {
                small.emplace_back(areaSquareM, block);
            }
        }
        std::ranges::stable_sort(small, {}, &std::pair<double, std::uint32_t>::first);
        for (const auto& [areaSquareM, block] : small) {
            if (!HasRoom(block, areaSquareM)) {
                continue;
            }
            Use(block, areaSquareM);
            mLayout.mBlocks[block].mAmenity = AmenityKind::Church;
            mLayout.mLots.push_back({.mBlock = block,
                                     .mArea = mLayout.mBlocks[block].mArea,
                                     .mAmenity = AmenityKind::Church});
            return true;
        }
        return true;
    }

    // One to three whole Blocks until they reach `areaSquareM`.
    void PlaceArea(AmenityKind kind, std::span<const std::optional<KindLine>> lines,
                   std::uint32_t number, double areaSquareM) {
        std::vector<std::uint32_t> taken;
        double missingSquareM = areaSquareM;
        std::optional<GridPoint> first;
        while (taken.size() < kMostAreaBlocks && missingSquareM > 0.0) {
            std::vector<std::uint32_t> ranked = Ranked(kind, lines, number, missingSquareM, taken);
            if (first.has_value()) {
                // Then the Block nearest the first, within kAreaNextToM.
                std::erase_if(ranked, [&](std::uint32_t block) {
                    return DistanceM(SiteOf(block).mCentroid, *first) > kAreaNextToM;
                });
                std::ranges::stable_sort(ranked, {}, [&](std::uint32_t block) {
                    return DistanceM(SiteOf(block).mCentroid, *first);
                });
            }
            const auto found = std::ranges::find_if(ranked, [&](std::uint32_t block) {
                return HasRoom(block, SiteOf(block).mAreaSquareM);
            });
            if (found == ranked.end()) {
                break;
            }
            const std::uint32_t block = *found;
            const Site site = SiteOf(block);
            Use(block, site.mAreaSquareM);
            mLayout.mBlocks[block].mAmenity = kind;
            if (!taken.empty()) {
                mLayout.mBlocks[block].mPartOf = taken.front();
            }
            AddOpenLand(block, OpenLandKind::Green, {mLayout.mBlocks[block].mArea});
            taken.push_back(block);
            missingSquareM -= site.mAreaSquareM;
            if (!first.has_value()) {
                first = site.mCentroid;
            }
        }
    }

    // Where the Lot of a line with `length` goes, for the Amenity `kind`.
    static LotAt LotAtOf(AmenityKind kind) {
        switch (kind) {
        case AmenityKind::TownHall:
            return LotAt::NearPoint;
        case AmenityKind::Court:
            return LotAt::MainStreetCorner;
        case AmenityKind::Kindergarten:
            return LotAt::SideStreet;
        default:
            return LotAt::AnyStreet;
        }
    }

    // Lays out the Amenity `kind` by `line` on `land`, the whole of Block `block` or a piece of
    // it: what it gets, or none when its Lot doesn't fit; std::nullopt inside when Clipper2
    // failed.
    std::optional<std::optional<LotAndGreen>> Fill(const Rings& land, AmenityKind kind,
                                                   const KindLine& line) {
        if (line.mLengthM.has_value()) {
            const std::optional<GridPoint> centroid = Centroid(land);
            const std::optional<GridPoint> near =
                centroid.has_value() ? NearestPoint(CentroidsOf(kSquareKinds, true), *centroid)
                                     : std::nullopt;
            return StreetLot(land, mReaches, line.mWidthM.value_or(kTownHallSideM), *line.mLengthM,
                             LotAtOf(kind), near);
        }
        if (kind == AmenityKind::Square || kind == AmenityKind::Park ||
            kind == AmenityKind::Cemetery) {
            return std::optional<LotAndGreen>{LotAndGreen{}};
        }
        return std::optional<LotAndGreen>{LotAndGreen{.mLot = land}};
    }

    // Adds what `kind` gets on Block `block`.
    void Commit(std::uint32_t block, AmenityKind kind, LotAndGreen filled) {
        mLayout.mBlocks[block].mAmenity = kind;
        if (kind == AmenityKind::Square) {
            mSquares.push_back(block);
            return;
        }
        if (kind == AmenityKind::Park || kind == AmenityKind::Cemetery) {
            AddOpenLand(block, OpenLandKind::Green, {mLayout.mBlocks[block].mArea});
            return;
        }
        mLayout.mLots.push_back(
            {.mBlock = block, .mArea = std::move(filled.mLot), .mAmenity = kind});
        AddOpenLand(block, OpenLandKind::Green, std::move(filled.mGreen));
    }

    // Tries Block `block` for the Amenity `kind` by `line`: whether it took it.
    bool TryBlock(std::uint32_t block, AmenityKind kind, const KindLine& line,
                  std::uint32_t number) {
        const Rings area = mLayout.mBlocks[block].mArea;
        const double areaSquareM = SiteOf(block).mAreaSquareM;
        if (!line.mWidthM.has_value() || !Cuts(line, LengthOf(block))) {
            if (!HasRoom(block, areaSquareM)) {
                return false;
            }
            std::optional<std::optional<LotAndGreen>> filled = Fill(area, kind, line);
            if (!filled.has_value()) {
                LogFailure(block, kind);
                return false;
            }
            if (!filled->has_value()) {
                return false;
            }
            Use(block, areaSquareM);
            Commit(block, kind, std::move(**filled));
            return true;
        }
        const bool farFirst =
            Roll(mSettings.mSeed, InPhase(block), kind, number, AmenityRoll::End) < 0.5;
        for (const bool farEnd : {farFirst, !farFirst}) {
            std::optional<std::optional<Cut>> cut = CutEnd(area, *line.mWidthM, farEnd);
            if (!cut.has_value()) {
                LogFailure(block, kind);
                return false;
            }
            if (!cut->has_value()) {
                continue;
            }
            const double pieceSquareM = SquareMetresOf((*cut)->mPiece);
            if (!HasRoom(block, pieceSquareM)) {
                continue;
            }
            std::optional<std::optional<LotAndGreen>> filled = Fill((*cut)->mPiece, kind, line);
            if (!filled.has_value()) {
                LogFailure(block, kind);
                return false;
            }
            if (!filled->has_value()) {
                continue;
            }
            Use(block, pieceSquareM);
            mLayout.mBlocks[block].mArea = std::move((*cut)->mRest);
            mSites[block].reset();
            const auto piece = static_cast<std::uint32_t>(mLayout.mBlocks.size());
            mLayout.mBlocks.push_back({.mDistrict = mLayout.mBlocks[block].mDistrict,
                                       .mArea = std::move((*cut)->mPiece)});
            Commit(piece, kind, std::move(**filled));
            return true;
        }
        return false;
    }

    Layout& mLayout;
    std::uint32_t mPhase;
    std::span<const RuleFile> mFiles;
    const SettlementSettings& mSettings;
    LogSink* mLogSink;
    const RuleFile* mFile = nullptr;
    // For each District, its District Kind in mFile when it is one of this Phase.
    std::vector<std::optional<std::size_t>> mKindOfDistrict;
    // For each Block that was there before any piece was cut, how many Blocks of the Phase stand
    // before it. The pieces come after them and have an Amenity, so no roll asks for theirs.
    std::vector<std::uint32_t> mNumberInPhase;
    // For each District Kind of mFile, the land of its Districts in the Phase, and how much of it
    // its Amenities take, in square metres.
    std::vector<double> mLandSquareM;
    std::vector<double> mUsedSquareM;
    Reaches mReaches;
    std::vector<std::optional<Site>> mSites;
    // The squares laid out, which get their open land at the end, unless a church takes them.
    std::vector<std::uint32_t> mSquares;
};

} // namespace

double ChancePoints(std::uint64_t seed, const PhaseBlock& block, AmenityKind kind,
                    std::uint32_t number) noexcept {
    return kMostChancePoints * Roll(seed, block, kind, number, AmenityRoll::Points);
}

void AddPhaseAmenities(Layout& layout, std::uint32_t phase, std::span<const RuleFile> files,
                       const SettlementSettings& settings, LogSink* logSink) {
    CITY_GRAMMAR_ASSERT(phase > 0 && phase < layout.mPhases.size(), "a Phase after the first");
    PhasePlanner planner(layout, phase, files, settings, logSink);
    planner.Run();
}

} // namespace CityGrammar::Detail
