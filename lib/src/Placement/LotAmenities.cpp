#include "Placement/LotAmenities.hpp"

#include "Basics/Assert.hpp"
#include "Basics/Logging.hpp"
#include "Geometry/Clipper.hpp"
#include "Geometry/Grid.hpp"
#include "Geometry/Int128.hpp"
#include "Geometry/Polygon.hpp"
#include "Geometry/Predicates.hpp"
#include "Geometry/Rings.hpp"
#include "Growth/Directions.hpp"
#include "Layout/Layout.hpp"
#include "Layout/LotFrame.hpp"
#include "Layout/StreetLand.hpp"
#include "Placement/Amenities.hpp"
#include "Placement/AmenityValues.hpp"
#include "Placement/JoinLand.hpp"
#include "Placement/PhaseAmenities.hpp"
#include "Placement/PlantTrees.hpp"
#include "Placement/TreePlanter.hpp"
#include "Rules/Facts.hpp"
#include "Rules/RuleFile.hpp"

#include <CityGrammar/Log.hpp>
#include <CityGrammar/SettlementSettings.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <iterator>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace CityGrammar::Detail {

namespace {

// The Amenities that take Lots, in the order in which they take them.
constexpr std::array kLotOrder = {AmenityKind::RainBasin, AmenityKind::Kindergarten,
                                  AmenityKind::Playground};

GridPoint CentroidOf(const Rings& area) {
    const GridPoint fallback =
        area.empty() || area.front().empty() ? GridPoint{} : area.front().front();
    return Centroid(area).value_or(fallback);
}

// Whether the fronts `a` and `b` face the same way: parallel, decided exactly, and not opposite.
bool SameWay(const GridPoint& a, const GridPoint& b) {
    if (Orientation(GridPoint{}, a, b) != 0) {
        return false;
    }
    return (Multiply(a.mEast, b.mEast) + Multiply(a.mNorth, b.mNorth)).Sign() > 0;
}

// The direction of a front, in metres.
Direction DirectionOf(const GridPoint& facing) {
    return Normalised(GuToMetres(facing.mEast), GuToMetres(facing.mNorth));
}

// Which way the front of `lot` faces, a Lot cut by Draws; zero for any other.
GridPoint FacingOf(const Lot& lot) {
    return lot.mDraw.has_value() ? lot.mDraw->mFacing : GridPoint{};
}

// How far `point` lies along `direction`, in metres.
double AlongM(const GridPoint& point, const Direction& direction) {
    const PointM at = ToMetres(point);
    return (at.mEastM * direction.mEast) + (at.mNorthM * direction.mNorth);
}

// What a Lot offers the Amenities.
struct LotOffer {
    GridPoint mCentroid = {};
    double mAreaSquareM = 0.0;
    bool mAtMainStreet = false;
    bool mAtOuterEdge = false;
    // Whether its street front turns at a corner (FrontOfLot).
    bool mAtCorner = false;
};

// ThreeLots Lots that follow each other in a row, for a kindergarten.
struct ThreeLots {
    std::array<std::uint32_t, kKindergartenLots> mLots = {};
    // How far its middle Lot lies from the Centre, in metres.
    double mToCentreM = 0.0;
    // The centroid of the three together, which the kindergarten's Lot has once they are joined.
    GridPoint mCentroid = {};
};

// Lays out the Amenities that take Lots of one Phase.
class LotPlanner {
public:
    LotPlanner(Layout& layout, std::uint32_t phase, std::span<const RuleFile> files,
               const SettlementSettings& settings, LogSink* logSink)
        : mLayout(layout), mPhase(phase), mFiles(files), mSettings(settings), mLogSink(logSink),
          mKinds(DistrictKindsOfPhase(layout, phase, files)) {}

    void Run() {
        if (mKinds.mFile == nullptr) {
            return;
        }
        const std::vector<DueLotAmenity> due = DueLotAmenities(mLayout, mPhase, mFiles, mSettings);
        if (due.empty()) {
            return;
        }
        std::optional<AmenityReaches> reaches = ReachesOf(mLayout);
        if (!reaches.has_value()) {
            LogFailure("their streets");
            return;
        }
        mReaches = std::move(*reaches);
        CountLand();
        mOffers.assign(mLayout.mLots.size(), std::nullopt);
        for (const DueLotAmenity& amenity : due) {
            std::vector<std::size_t> kinds;
            for (const AmenityLine& line : amenity.mLines) {
                kinds.push_back(line.mKind);
            }
            for (std::int64_t i = 0; i < amenity.mCount; ++i) {
                switch (amenity.mKind) {
                case AmenityKind::RainBasin:
                    PlaceRainBasin(kinds);
                    break;
                case AmenityKind::Kindergarten:
                    PlaceKindergarten(amenity.mLines);
                    break;
                default:
                    PlacePlayground(kinds);
                    break;
                }
            }
        }
        Furnish();
    }

private:
    void LogFailure(std::string_view what) {
        Log(mLogSink, LogLevel::Error, LogSource::Settlement,
            "The Amenities on Lots of Phase {} could not be worked out for {}, so some are left "
            "out.",
            mPhase + 1, what);
    }

    // The District Kind of Block `block`, if it is one of this Phase.
    [[nodiscard]] std::optional<std::size_t> KindOfBlock(std::uint32_t block) const {
        return mKinds.KindOfBlock(mLayout, block);
    }

    // The District Kind of Lot `lot`, which lies on a Block of this Phase.
    [[nodiscard]] std::size_t KindOfLot(std::uint32_t lot) const {
        const std::optional<std::size_t> kind = KindOfBlock(mLayout.mLots[lot].mBlock);
        CITY_GRAMMAR_ASSERT(kind.has_value(), "the Lot lies on a Block of the Phase");
        return kind.value_or(0);
    }

    // What the Amenities of each District Kind in the Phase take already.
    void CountLand() {
        mUsedSquareM.assign(mKinds.mFile->mDistrictKinds.size(), 0.0);
        for (std::size_t i = 0; i < mLayout.mBlocks.size(); ++i) {
            const std::optional<std::size_t> kind = KindOfBlock(static_cast<std::uint32_t>(i));
            if (kind.has_value() && mLayout.mBlocks[i].mAmenity.has_value()) {
                mUsedSquareM[*kind] += SignedSquareMetres(mLayout.mBlocks[i].mArea);
            }
        }
        for (const Lot& lot : mLayout.mLots) {
            const std::optional<std::size_t> kind = KindOfBlock(lot.mBlock);
            if (kind.has_value() && lot.mAmenity.has_value() &&
                !mLayout.mBlocks[lot.mBlock].mAmenity.has_value()) {
                mUsedSquareM[*kind] += SignedSquareMetres(lot.mArea);
            }
        }
    }

    [[nodiscard]] bool HasRoom(std::size_t kind, double squareM) const {
        return mUsedSquareM[kind] + squareM <= mKinds.mLandSquareM[kind] * kAmenityLandShare;
    }

    // Whether Lot `lot` may take an Amenity of a District Kind of `kinds`.
    [[nodiscard]] bool MayTake(std::uint32_t lot, std::span<const std::size_t> kinds) const {
        const Lot& theLot = mLayout.mLots[lot];
        if (!theLot.mDraw.has_value() || theLot.mDraw->mCutFor != DrawKind::SingleHouse ||
            theLot.mAmenity.has_value() || theLot.mArea.empty() ||
            mLayout.mBlocks[theLot.mBlock].mAmenity.has_value()) {
            return false;
        }
        const std::optional<std::size_t> kind = KindOfBlock(theLot.mBlock);
        return kind.has_value() && std::ranges::find(kinds, *kind) != kinds.end();
    }

    // What Lot `lot` offers, worked out once: each Amenity asks it of every Lot it may take, and
    // measuring a Lot against all the streets takes long. An Amenity on a Lot changes nothing in
    // it, and Join keeps it right. Precondition: MayTake holds for the Lot.
    const LotOffer& OfferOf(std::uint32_t lot) {
        std::optional<LotOffer>& offer = mOffers[lot];
        if (!offer.has_value()) {
            const Lot& theLot = mLayout.mLots[lot];
            // Every edge that SidesOf counts is longer than 0.
            const StreetSides sides = SidesOf(theLot.mArea, mReaches);
            offer = LotOffer{.mCentroid = CentroidOf(theLot.mArea),
                             .mAreaSquareM = SignedSquareMetres(theLot.mArea),
                             .mAtMainStreet = sides.mMainSideM > 0.0,
                             .mAtOuterEdge = sides.mOuterSideM > 0.0,
                             .mAtCorner =
                                 FrontOfLot(theLot, mLayout.mBlocks[theLot.mBlock], mReaches.mAll)
                                     .mCorner.has_value()};
        }
        return *offer;
    }

    // The rows of the Blocks of this Phase: the Lots of a Block cut by Draws whose fronts face the
    // same way, in their order along it, the first in Layout::mLots first where two lie as far.
    [[nodiscard]] std::vector<std::vector<std::uint32_t>> Rows() const {
        std::vector<std::vector<std::vector<std::uint32_t>>> ofBlock(mLayout.mBlocks.size());
        for (std::size_t i = 0; i < mLayout.mLots.size(); ++i) {
            const Lot& lot = mLayout.mLots[i];
            if (!lot.mDraw.has_value() || !KindOfBlock(lot.mBlock).has_value()) {
                continue;
            }
            std::vector<std::vector<std::uint32_t>>& rows = ofBlock[lot.mBlock];
            const auto row = std::ranges::find_if(rows, [&](const std::vector<std::uint32_t>& r) {
                return SameWay(mLayout.mLots[r.front()].mDraw->mFacing, lot.mDraw->mFacing);
            });
            if (row == rows.end()) {
                rows.push_back({static_cast<std::uint32_t>(i)});
            } else {
                row->push_back(static_cast<std::uint32_t>(i));
            }
        }
        std::vector<std::vector<std::uint32_t>> all;
        for (std::vector<std::vector<std::uint32_t>>& rows : ofBlock) {
            for (std::vector<std::uint32_t>& row : rows) {
                const Direction along = DirectionOf(FacingOf(mLayout.mLots[row.front()]));
                // The Lots are in index order, so a stable sort keeps the first first (ADR 0001).
                std::ranges::stable_sort(row, {}, [&](std::uint32_t lot) {
                    return AlongM(CentroidOf(mLayout.mLots[lot].mArea), along);
                });
                all.push_back(std::move(row));
            }
        }
        return all;
    }

    // The index of the Lot of `lots` with the largest `key`, the first of them when two are as
    // large; none when `lots` is empty.
    template <class Key>
    static std::optional<std::uint32_t> Largest(std::span<const std::uint32_t> lots,
                                                const Key& key) {
        std::optional<std::uint32_t> best;
        double bestKey = 0.0;
        for (const std::uint32_t lot : lots) {
            const double value = key(lot);
            if (!best.has_value() || value > bestKey) {
                best = lot;
                bestKey = value;
            }
        }
        return best;
    }

    void Take(std::uint32_t lot, AmenityKind kind) {
        Lot& theLot = mLayout.mLots[lot];
        mUsedSquareM[KindOfLot(lot)] += SignedSquareMetres(theLot.mArea);
        theLot.mAmenity = kind;
        mFurnish.push_back(lot);
    }

    // The Lots of this Phase that may take an Amenity of `kinds` and have room for it.
    [[nodiscard]] std::vector<std::uint32_t> Candidates(std::span<const std::size_t> kinds) {
        std::vector<std::uint32_t> lots;
        for (std::size_t i = 0; i < mLayout.mLots.size(); ++i) {
            const auto lot = static_cast<std::uint32_t>(i);
            if (MayTake(lot, kinds) && HasRoom(KindOfLot(lot), OfferOf(lot).mAreaSquareM)) {
                lots.push_back(lot);
            }
        }
        return lots;
    }

    void PlaceRainBasin(std::span<const std::size_t> kinds) {
        const std::vector<std::uint32_t> candidates = Candidates(kinds);
        std::vector<bool> atRowEnd(mLayout.mLots.size(), false);
        for (const std::vector<std::uint32_t>& row : Rows()) {
            atRowEnd[row.front()] = true;
            atRowEnd[row.back()] = true;
        }
        std::vector<std::optional<bool>> blockAtOuterEdge(mLayout.mBlocks.size());
        const auto blockOuter = [&](std::uint32_t block) {
            std::optional<bool>& outer = blockAtOuterEdge[block];
            if (!outer.has_value()) {
                outer = SidesOf(mLayout.mBlocks[block].mArea, mReaches).mOuterSideM >= kLeastSideM;
            }
            return *outer;
        };
        std::vector<std::uint32_t> rowEnds;
        std::vector<std::uint32_t> outer;
        for (const std::uint32_t lot : candidates) {
            if (atRowEnd[lot] && blockOuter(mLayout.mLots[lot].mBlock)) {
                rowEnds.push_back(lot);
            }
            if (OfferOf(lot).mAtOuterEdge) {
                outer.push_back(lot);
            }
        }
        const auto fromCentre = [&](std::uint32_t lot) {
            return DistanceM(OfferOf(lot).mCentroid, mLayout.mCentre);
        };
        const std::array<const std::vector<std::uint32_t>*, 3> tiers = {&rowEnds, &outer,
                                                                        &candidates};
        for (const std::vector<std::uint32_t>* lots : tiers) {
            if (const std::optional<std::uint32_t> lot = Largest(*lots, fromCentre);
                lot.has_value()) {
                Take(*lot, AmenityKind::RainBasin);
                return;
            }
        }
    }

    // The centroids of the places of `kind` in the Settlement: Lots with it, and Blocks with it
    // that hold no such Lot.
    [[nodiscard]] std::vector<GridPoint> PlacesOf(AmenityKind kind) const {
        std::vector<GridPoint> places;
        std::vector<bool> blockHasLot(mLayout.mBlocks.size(), false);
        for (const Lot& lot : mLayout.mLots) {
            if (lot.mAmenity == kind) {
                places.push_back(CentroidOf(lot.mArea));
                blockHasLot[lot.mBlock] = true;
            }
        }
        for (std::size_t i = 0; i < mLayout.mBlocks.size(); ++i) {
            const Block& block = mLayout.mBlocks[i];
            if (block.mAmenity == kind && !block.mPartOf.has_value() && !blockHasLot[i] &&
                !block.mArea.empty()) {
                places.push_back(CentroidOf(block.mArea));
            }
        }
        return places;
    }

    static std::optional<double> NearestM(std::span<const GridPoint> points, const GridPoint& to) {
        std::optional<double> nearest;
        for (const GridPoint& point : points) {
            const double distanceM = DistanceM(point, to);
            if (!nearest.has_value() || distanceM < *nearest) {
                nearest = distanceM;
            }
        }
        return nearest;
    }

    // The least width along the row that the three Lots of a kindergarten of each District Kind
    // reach together, in metres.
    [[nodiscard]] std::vector<double> LeastWidthsM(std::span<const AmenityLine> lines) const {
        std::vector<double> widths(mKinds.mFile->mDistrictKinds.size(), 0.0);
        for (const AmenityLine& line : lines) {
            const std::optional<std::uint32_t> district = mKinds.DistrictOf(line.mKind);
            if (!district.has_value() || line.mKind >= widths.size()) {
                continue;
            }
            AmenityValues values(mLayout, *district, *mKinds.mFile, line.mKind, mSettings);
            const std::optional<double> widthM = values.Number(
                line.mDefinition->mWidthM, line.mDefinition->mName + std::string(".width"));
            widths[line.mKind] = kKindergartenWidthShare * widthM.value_or(0.0);
        }
        return widths;
    }

    // How wide the Lots `lots` are together along `along`: from the first to the last of their
    // points, in metres.
    [[nodiscard]] double WidthAlongM(std::span<const std::uint32_t> lots,
                                     const Direction& along) const {
        std::optional<double> least;
        std::optional<double> largest;
        for (const std::uint32_t lot : lots) {
            for (const Ring& ring : mLayout.mLots[lot].mArea) {
                for (const GridPoint& point : ring) {
                    const double atM = AlongM(point, along);
                    least = least.has_value() ? std::min(*least, atM) : atM;
                    largest = largest.has_value() ? std::max(*largest, atM) : atM;
                }
            }
        }
        return least.has_value() && largest.has_value() ? *largest - *least : 0.0;
    }

    void PlaceKindergarten(std::span<const AmenityLine> lines) {
        std::vector<std::size_t> kinds;
        for (const AmenityLine& line : lines) {
            kinds.push_back(line.mKind);
        }
        const std::vector<double> leastWidthsM = LeastWidthsM(lines);
        std::vector<ThreeLots> threes;
        for (const std::vector<std::uint32_t>& row : Rows()) {
            if (row.size() < kKindergartenLots + 2) {
                continue;
            }
            const std::size_t kind = KindOfLot(row.front());
            const Direction along = DirectionOf(FacingOf(mLayout.mLots[row.front()]));
            // Not at the ends of the row, where Lots reach round a corner or to the slanted end of
            // the Block, and Placement builds along a shorter front.
            for (std::size_t first = 1; first + kKindergartenLots < row.size(); ++first) {
                const std::span<const std::uint32_t> lots(&row[first], kKindergartenLots);
                const bool fits = std::ranges::all_of(lots, [&](std::uint32_t lot) {
                    return MayTake(lot, kinds) && !OfferOf(lot).mAtMainStreet &&
                           !OfferOf(lot).mAtCorner;
                });
                if (!fits || WidthAlongM(lots, along) < leastWidthsM[kind]) {
                    continue;
                }
                double squareM = 0.0;
                for (const std::uint32_t lot : lots) {
                    squareM += OfferOf(lot).mAreaSquareM;
                }
                if (!HasRoom(kind, squareM)) {
                    continue;
                }
                Rings together;
                for (const std::uint32_t lot : lots) {
                    const Rings& area = mLayout.mLots[lot].mArea;
                    together.insert(together.end(), area.begin(), area.end());
                }
                ThreeLots three{.mToCentreM =
                                    DistanceM(OfferOf(lots[1]).mCentroid, mLayout.mCentre),
                                .mCentroid = CentroidOf(together)};
                std::ranges::copy(lots, three.mLots.begin());
                threes.push_back(three);
            }
        }
        // Nearest the Centre, the one with the first middle Lot first: a total order (ADR 0001).
        std::ranges::sort(threes, [](const ThreeLots& a, const ThreeLots& b) {
            return a.mToCentreM != b.mToCentreM ? a.mToCentreM < b.mToCentreM
                                                : a.mLots[1] < b.mLots[1];
        });
        const std::vector<GridPoint> others = PlacesOf(AmenityKind::Kindergarten);
        const auto apart = [&](const ThreeLots& three) {
            const std::optional<double> nearestM = NearestM(others, three.mCentroid);
            return !nearestM.has_value() || *nearestM > kKindergartensApartM;
        };
        if (std::ranges::any_of(threes, apart)) {
            std::erase_if(threes, [&](const ThreeLots& three) { return !apart(three); });
        }
        for (const ThreeLots& three : threes) {
            std::optional<bool> joined = Join(three);
            if (!joined.has_value()) {
                LogFailure("a kindergarten");
                return;
            }
            if (*joined) {
                return;
            }
        }
    }

    // Joins the three Lots of `three` into one of a kindergarten: whether they make one area
    // without holes, and then it is joined; std::nullopt when Clipper2 failed.
    std::optional<bool> Join(const ThreeLots& three) {
        Rings pieces;
        double squareM = 0.0;
        for (const std::uint32_t lot : three.mLots) {
            const Rings& area = mLayout.mLots[lot].mArea;
            pieces.insert(pieces.end(), area.begin(), area.end());
            squareM += SignedSquareMetres(area);
        }
        std::optional<std::vector<Rings>> joined = JoinLand(pieces);
        if (!joined.has_value()) {
            return std::nullopt;
        }
        if (joined->size() != 1 || joined->front().size() != 1) {
            return false;
        }
        const Lot& middle = mLayout.mLots[three.mLots[1]];
        const Lot joinedLot{
            .mBlock = middle.mBlock, .mArea = joined->front(), .mDraw = middle.mDraw};
        if (!HoldsKindergarten(joinedLot)) {
            return false;
        }
        const std::uint32_t first = std::ranges::min(three.mLots);
        mUsedSquareM[KindOfLot(three.mLots[1])] += squareM;
        Lot kindergarten{.mBlock = middle.mBlock,
                         .mArea = std::move(joined->front()),
                         .mPartner = std::nullopt,
                         .mAmenity = AmenityKind::Kindergarten,
                         .mKeptChoices = middle.mKeptChoices,
                         .mDraw = middle.mDraw};
        std::array<std::uint32_t, kKindergartenLots> lots = three.mLots;
        std::ranges::sort(lots, std::ranges::greater{});
        for (const std::uint32_t lot : lots) {
            if (lot != first) {
                RemoveOne(lot);
            }
        }
        mLayout.mLots[first] = std::move(kindergarten);
        mOffers[first].reset();
        return true;
    }

    // Whether `lot`, three Lots joined, is a Lot for a kindergarten: its front turns at no corner,
    // and it is kKindergartenLeastDepthM deep all along its building.
    [[nodiscard]] bool HoldsKindergarten(const Lot& lot) const {
        const LotFront front = FrontOfLot(lot, mLayout.mBlocks[lot.mBlock], mReaches.mAll);
        if (!front.mFrame.has_value() || front.mCorner.has_value()) {
            return false;
        }
        const Ring& outline = lot.mArea.front();
        const auto deepAt = [&](double acrossM) {
            return DepthAtM(*front.mFrame, outline, acrossM) >= kKindergartenLeastDepthM;
        };
        const double middleM = RulesAcrossM(lot, front).MiddleM();
        const double leftM = middleM - (kKindergartenBuildingWidthM / 2.0);
        const double rightM = middleM + (kKindergartenBuildingWidthM / 2.0);
        // Between the corners of the Lot its depth changes evenly, so it is least at one of them or
        // at an end of the building.
        return deepAt(leftM) && deepAt(rightM) &&
               std::ranges::all_of(outline, [&](const GridPoint& point) {
                   const double acrossM = front.mFrame->AcrossOf(point);
                   return acrossM <= leftM || acrossM >= rightM || deepAt(acrossM);
               });
    }

    // RemoveLot, keeping mOffers and the Lots to furnish right. Only Lots of this Phase move (ADR
    // 0005).
    void RemoveOne(std::uint32_t lot) {
        for (std::size_t i = lot; i < mLayout.mLots.size(); ++i) {
            const Block& block = mLayout.mBlocks[mLayout.mLots[i].mBlock];
            CITY_GRAMMAR_ASSERT(mLayout.mDistricts[block.mDistrict].mPhase == mPhase,
                                "only Lots of the Phase move");
        }
        RemoveLot(mLayout, lot);
        mOffers.erase(mOffers.begin() + static_cast<std::ptrdiff_t>(lot));
        for (std::uint32_t& furnished : mFurnish) {
            CITY_GRAMMAR_ASSERT(furnished != lot, "a Lot to furnish stays");
            if (furnished > lot) {
                --furnished;
            }
        }
    }

    void PlacePlayground(std::span<const std::size_t> kinds) {
        std::vector<std::uint32_t> candidates = Candidates(kinds);
        if (std::ranges::any_of(candidates,
                                [&](std::uint32_t lot) { return !OfferOf(lot).mAtMainStreet; })) {
            std::erase_if(candidates,
                          [&](std::uint32_t lot) { return OfferOf(lot).mAtMainStreet; });
        }
        std::optional<std::uint32_t> lot;
        if (mPlaygrounds == 0) {
            Rings districts;
            for (std::size_t i = 0; i < mLayout.mDistricts.size(); ++i) {
                const std::optional<std::size_t>& kind = mKinds.mKindOfDistrict[i];
                if (kind.has_value() && std::ranges::find(kinds, *kind) != kinds.end()) {
                    const Rings& outline = mLayout.mDistricts[i].mOutline;
                    districts.insert(districts.end(), outline.begin(), outline.end());
                }
            }
            const GridPoint middle = CentroidOf(districts);
            lot = Largest(candidates, [&](std::uint32_t candidate) {
                return -DistanceM(OfferOf(candidate).mCentroid, middle);
            });
        } else {
            const std::vector<GridPoint> playgrounds = PlacesOf(AmenityKind::Playground);
            lot = Largest(candidates, [&](std::uint32_t candidate) {
                return NearestM(playgrounds, OfferOf(candidate).mCentroid).value_or(0.0);
            });
        }
        if (lot.has_value()) {
            Take(*lot, AmenityKind::Playground);
            ++mPlaygrounds;
        }
    }

    // Adds the water, the open land and the trees of the rain basins and playgrounds.
    void Furnish() {
        const std::optional<Rings> streetLand = StreetLandOf(mLayout);
        if (!streetLand.has_value()) {
            LogFailure("the land of their streets");
            return;
        }
        const TreeObstacles obstacles(mLayout, *streetLand);
        std::vector<Tree> trees;
        for (const std::uint32_t lot : mFurnish) {
            const Lot& theLot = mLayout.mLots[lot];
            if (theLot.mAmenity == AmenityKind::RainBasin) {
                FurnishRainBasin(lot);
            } else {
                mLayout.mOpenLand.push_back({.mKind = OpenLandKind::Playground,
                                             .mBlock = theLot.mBlock,
                                             .mLot = lot,
                                             .mArea = theLot.mArea});
                PlantPlaygroundTrees(lot, obstacles, trees);
            }
        }
        std::ranges::move(trees, std::back_inserter(mLayout.mTrees));
    }

    void AddGreen(std::uint32_t lot, std::vector<Rings> pieces) {
        for (Rings& piece : pieces) {
            TidyArea(piece);
            if (!piece.empty()) {
                mLayout.mOpenLand.push_back({.mKind = OpenLandKind::Green,
                                             .mBlock = mLayout.mLots[lot].mBlock,
                                             .mLot = lot,
                                             .mArea = std::move(piece)});
            }
        }
    }

    void FurnishRainBasin(std::uint32_t lot) {
        const Rings& area = mLayout.mLots[lot].mArea;
        const std::optional<Rings> shrunk =
            OffsetRings(area, -MetresToGu(kRainBasinInsetM), OffsetJoin::Mitre);
        std::optional<std::vector<Rings>> water;
        std::optional<std::vector<Rings>> green;
        if (shrunk.has_value()) {
            water = BooleanAreas(BooleanOperation::Union, *shrunk, {});
            green = BooleanAreas(BooleanOperation::Difference, area, *shrunk);
        }
        if (!water.has_value() || !green.has_value()) {
            LogFailure("a rain basin");
            AddGreen(lot, {area});
            return;
        }
        double waterSquareM = 0.0;
        for (const Rings& piece : *water) {
            waterSquareM += SignedSquareMetres(piece);
        }
        if (waterSquareM < kLeastRainBasinWaterSquareM) {
            AddGreen(lot, {area});
            return;
        }
        for (Rings& piece : *water) {
            TidyArea(piece);
            if (!piece.empty()) {
                mLayout.mWater.push_back(std::move(piece));
            }
        }
        AddGreen(lot, std::move(*green));
    }

    // The trees of the playground on Lot `lot`, as AddLotAmenities says.
    void PlantPlaygroundTrees(std::uint32_t lot, const TreeObstacles& obstacles,
                              std::vector<Tree>& trees) const {
        const Rings& area = mLayout.mLots[lot].mArea;
        // When Clipper2 fails, which on the grid is our bug, the playground has no trees.
        const std::optional<Rings> inset =
            OffsetRings(area, -MetresToGu(kPlaygroundTreeInsetM), OffsetJoin::Mitre);
        if (!inset.has_value()) {
            return;
        }
        const TreePlanter planter(mSettings.mSeed, TreeSite::Playground, lot, obstacles);
        std::size_t tree = 0;
        for (const Ring& ring : *inset) {
            // Only outer rings, counter-clockwise, have the land on their left.
            if (TwiceSignedArea(ring).Sign() <= 0) {
                continue;
            }
            const std::vector<PointM> points = InMetres(ring);
            const std::size_t count = points.size();
            // Whether each edge faces a street: the point twice the inset beyond its middle, the
            // inset beyond the Lot's edge, lies on the land of the streets.
            std::vector<bool> towardsStreet(count, false);
            for (std::size_t i = 0; i < count; ++i) {
                const PointM& from = points[i];
                const PointM& to = points[(i + 1) % count];
                const PointM middle{.mEastM = (from.mEastM + to.mEastM) / 2.0,
                                    .mNorthM = (from.mNorthM + to.mNorthM) / 2.0};
                const Direction outwards = Opposite(LeftOf(DirectionFrom(from, to)));
                const GridPoint probe =
                    ToGrid(Moved(middle, outwards, 2.0 * kPlaygroundTreeInsetM));
                towardsStreet[i] = MiddleOnLand(mReaches.mAll, probe, probe);
            }
            for (std::size_t i = 0; i < count; ++i) {
                if (towardsStreet[i]) {
                    continue;
                }
                const PointM& from = points[i];
                const PointM& to = points[(i + 1) % count];
                const double lengthM = DistanceBetweenM(from, to);
                const auto steps = static_cast<std::size_t>(
                    std::max(1.0, std::floor((lengthM / kPlaygroundTreeStepM) + 0.5)));
                const Direction direction = DirectionFrom(from, to);
                // The corner at the start belongs to the edge before it, unless that faces a
                // street.
                const std::size_t start = towardsStreet[(i + count - 1) % count] ? 1 : 0;
                for (std::size_t step = start; step < steps; ++step) {
                    const double atM =
                        lengthM * static_cast<double>(step) / static_cast<double>(steps);
                    planter.Plant(trees, tree, ToGrid(Moved(from, direction, atM)), area, 0, 0);
                    ++tree;
                }
            }
        }
    }

    Layout& mLayout;
    std::uint32_t mPhase;
    std::span<const RuleFile> mFiles;
    const SettlementSettings& mSettings;
    LogSink* mLogSink;
    PhaseDistrictKinds mKinds;
    // For each District Kind of mKinds.mFile, how much of its land its Amenities take, in square
    // metres.
    std::vector<double> mUsedSquareM;
    AmenityReaches mReaches;
    // For each Lot of the Layout what it offers, once OfferOf has worked it out.
    std::vector<std::optional<LotOffer>> mOffers;
    // The Lots of the rain basins and playgrounds laid out, in order, to furnish at the end.
    std::vector<std::uint32_t> mFurnish;
    // How many playgrounds this Phase has got.
    std::size_t mPlaygrounds = 0;
};

} // namespace

bool TakesLots(const AmenityDefinition& line) {
    return line.mKind == AmenityKind::RainBasin || line.mKind == AmenityKind::Playground ||
           (line.mKind == AmenityKind::Kindergarten && line.mLengthM.empty());
}

std::vector<DueLotAmenity> DueLotAmenities(const Layout& layout, std::uint32_t phase,
                                           std::span<const RuleFile> files,
                                           const SettlementSettings& settings) {
    const std::vector<DueAmenity> due = DueAmenities(layout, files, settings);
    std::vector<DueLotAmenity> lots;
    for (const AmenityKind kind : kLotOrder) {
        DueLotAmenity amenity{.mKind = kind};
        for (const DueAmenity& line : due) {
            if (line.mPhase != phase || line.mDefinition->mKind != kind) {
                continue;
            }
            const std::size_t before = amenity.mLines.size();
            std::ranges::copy_if(line.mLines, std::back_inserter(amenity.mLines),
                                 [](const AmenityLine& l) { return TakesLots(*l.mDefinition); });
            if (amenity.mLines.size() > before) {
                amenity.mCount += line.mCount;
            }
        }
        amenity.mCount -= PlacesInPhase(layout, kind, phase);
        if (amenity.mCount > 0) {
            lots.push_back(std::move(amenity));
        }
    }
    return lots;
}

void AddLotAmenities(Layout& layout, std::uint32_t phase, std::span<const RuleFile> files,
                     const SettlementSettings& settings, LogSink* logSink) {
    CITY_GRAMMAR_ASSERT(phase < layout.mPhases.size(), "the Phase exists");
    LotPlanner planner(layout, phase, files, settings, logSink);
    planner.Run();
}

void RemoveLot(Layout& layout, std::uint32_t lot) {
    CITY_GRAMMAR_ASSERT(lot < layout.mLots.size(), "the Lot exists");
    layout.mLots.erase(layout.mLots.begin() + static_cast<std::ptrdiff_t>(lot));
    const auto moved = [lot](std::uint32_t& index) {
        CITY_GRAMMAR_ASSERT(index != lot, "nothing names the Lot taken out");
        if (index > lot) {
            --index;
        }
    };
    for (Lot& other : layout.mLots) {
        if (other.mPartner == lot) {
            other.mPartner.reset();
        } else if (other.mPartner.has_value()) {
            moved(*other.mPartner);
        }
    }
    for (Footprint& footprint : layout.mFootprints) {
        moved(footprint.mLot);
    }
    for (OpenLand& land : layout.mOpenLand) {
        if (land.mLot.has_value()) {
            moved(*land.mLot);
        }
    }
    for (WallLine& wall : layout.mWalls) {
        if (wall.mLot.has_value()) {
            moved(*wall.mLot);
        }
    }
}

} // namespace CityGrammar::Detail
