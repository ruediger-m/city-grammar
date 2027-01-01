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

// Whether `line` is one of the village edge, which takes Lots.
bool TakesLots(const AmenityDefinition& line) {
    return line.mKind == AmenityKind::RainBasin || line.mKind == AmenityKind::Playground ||
           (line.mKind == AmenityKind::Kindergarten && line.mLengthM.empty());
}

double SquareMetresOf(std::span<const Ring> area) {
    return TwiceAreaToSquareMetres(TwiceSignedArea(area));
}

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
struct LotSite {
    GridPoint mCentroid = {};
    double mAreaSquareM = 0.0;
    bool mAtMainStreet = false;
    bool mAtOuterEdge = false;
    // Whether its street front turns at a corner (FrontOfLot).
    bool mAtCorner = false;
};

// Three Lots that follow each other in a row, for a kindergarten.
struct Three {
    std::array<std::uint32_t, kKindergartenLots> mLots = {};
    double mToCentreM = 0.0;
};

// Lays out the Amenities that take Lots of one Phase.
class LotPlanner {
public:
    LotPlanner(Layout& layout, std::uint32_t phase, std::span<const RuleFile> files,
               const SettlementSettings& settings, LogSink* logSink)
        : mLayout(layout), mPhase(phase), mFiles(files), mSettings(settings), mLogSink(logSink) {
        for (const District& district : layout.mDistricts) {
            std::optional<std::size_t> kind;
            if (district.mPhase == phase) {
                const auto file = std::ranges::find(files, district.mEra, &RuleFile::mEra);
                if (file != files.end()) {
                    if (const DistrictKind* found =
                            DistrictKindNamed(*file, district.mDistrictKind);
                        found != nullptr) {
                        mFile = &*file;
                        kind = DistrictKindIndex(*file, *found);
                    }
                }
            }
            mKindOfDistrict.push_back(kind);
        }
    }

    void Run() {
        if (mFile == nullptr) {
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
        const std::uint32_t district = mLayout.mBlocks[block].mDistrict;
        return district < mKindOfDistrict.size() ? mKindOfDistrict[district] : std::nullopt;
    }

    // The land of each District Kind in the Phase, and what its Amenities take already.
    void CountLand() {
        mLandSquareM.assign(mFile->mDistrictKinds.size(), 0.0);
        mUsedSquareM.assign(mFile->mDistrictKinds.size(), 0.0);
        for (std::size_t i = 0; i < mLayout.mDistricts.size(); ++i) {
            if (const std::optional<std::size_t>& kind = mKindOfDistrict[i]; kind.has_value()) {
                mLandSquareM[*kind] += SquareMetresOf(mLayout.mDistricts[i].mOutline);
            }
        }
        for (std::size_t i = 0; i < mLayout.mBlocks.size(); ++i) {
            const std::optional<std::size_t> kind = KindOfBlock(static_cast<std::uint32_t>(i));
            if (kind.has_value() && mLayout.mBlocks[i].mAmenity.has_value()) {
                mUsedSquareM[*kind] += SquareMetresOf(mLayout.mBlocks[i].mArea);
            }
        }
        for (const Lot& lot : mLayout.mLots) {
            const std::optional<std::size_t> kind = KindOfBlock(lot.mBlock);
            if (kind.has_value() && lot.mAmenity.has_value() &&
                !mLayout.mBlocks[lot.mBlock].mAmenity.has_value()) {
                mUsedSquareM[*kind] += SquareMetresOf(lot.mArea);
            }
        }
    }

    [[nodiscard]] bool HasRoom(std::size_t kind, double squareM) const {
        return mUsedSquareM[kind] + squareM <= mLandSquareM[kind] * kAmenityLandShare;
    }

    // Whether Lot `lot` may take an Amenity of a District Kind of `kinds`.
    [[nodiscard]] bool Counts(std::uint32_t lot, std::span<const std::size_t> kinds) const {
        const Lot& theLot = mLayout.mLots[lot];
        if (!theLot.mDraw.has_value() || theLot.mDraw->mCutFor != DrawKind::SingleHouse ||
            theLot.mAmenity.has_value() || theLot.mArea.empty() ||
            mLayout.mBlocks[theLot.mBlock].mAmenity.has_value()) {
            return false;
        }
        const std::optional<std::size_t> kind = KindOfBlock(theLot.mBlock);
        return kind.has_value() && std::ranges::find(kinds, *kind) != kinds.end();
    }

    [[nodiscard]] LotSite SiteOf(std::uint32_t lot) const {
        const Rings& area = mLayout.mLots[lot].mArea;
        LotSite site{.mCentroid = CentroidOf(area),
                     .mAreaSquareM = SquareMetresOf(area),
                     .mAtCorner =
                         FrontOfLot(mLayout.mLots[lot], mLayout.mBlocks[mLayout.mLots[lot].mBlock],
                                    mReaches.mAll)
                             .mCorner.has_value()};
        for (const Ring& ring : area) {
            for (std::size_t i = 0; i < ring.size(); ++i) {
                const GridPoint& from = ring[i];
                const GridPoint& to = ring[(i + 1) % ring.size()];
                if (from == to) {
                    continue;
                }
                site.mAtMainStreet = site.mAtMainStreet || AtMainStreet(mReaches, from, to);
                site.mAtOuterEdge = site.mAtOuterEdge || AtOuterEdge(mReaches, from, to);
            }
        }
        return site;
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
        mUsedSquareM[KindOfBlock(theLot.mBlock).value_or(0)] += SquareMetresOf(theLot.mArea);
        theLot.mAmenity = kind;
        mFurnish.push_back(lot);
    }

    // The Lots of this Phase that may take an Amenity of `kinds` and have room for it.
    [[nodiscard]] std::vector<std::uint32_t> Candidates(std::span<const std::size_t> kinds,
                                                        const std::vector<LotSite>& sites) const {
        std::vector<std::uint32_t> lots;
        for (std::size_t i = 0; i < mLayout.mLots.size(); ++i) {
            const auto lot = static_cast<std::uint32_t>(i);
            if (Counts(lot, kinds) &&
                HasRoom(KindOfBlock(mLayout.mLots[i].mBlock).value_or(0), sites[i].mAreaSquareM)) {
                lots.push_back(lot);
            }
        }
        return lots;
    }

    [[nodiscard]] std::vector<LotSite> Sites(std::span<const std::size_t> kinds) const {
        std::vector<LotSite> sites(mLayout.mLots.size());
        for (std::size_t i = 0; i < mLayout.mLots.size(); ++i) {
            if (Counts(static_cast<std::uint32_t>(i), kinds)) {
                sites[i] = SiteOf(static_cast<std::uint32_t>(i));
            }
        }
        return sites;
    }

    void PlaceRainBasin(std::span<const std::size_t> kinds) {
        const std::vector<LotSite> sites = Sites(kinds);
        const std::vector<std::uint32_t> candidates = Candidates(kinds, sites);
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
            if (sites[lot].mAtOuterEdge) {
                outer.push_back(lot);
            }
        }
        const auto fromCentre = [&](std::uint32_t lot) {
            return DistanceM(sites[lot].mCentroid, mLayout.mCentre);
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
        std::vector<double> widths(mFile->mDistrictKinds.size(), 0.0);
        for (const AmenityLine& line : lines) {
            const auto district = std::ranges::find(mKindOfDistrict, line.mKind);
            if (district == mKindOfDistrict.end() || line.mKind >= widths.size()) {
                continue;
            }
            AmenityValues values(mLayout,
                                 static_cast<std::uint32_t>(district - mKindOfDistrict.begin()),
                                 *mFile, line.mKind, mSettings);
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
        const std::vector<LotSite> sites = Sites(kinds);
        std::vector<Three> threes;
        for (const std::vector<std::uint32_t>& row : Rows()) {
            if (row.size() < kKindergartenLots + 2) {
                continue;
            }
            const std::size_t kind = KindOfBlock(mLayout.mLots[row.front()].mBlock).value_or(0);
            const Direction along = DirectionOf(FacingOf(mLayout.mLots[row.front()]));
            // Not at the ends of the row, where Lots reach round a corner or to the slanted end of
            // the Block, and Placement builds along a shorter front.
            for (std::size_t first = 1; first + kKindergartenLots < row.size(); ++first) {
                const std::span<const std::uint32_t> lots(&row[first], kKindergartenLots);
                const bool fits = std::ranges::all_of(lots, [&](std::uint32_t lot) {
                    return Counts(lot, kinds) && !sites[lot].mAtMainStreet && !sites[lot].mAtCorner;
                });
                if (!fits || WidthAlongM(lots, along) < leastWidthsM[kind]) {
                    continue;
                }
                double squareM = 0.0;
                for (const std::uint32_t lot : lots) {
                    squareM += sites[lot].mAreaSquareM;
                }
                if (!HasRoom(kind, squareM)) {
                    continue;
                }
                Three three{.mToCentreM = DistanceM(sites[lots[1]].mCentroid, mLayout.mCentre)};
                std::ranges::copy(lots, three.mLots.begin());
                threes.push_back(three);
            }
        }
        // Nearest the Centre, the one with the first middle Lot first: a total order (ADR 0001).
        std::ranges::sort(threes, [](const Three& a, const Three& b) {
            return a.mToCentreM != b.mToCentreM ? a.mToCentreM < b.mToCentreM
                                                : a.mLots[1] < b.mLots[1];
        });
        const std::vector<GridPoint> others = PlacesOf(AmenityKind::Kindergarten);
        const auto apart = [&](const Three& three) {
            const std::optional<double> nearestM =
                NearestM(others, sites[three.mLots[1]].mCentroid);
            return !nearestM.has_value() || *nearestM > kKindergartensApartM;
        };
        if (std::ranges::any_of(threes, apart)) {
            std::erase_if(threes, [&](const Three& three) { return !apart(three); });
        }
        for (const Three& three : threes) {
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
    std::optional<bool> Join(const Three& three) {
        Rings pieces;
        double squareM = 0.0;
        for (const std::uint32_t lot : three.mLots) {
            const Rings& area = mLayout.mLots[lot].mArea;
            pieces.insert(pieces.end(), area.begin(), area.end());
            squareM += SquareMetresOf(area);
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
        if (!DeepEnough(joinedLot)) {
            return false;
        }
        const std::uint32_t first = std::ranges::min(three.mLots);
        mUsedSquareM[KindOfBlock(middle.mBlock).value_or(0)] += squareM;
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
        return true;
    }

    // Whether `lot`, three Lots joined, is a Lot for a kindergarten: its front turns at no corner,
    // and it is kKindergartenLeastDepthM deep where its building stands.
    [[nodiscard]] bool DeepEnough(const Lot& lot) const {
        const LotFront front = FrontOfLot(lot, mLayout.mBlocks[lot.mBlock], mReaches.mAll);
        if (!front.mFrame.has_value() || front.mCorner.has_value()) {
            return false;
        }
        const AcrossSpan span = RulesAcrossM(lot, front);
        const double quarterM = span.WidthM() / 4.0;
        return std::ranges::all_of(std::array{-quarterM, 0.0, quarterM}, [&](double offsetM) {
            return DepthAtM(*front.mFrame, lot.mArea.front(), span.MiddleM() + offsetM) >=
                   kKindergartenLeastDepthM;
        });
    }

    // RemoveLot, keeping the Lots to furnish right.
    void RemoveOne(std::uint32_t lot) {
        if (const std::optional<std::uint32_t> partner = mLayout.mLots[lot].mPartner;
            partner.has_value()) {
            mLayout.mLots[*partner].mPartner.reset();
        }
        RemoveLot(mLayout, lot);
        for (std::uint32_t& furnished : mFurnish) {
            CITY_GRAMMAR_ASSERT(furnished != lot, "a Lot to furnish stays");
            if (furnished > lot) {
                --furnished;
            }
        }
    }

    void PlacePlayground(std::span<const std::size_t> kinds) {
        const std::vector<LotSite> sites = Sites(kinds);
        std::vector<std::uint32_t> candidates = Candidates(kinds, sites);
        if (std::ranges::any_of(candidates,
                                [&](std::uint32_t lot) { return !sites[lot].mAtMainStreet; })) {
            std::erase_if(candidates, [&](std::uint32_t lot) { return sites[lot].mAtMainStreet; });
        }
        std::optional<std::uint32_t> lot;
        if (mPlaygrounds == 0) {
            Rings districts;
            for (std::size_t i = 0; i < mLayout.mDistricts.size(); ++i) {
                const std::optional<std::size_t>& kind = mKindOfDistrict[i];
                if (kind.has_value() && std::ranges::find(kinds, *kind) != kinds.end()) {
                    const Rings& outline = mLayout.mDistricts[i].mOutline;
                    districts.insert(districts.end(), outline.begin(), outline.end());
                }
            }
            const GridPoint middle = CentroidOf(districts);
            lot = Largest(candidates, [&](std::uint32_t candidate) {
                return -DistanceM(sites[candidate].mCentroid, middle);
            });
        } else {
            const std::vector<GridPoint> playgrounds = PlacesOf(AmenityKind::Playground);
            lot = Largest(candidates, [&](std::uint32_t candidate) {
                return NearestM(playgrounds, sites[candidate].mCentroid).value_or(0.0);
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
            waterSquareM += SquareMetresOf(piece);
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
    const RuleFile* mFile = nullptr;
    // For each District, its District Kind in mFile when it is one of this Phase.
    std::vector<std::optional<std::size_t>> mKindOfDistrict;
    // For each District Kind of mFile, the land of its Districts in the Phase, and how much of it
    // its Amenities take, in square metres.
    std::vector<double> mLandSquareM;
    std::vector<double> mUsedSquareM;
    AmenityReaches mReaches;
    // The Lots of the rain basins and playgrounds laid out, in order, to furnish at the end.
    std::vector<std::uint32_t> mFurnish;
    // How many playgrounds this Phase has got.
    std::size_t mPlaygrounds = 0;
};

} // namespace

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
