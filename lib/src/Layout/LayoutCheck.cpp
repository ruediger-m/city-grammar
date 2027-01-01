#include "Layout/LayoutCheck.hpp"

#include "Geometry/Bounds.hpp"
#include "Geometry/Clipper.hpp"
#include "Geometry/Grid.hpp"
#include "Geometry/Int128.hpp"
#include "Geometry/Polygon.hpp"
#include "Geometry/Predicates.hpp"
#include "Geometry/Rings.hpp"
#include "Layout/Layout.hpp"
#include "Layout/Passages.hpp"
#include "Layout/StreetLand.hpp"
#include "Rules/Facts.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <format>
#include <numeric>
#include <optional>
#include <span>
#include <string>
#include <utility>
#include <vector>

namespace CityGrammar::Detail {

namespace {

using Kind = LayoutMistake::Kind;
using Mistakes = std::vector<LayoutMistake>;

ElementIndex At(LayoutElement element, std::size_t index) {
    return {.mElement = element, .mIndex = static_cast<std::uint32_t>(index)};
}

void Report(Mistakes& mistakes, Kind kind, ElementIndex first,
            std::optional<ElementIndex> second = std::nullopt) {
    mistakes.push_back({.mKind = kind, .mFirst = first, .mSecond = second});
}

// The District of `footprint`: that of its Lot's Block, by index, wherever it lies. The indices
// have to be sound.
std::uint32_t DistrictOf(const Layout& layout, const Footprint& footprint) {
    return layout.mBlocks[layout.mLots[footprint.mLot].mBlock].mDistrict;
}

// The data.

void CheckIndices(const Layout& layout, Mistakes& mistakes) {
    for (std::size_t i = 0; i < layout.mDistricts.size(); ++i) {
        if (layout.mDistricts[i].mPhase >= layout.mPhases.size()) {
            Report(mistakes, Kind::IndexOutOfRange, At(LayoutElement::District, i),
                   At(LayoutElement::Phase, layout.mDistricts[i].mPhase));
        } else if (layout.mDistricts[i].mEra != layout.mPhases[layout.mDistricts[i].mPhase].mEra) {
            Report(mistakes, Kind::EraNotThatOfPhase, At(LayoutElement::District, i),
                   At(LayoutElement::Phase, layout.mDistricts[i].mPhase));
        }
    }
    for (std::size_t i = 0; i < layout.mBlocks.size(); ++i) {
        if (layout.mBlocks[i].mDistrict >= layout.mDistricts.size()) {
            Report(mistakes, Kind::IndexOutOfRange, At(LayoutElement::Block, i),
                   At(LayoutElement::District, layout.mBlocks[i].mDistrict));
        }
        const std::optional<std::uint32_t> partOf = layout.mBlocks[i].mPartOf;
        if (partOf.has_value() && *partOf >= layout.mBlocks.size()) {
            Report(mistakes, Kind::IndexOutOfRange, At(LayoutElement::Block, i),
                   At(LayoutElement::Block, *partOf));
        }
    }
    for (std::size_t i = 0; i < layout.mLots.size(); ++i) {
        if (layout.mLots[i].mBlock >= layout.mBlocks.size()) {
            Report(mistakes, Kind::IndexOutOfRange, At(LayoutElement::Lot, i),
                   At(LayoutElement::Block, layout.mLots[i].mBlock));
        }
    }
    for (std::size_t i = 0; i < layout.mLots.size(); ++i) {
        const std::optional<std::uint32_t> partner = layout.mLots[i].mPartner;
        if (partner.has_value() && *partner >= layout.mLots.size()) {
            Report(mistakes, Kind::IndexOutOfRange, At(LayoutElement::Lot, i),
                   At(LayoutElement::Lot, *partner));
        }
    }
    for (std::size_t i = 0; i < layout.mFootprints.size(); ++i) {
        const Footprint& footprint = layout.mFootprints[i];
        if (footprint.mLot >= layout.mLots.size()) {
            Report(mistakes, Kind::IndexOutOfRange, At(LayoutElement::Footprint, i),
                   At(LayoutElement::Lot, footprint.mLot));
        }
        if (footprint.mMainBuilding.has_value() &&
            *footprint.mMainBuilding >= layout.mFootprints.size()) {
            Report(mistakes, Kind::IndexOutOfRange, At(LayoutElement::Footprint, i),
                   At(LayoutElement::Footprint, *footprint.mMainBuilding));
        }
    }
    // Open land and wall lines name a Block and maybe a Lot alike.
    const auto checkBlockAndLot = [&](ElementIndex element, std::uint32_t block,
                                      std::optional<std::uint32_t> lot) {
        if (block >= layout.mBlocks.size()) {
            Report(mistakes, Kind::IndexOutOfRange, element, At(LayoutElement::Block, block));
        }
        if (lot.has_value() && *lot >= layout.mLots.size()) {
            Report(mistakes, Kind::IndexOutOfRange, element, At(LayoutElement::Lot, *lot));
        } else if (lot.has_value() && block < layout.mBlocks.size() &&
                   layout.mLots[*lot].mBlock < layout.mBlocks.size() &&
                   layout.mLots[*lot].mBlock != block) {
            // A Block out of range is reported above. MeasureLayout counts the land for the
            // District of its Block, so the Lot has to be in that Block.
            Report(mistakes, Kind::LotNotInItsBlock, element, At(LayoutElement::Lot, *lot));
        }
    };
    for (std::size_t i = 0; i < layout.mOpenLand.size(); ++i) {
        const OpenLand& land = layout.mOpenLand[i];
        checkBlockAndLot(At(LayoutElement::OpenLand, i), land.mBlock, land.mLot);
    }
    for (std::size_t i = 0; i < layout.mWalls.size(); ++i) {
        const WallLine& wall = layout.mWalls[i];
        checkBlockAndLot(At(LayoutElement::WallLine, i), wall.mBlock, wall.mLot);
    }
    for (std::size_t i = 0; i < layout.mPassages.size(); ++i) {
        const Passage& passage = layout.mPassages[i];
        if (passage.mStreet >= layout.mStreets.size()) {
            Report(mistakes, Kind::IndexOutOfRange, At(LayoutElement::Passage, i),
                   At(LayoutElement::Street, passage.mStreet));
        }
        const bool river = passage.mLine == LineKind::River;
        if (river ? !layout.mRiver.has_value() : !layout.mRailway.has_value()) {
            Report(mistakes, Kind::IndexOutOfRange, At(LayoutElement::Passage, i),
                   At(river ? LayoutElement::River : LayoutElement::Railway, 0));
        }
    }
}

// The station's Lot, with its Amenity and its Block's, and its one building, a Main Building, whose
// outline has its front. The Lots' Blocks are checked by CheckIndices.
void CheckStation(const Layout& layout, Mistakes& mistakes) {
    if (!layout.mStation.has_value()) {
        return;
    }
    const Station& station = *layout.mStation;
    const ElementIndex self = At(LayoutElement::Station, 0);
    if (!IsWithinGridLimit(station.mMiddle)) {
        Report(mistakes, Kind::PointOutsideGridLimit, self);
    }
    if (station.mLot >= layout.mLots.size()) {
        Report(mistakes, Kind::IndexOutOfRange, self, At(LayoutElement::Lot, station.mLot));
        return;
    }
    const Lot& lot = layout.mLots[station.mLot];
    if (lot.mBlock >= layout.mBlocks.size()) {
        return;
    }
    const Block& block = layout.mBlocks[lot.mBlock];
    if (lot.mAmenity != AmenityKind::Station || block.mAmenity != AmenityKind::Station ||
        lot.mArea != block.mArea) {
        Report(mistakes, Kind::StationLotNotStation, self, At(LayoutElement::Lot, station.mLot));
    }
    std::size_t building = 0;
    std::size_t count = 0;
    for (std::size_t i = 0; i < layout.mFootprints.size(); ++i) {
        if (layout.mFootprints[i].mLot == station.mLot) {
            building = i;
            ++count;
        }
    }
    if (count != 1 || layout.mFootprints[building].mPart != BuildingPart::MainBuilding) {
        Report(mistakes, Kind::StationBuildingsNotOne, self, At(LayoutElement::Lot, station.mLot));
        return;
    }
    if (station.mFront >= layout.mFootprints[building].mOutline.size()) {
        Report(mistakes, Kind::StationFrontNotAnEdge, self, At(LayoutElement::Footprint, building));
    }
}

void CheckPartners(const Layout& layout, Mistakes& mistakes) {
    for (std::size_t i = 0; i < layout.mLots.size(); ++i) {
        const std::optional<std::uint32_t> partner = layout.mLots[i].mPartner;
        // CheckIndices reports a partner out of range.
        if (!partner.has_value() || *partner >= layout.mLots.size()) {
            continue;
        }
        if (*partner == i) {
            Report(mistakes, Kind::LotIsOwnPartner, At(LayoutElement::Lot, i));
        } else if (layout.mLots[*partner].mPartner != i) {
            Report(mistakes, Kind::PartnersNotMutual, At(LayoutElement::Lot, i),
                   At(LayoutElement::Lot, *partner));
        }
    }
}

// Whether a ring of at least three points is canonical by itself, and runs counter-clockwise when
// `outer`, clockwise when not.
bool IsCanonicalRing(const Ring& ring, bool outer) {
    const int sign = TwiceSignedArea(ring).Sign();
    if (outer ? sign <= 0 : sign >= 0) {
        return false;
    }
    Rings alone{ring};
    MakeCanonical(alone);
    return alone.size() == 1 && alone.front() == ring;
}

// Checks an area of one outer ring and any holes, or a Footprint's one ring, as `element`.
void CheckArea(std::span<const Ring> area, ElementIndex element, Mistakes& mistakes) {
    for (const Ring& ring : area) {
        if (!std::ranges::all_of(ring, [](const GridPoint& p) { return IsWithinGridLimit(p); })) {
            // The predicates below are exact only within the grid limit.
            Report(mistakes, Kind::PointOutsideGridLimit, element);
            return;
        }
    }
    bool simple = true;
    bool canonical = !area.empty() && std::ranges::is_sorted(area.subspan(1));
    for (std::size_t i = 0; i < area.size(); ++i) {
        // FindDefect takes three points or more, and only a simple ring has an orientation.
        if (area[i].size() >= 3 && FindDefect(area[i]).has_value()) {
            simple = false;
        } else if (area[i].size() < 3 || !IsCanonicalRing(area[i], i == 0)) {
            canonical = false;
        }
    }
    if (!simple) {
        Report(mistakes, Kind::RingNotSimple, element);
    }
    if (!canonical) {
        Report(mistakes, Kind::RingNotCanonical, element);
    }
}

void CheckAreas(const Layout& layout, Mistakes& mistakes) {
    for (std::size_t i = 0; i < layout.mDistricts.size(); ++i) {
        CheckArea(layout.mDistricts[i].mOutline, At(LayoutElement::District, i), mistakes);
    }
    for (std::size_t i = 0; i < layout.mBlocks.size(); ++i) {
        CheckArea(layout.mBlocks[i].mArea, At(LayoutElement::Block, i), mistakes);
    }
    for (std::size_t i = 0; i < layout.mLots.size(); ++i) {
        CheckArea(layout.mLots[i].mArea, At(LayoutElement::Lot, i), mistakes);
    }
    for (std::size_t i = 0; i < layout.mFootprints.size(); ++i) {
        CheckArea(std::span(&layout.mFootprints[i].mOutline, 1), At(LayoutElement::Footprint, i),
                  mistakes);
    }
    for (std::size_t i = 0; i < layout.mOpenLand.size(); ++i) {
        CheckArea(layout.mOpenLand[i].mArea, At(LayoutElement::OpenLand, i), mistakes);
    }
    for (std::size_t i = 0; i < layout.mWater.size(); ++i) {
        CheckArea(layout.mWater[i], At(LayoutElement::Water, i), mistakes);
    }
    for (std::size_t i = 0; i < layout.mCornerLand.size(); ++i) {
        CheckArea(layout.mCornerLand[i].mArea, At(LayoutElement::CornerLand, i), mistakes);
    }
    if (layout.mRiver.has_value()) {
        CheckArea(layout.mRiver->mWater, At(LayoutElement::River, 0), mistakes);
        CheckArea(layout.mRiver->mLand, At(LayoutElement::River, 0), mistakes);
    }
    if (layout.mRailway.has_value()) {
        CheckArea(layout.mRailway->mLand, At(LayoutElement::Railway, 0), mistakes);
    }
    for (std::size_t i = 0; i < layout.mPassages.size(); ++i) {
        CheckArea(layout.mPassages[i].mArea, At(LayoutElement::Passage, i), mistakes);
    }
}

void CheckWallLines(const Layout& layout, Mistakes& mistakes) {
    for (std::size_t i = 0; i < layout.mWalls.size(); ++i) {
        const Path& line = layout.mWalls[i].mLine;
        const ElementIndex element = At(LayoutElement::WallLine, i);
        if (!std::ranges::all_of(line, [](const GridPoint& p) { return IsWithinGridLimit(p); })) {
            Report(mistakes, Kind::PointOutsideGridLimit, element);
        }
        if (line.size() < 2) {
            Report(mistakes, Kind::WallLineTooShort, element);
        }
    }
}

void CheckTrees(const Layout& layout, Mistakes& mistakes) {
    const std::int64_t minGu = MetresToGu(kMinCrownRadiusM);
    const std::int64_t maxGu = MetresToGu(kMaxCrownRadiusM);
    for (std::size_t i = 0; i < layout.mTrees.size(); ++i) {
        const Tree& tree = layout.mTrees[i];
        if (!IsWithinGridLimit(tree.mPlace)) {
            Report(mistakes, Kind::PointOutsideGridLimit, At(LayoutElement::Tree, i));
        }
        if (tree.mCrownRadiusGu < minGu || tree.mCrownRadiusGu > maxGu) {
            Report(mistakes, Kind::CrownRadiusOutOfRange, At(LayoutElement::Tree, i));
        }
    }
}

void CheckCentre(const Layout& layout, Mistakes& mistakes) {
    if (!IsWithinGridLimit(layout.mCentre)) {
        Report(mistakes, Kind::PointOutsideGridLimit, At(LayoutElement::Centre, 0));
    }
}

void CheckFootpaths(const Layout& layout, Mistakes& mistakes) {
    for (std::size_t i = 0; i < layout.mFootpaths.size(); ++i) {
        const Footpath& footpath = layout.mFootpaths[i];
        const ElementIndex element = At(LayoutElement::Footpath, i);
        if (!std::ranges::all_of(footpath.mCentreLine,
                                 [](const GridPoint& p) { return IsWithinGridLimit(p); })) {
            Report(mistakes, Kind::PointOutsideGridLimit, element);
        }
        if (footpath.mCentreLine.size() < 2) {
            Report(mistakes, Kind::CentreLineTooShort, element);
        }
        if (std::ranges::adjacent_find(footpath.mCentreLine) != footpath.mCentreLine.end()) {
            Report(mistakes, Kind::CentreLineRepeatsPoint, element);
        }
        if (footpath.mHalfWidthGu <= 0) {
            Report(mistakes, Kind::HalfWidthNotPositive, element);
        }
    }
}

// Checks the centre line of the river or the railway, `element`, as a street's: every point lies
// within the grid limit less `marginGu`, how far its band reaches from it at a mitred corner.
void CheckCentreLineOfLine(const Path& centreLine, std::int64_t marginGu, ElementIndex element,
                           Mistakes& mistakes) {
    const std::int64_t limitGu = kGridLimitGu - marginGu;
    if (!std::ranges::all_of(centreLine, [&](const GridPoint& point) {
            return point.mEast >= -limitGu && point.mEast <= limitGu && point.mNorth >= -limitGu &&
                   point.mNorth <= limitGu;
        })) {
        Report(mistakes, Kind::PointOutsideGridLimit, element);
    }
    if (centreLine.size() < 2) {
        Report(mistakes, Kind::CentreLineTooShort, element);
    }
    if (std::ranges::adjacent_find(centreLine) != centreLine.end()) {
        Report(mistakes, Kind::CentreLineRepeatsPoint, element);
    }
}

void CheckLines(const Layout& layout, Mistakes& mistakes) {
    if (layout.mRiver.has_value()) {
        // No step widens the river's centre line: its water and land are rings of their own.
        CheckCentreLineOfLine(layout.mRiver->mCentreLine, 0, At(LayoutElement::River, 0), mistakes);
        if (layout.mRiver->mWaterWidthGu <= 0) {
            Report(mistakes, Kind::WaterWidthNotPositive, At(LayoutElement::River, 0));
        }
    }
    if (layout.mRailway.has_value()) {
        // VisibleRailway widens it by half its width, which follows from the Rank, and FindPassages
        // by half of kEmbankmentWidthM, the widest, and a mitred corner reaches twice as far.
        CheckCentreLineOfLine(layout.mRailway->mCentreLine, MetresToGu(kEmbankmentWidthM),
                              At(LayoutElement::Railway, 0), mistakes);
    }
}

// Whether a street and its land, which reaches at most twice its half width from its centre line
// at a mitred corner, and the reach around that land, all fit within the grid limit.
bool FitsGrid(const Street& street) {
    const std::int64_t marginGu =
        kStreetReachGu + 2 * std::max<std::int64_t>(street.mHalfWidthGu, 0);
    if (street.mHalfWidthGu > kGridLimitGu || marginGu > kGridLimitGu) {
        return false;
    }
    const std::int64_t limitGu = kGridLimitGu - marginGu;
    return std::ranges::all_of(street.mCentreLine, [&](const GridPoint& point) {
        return point.mEast >= -limitGu && point.mEast <= limitGu && point.mNorth >= -limitGu &&
               point.mNorth <= limitGu;
    });
}

void CheckStreets(const Layout& layout, Mistakes& mistakes) {
    for (std::size_t i = 0; i < layout.mStreets.size(); ++i) {
        const Street& street = layout.mStreets[i];
        const ElementIndex element = At(LayoutElement::Street, i);
        if (!FitsGrid(street)) {
            Report(mistakes, Kind::PointOutsideGridLimit, element);
        }
        if (street.mCentreLine.size() < 2) {
            Report(mistakes, Kind::CentreLineTooShort, element);
        }
        if (std::ranges::adjacent_find(street.mCentreLine) != street.mCentreLine.end()) {
            Report(mistakes, Kind::CentreLineRepeatsPoint, element);
        }
        if (street.mHalfWidthGu <= 0) {
            Report(mistakes, Kind::HalfWidthNotPositive, element);
        }
    }
}

void CheckFootprintData(const Layout& layout, Mistakes& mistakes) {
    for (std::size_t i = 0; i < layout.mFootprints.size(); ++i) {
        const Footprint& footprint = layout.mFootprints[i];
        if (footprint.mStoreys < 1) {
            Report(mistakes, Kind::TooFewStoreys, At(LayoutElement::Footprint, i));
        }
        if (footprint.mSharedWalls.size() != footprint.mOutline.size()) {
            Report(mistakes, Kind::SharedWallsNotOnePerEdge, At(LayoutElement::Footprint, i));
        }
        if (footprint.mFaces.size() != footprint.mOutline.size()) {
            Report(mistakes, Kind::FacesNotOnePerEdge, At(LayoutElement::Footprint, i));
        }
        if (footprint.mNeighbourEavesGu.size() != footprint.mOutline.size()) {
            Report(mistakes, Kind::NeighbourEavesNotOnePerEdge, At(LayoutElement::Footprint, i));
        }
        // CheckIndices reports a Main Building out of range.
        if (!footprint.mMainBuilding.has_value() ||
            *footprint.mMainBuilding >= layout.mFootprints.size()) {
            continue;
        }
        if (footprint.mPart == BuildingPart::MainBuilding) {
            Report(mistakes, Kind::MainBuildingBelongsToAnother, At(LayoutElement::Footprint, i));
        }
        if (layout.mFootprints[*footprint.mMainBuilding].mPart != BuildingPart::MainBuilding) {
            Report(mistakes, Kind::NotAMainBuilding, At(LayoutElement::Footprint, i),
                   At(LayoutElement::Footprint, *footprint.mMainBuilding));
        }
    }
}

// The geometry.

// Whether the areas `a` and `b`, each one outer ring and any holes or a Footprint's one ring,
// within the rectangles `boundsA` and `boundsB`, have a common area that keeps something after it
// has been shrunk by kRoundingGu from every side, or Clipper2 failed, so the check can't show they
// haven't.
bool OverlapBeyondRounding(std::span<const Ring> a, std::span<const Ring> b, const Bounds& boundsA,
                           const Bounds& boundsB) {
    // The common area lies within the common rectangle. Where that is at most twice kRoundingGu
    // across, shrinking leaves nothing of it, as for neighbours along a wall.
    const std::int64_t acrossEastGu =
        std::min(boundsA.mEast, boundsB.mEast) - std::max(boundsA.mWest, boundsB.mWest);
    const std::int64_t acrossNorthGu =
        std::min(boundsA.mNorth, boundsB.mNorth) - std::max(boundsA.mSouth, boundsB.mSouth);
    if (acrossEastGu <= 2 * kRoundingGu || acrossNorthGu <= 2 * kRoundingGu) {
        return false;
    }
    const std::optional<Rings> common = Boolean(BooleanOperation::Intersection, a, b);
    if (common.has_value() && common->empty()) {
        return false;
    }
    const std::optional<Rings> beyondRounding =
        common.has_value() ? OffsetRings(*common, -kRoundingGu, OffsetJoin::Mitre) : std::nullopt;
    return !beyondRounding.has_value() || !beyondRounding->empty();
}

// Reports each two of `areas`, each one outer ring and any holes or a Footprint's one ring, that
// overlap beyond rounding (OverlapBeyondRounding).
void ReportOverlaps(std::span<const std::span<const Ring>> areas, LayoutElement element, Kind kind,
                    Mistakes& mistakes) {
    std::vector<Bounds> bounds;
    bounds.reserve(areas.size());
    for (const std::span<const Ring> area : areas) {
        // The outer ring holds the holes.
        bounds.push_back(BoundsOf(area.front()));
    }
    for (const auto& [a, b] : TouchingPairs(bounds)) {
        if (OverlapBeyondRounding(areas[a], areas[b], bounds[a], bounds[b])) {
            Report(mistakes, kind, At(element, a), At(element, b));
        }
    }
}

void CheckOverlaps(const Layout& layout, Mistakes& mistakes) {
    std::vector<std::span<const Ring>> outlines;
    outlines.reserve(layout.mFootprints.size());
    for (const Footprint& footprint : layout.mFootprints) {
        outlines.emplace_back(&footprint.mOutline, 1);
    }
    ReportOverlaps(outlines, LayoutElement::Footprint, Kind::BuildingsOverlap, mistakes);
}

// Reports each two of `elements`, Lots or Blocks, whose areas overlap, as ReportOverlaps does.
template <typename Element>
void ReportAreaOverlaps(const std::vector<Element>& elements, LayoutElement element, Kind kind,
                        Mistakes& mistakes) {
    std::vector<std::span<const Ring>> areas;
    areas.reserve(elements.size());
    for (const Element& each : elements) {
        areas.emplace_back(each.mArea);
    }
    ReportOverlaps(areas, element, kind, mistakes);
}

void CheckLotOverlaps(const Layout& layout, Mistakes& mistakes) {
    ReportAreaOverlaps(layout.mLots, LayoutElement::Lot, Kind::LotsOverlap, mistakes);
}

void CheckBlockOverlaps(const Layout& layout, Mistakes& mistakes) {
    ReportAreaOverlaps(layout.mBlocks, LayoutElement::Block, Kind::BlocksOverlap, mistakes);
}

void CheckCornerLandOverlaps(const Layout& layout, Mistakes& mistakes) {
    if (layout.mCornerLand.empty()) {
        return;
    }
    std::vector<Bounds> blockBounds;
    blockBounds.reserve(layout.mBlocks.size());
    for (const Block& block : layout.mBlocks) {
        blockBounds.push_back(BoundsOf(block.mArea.front()));
    }
    for (std::size_t i = 0; i < layout.mCornerLand.size(); ++i) {
        const Rings& area = layout.mCornerLand[i].mArea;
        const Bounds bounds = BoundsOf(area.front());
        for (std::size_t b = 0; b < layout.mBlocks.size(); ++b) {
            if (Touch(bounds, blockBounds[b]) &&
                OverlapBeyondRounding(area, layout.mBlocks[b].mArea, bounds, blockBounds[b])) {
                Report(mistakes, Kind::CornerLandOverlapsBlock, At(LayoutElement::CornerLand, i),
                       At(LayoutElement::Block, b));
            }
        }
    }
}

// Whether the common area of `outline` and `area` is above kMaxBuildingOnLandSquareM, or Clipper2
// failed, so the check can't show it isn't.
bool CoversTooMuch(const Ring& outline, std::span<const Ring> area) {
    const std::optional<Rings> common =
        Boolean(BooleanOperation::Intersection, std::span(&outline, 1), area);
    return !common.has_value() ||
           TwiceSignedArea(*common) > SquareMetresToTwiceArea(kMaxBuildingOnLandSquareM);
}

void CheckBuildingsOnOthersLand(const Layout& layout, Mistakes& mistakes) {
    const std::optional<Rings> land = StreetLandOf(layout);
    std::optional<BoundedRings> streets;
    if (land.has_value()) {
        streets.emplace(*land);
    }
    std::vector<Bounds> districtBounds;
    districtBounds.reserve(layout.mDistricts.size());
    for (const District& district : layout.mDistricts) {
        districtBounds.push_back(BoundsOf(district.mOutline.front()));
    }
    for (std::size_t i = 0; i < layout.mFootprints.size(); ++i) {
        const Footprint& footprint = layout.mFootprints[i];
        const Bounds bounds = BoundsOf(footprint.mOutline);
        // Only the rings near the Footprint change its common area with the land.
        if (!streets.has_value() || CoversTooMuch(footprint.mOutline, streets->Near(bounds))) {
            Report(mistakes, Kind::BuildingOnStreet, At(LayoutElement::Footprint, i));
        }
        const std::uint32_t phase = layout.mDistricts[DistrictOf(layout, footprint)].mPhase;
        for (std::size_t d = 0; d < layout.mDistricts.size(); ++d) {
            const District& district = layout.mDistricts[d];
            if (district.mPhase < phase && Touch(bounds, districtBounds[d]) &&
                CoversTooMuch(footprint.mOutline, district.mOutline)) {
                Report(mistakes, Kind::BuildingOnOlderPhase, At(LayoutElement::Footprint, i),
                       At(LayoutElement::District, d));
            }
        }
    }
}

// Whether two Districts share an edge or a point, up to kRoundingGu, or Clipper2 failed, so the
// check can't show they don't. One of them is grown by a grid unit more than kRoundingGu, because
// areas that only touch have no common area.
bool DistrictsTouch(const District& a, const District& b) {
    const std::optional<Rings> grown = OffsetRings(a.mOutline, kRoundingGu + 1, OffsetJoin::Mitre);
    if (!grown.has_value()) {
        return true;
    }
    const std::optional<Rings> common = Boolean(BooleanOperation::Intersection, *grown, b.mOutline);
    return !common.has_value() || !common->empty();
}

// Each District of a Phase after the first has to be connected to one of an earlier Phase: it
// touches one, or touches a connected District of its own Phase. A chain runs only through its own
// Phase, because a District that only a later Phase connects lay apart when its Phase was made.
void CheckPhasesConnected(const Layout& layout, Mistakes& mistakes) {
    std::vector<Bounds> bounds;
    bounds.reserve(layout.mDistricts.size());
    for (const District& district : layout.mDistricts) {
        bounds.push_back(Grown(BoundsOf(district.mOutline.front()), kRoundingGu + 1));
    }
    const auto touch = [&](std::size_t a, std::size_t b) {
        return Touch(bounds[a], bounds[b]) &&
               DistrictsTouch(layout.mDistricts[a], layout.mDistricts[b]);
    };
    for (std::size_t phase = 0; phase < layout.mPhases.size(); ++phase) {
        std::vector<std::size_t> ofPhase;
        for (std::size_t d = 0; d < layout.mDistricts.size(); ++d) {
            if (layout.mDistricts[d].mPhase == phase) {
                ofPhase.push_back(d);
            }
        }
        if (ofPhase.empty()) {
            Report(mistakes, Kind::PhaseWithoutDistrict, At(LayoutElement::Phase, phase));
            continue;
        }
        if (phase == 0) {
            continue;
        }
        // Positions in ofPhase: whether each is connected, and those found so, in that order.
        std::vector<bool> connected(ofPhase.size(), false);
        std::vector<std::size_t> found;
        for (std::size_t i = 0; i < ofPhase.size(); ++i) {
            for (std::size_t older = 0; older < layout.mDistricts.size() && !connected[i];
                 ++older) {
                connected[i] = layout.mDistricts[older].mPhase < phase && touch(ofPhase[i], older);
            }
            if (connected[i]) {
                found.push_back(i);
            }
        }
        // `found` grows while it is walked, so a chain may run in any order of the list.
        for (std::size_t next = 0; next < found.size(); ++next) {
            const std::size_t from = ofPhase[found[next]];
            for (std::size_t i = 0; i < ofPhase.size(); ++i) {
                if (!connected[i] && touch(from, ofPhase[i])) {
                    connected[i] = true;
                    found.push_back(i);
                }
            }
        }
        for (std::size_t i = 0; i < ofPhase.size(); ++i) {
            if (!connected[i]) {
                Report(mistakes, Kind::DistrictApart, At(LayoutElement::District, ofPhase[i]));
            }
        }
    }
}

} // namespace

bool IsBlockTooLarge(std::span<const Ring> area) {
    // The holes run clockwise, so they count against the outer ring.
    return TwiceSignedArea(area) > SquareMetresToTwiceArea(kMaxBlockSquareM);
}

namespace {

// The land of the river and the railway, each with its element, when the Layout has them.
std::vector<std::pair<ElementIndex, const Rings*>> LandOfLines(const Layout& layout) {
    std::vector<std::pair<ElementIndex, const Rings*>> lines;
    if (layout.mRiver.has_value()) {
        lines.emplace_back(At(LayoutElement::River, 0), &layout.mRiver->mLand);
    }
    if (layout.mRailway.has_value()) {
        lines.emplace_back(At(LayoutElement::Railway, 0), &layout.mRailway->mLand);
    }
    return lines;
}

void CheckBuildingsOnLines(const Layout& layout, Mistakes& mistakes) {
    for (const auto& [line, land] : LandOfLines(layout)) {
        const Bounds landBounds = BoundsOf(land->front());
        for (std::size_t i = 0; i < layout.mFootprints.size(); ++i) {
            const Ring& outline = layout.mFootprints[i].mOutline;
            const Bounds bounds = BoundsOf(outline);
            if (Touch(bounds, landBounds) &&
                OverlapBeyondRounding(std::span(&outline, 1), *land, bounds, landBounds)) {
                Report(mistakes, Kind::BuildingOnRiverOrRailway, At(LayoutElement::Footprint, i),
                       line);
            }
        }
    }
}

void CheckBlocksOnLines(const Layout& layout, Mistakes& mistakes) {
    for (const auto& [line, land] : LandOfLines(layout)) {
        const Bounds landBounds = BoundsOf(land->front());
        for (std::size_t i = 0; i < layout.mBlocks.size(); ++i) {
            const Rings& area = layout.mBlocks[i].mArea;
            if (!Touch(BoundsOf(area.front()), landBounds)) {
                continue;
            }
            // Compared exactly, as twice square grid units (ADR 0001).
            const std::optional<Rings> common =
                Boolean(BooleanOperation::Intersection, area, *land);
            if (!common.has_value() ||
                TwiceSignedArea(*common) > SquareMetresToTwiceArea(kMaxBlockOnLinesSquareM)) {
                Report(mistakes, Kind::BlockOnRiverOrRailway, At(LayoutElement::Block, i), line);
            }
        }
    }
}

void CheckBlockSizes(const Layout& layout, Mistakes& mistakes) {
    for (std::size_t i = 0; i < layout.mBlocks.size(); ++i) {
        if (IsBlockTooLarge(layout.mBlocks[i].mArea)) {
            Report(mistakes, Kind::BlockTooLarge, At(LayoutElement::Block, i));
        }
    }
}

void CheckFootprintsInLots(const Layout& layout, Mistakes& mistakes) {
    for (std::size_t i = 0; i < layout.mFootprints.size(); ++i) {
        const Footprint& footprint = layout.mFootprints[i];
        // As for buildings that overlap: what lies outside the Lot counts only when something of it
        // is left once rounding is taken off every side.
        const std::optional<Rings> outside =
            Boolean(BooleanOperation::Difference, std::span(&footprint.mOutline, 1),
                    layout.mLots[footprint.mLot].mArea);
        if (outside.has_value() && outside->empty()) {
            continue;
        }
        const std::optional<Rings> beyondRounding =
            outside.has_value() ? OffsetRings(*outside, -kRoundingGu, OffsetJoin::Mitre)
                                : std::nullopt;
        if (!beyondRounding.has_value() || !beyondRounding->empty()) {
            Report(mistakes, Kind::FootprintOutsideLot, At(LayoutElement::Footprint, i),
                   At(LayoutElement::Lot, footprint.mLot));
        }
    }
}

// The length of the rings' edges, in grid units. Rounded, but the same on every system: sqrt is
// exact to the last bit, and the edges are summed in the rings' canonical order.
double PerimeterGu(std::span<const Ring> rings) {
    double lengthGu = 0.0;
    for (const Ring& ring : rings) {
        for (std::size_t i = 0; i < ring.size(); ++i) {
            const GridPoint& from = ring[i];
            const GridPoint& to = ring[(i + 1) % ring.size()];
            const auto eastGu = static_cast<double>(to.mEast - from.mEast);
            const auto northGu = static_cast<double>(to.mNorth - from.mNorth);
            lengthGu += std::sqrt((eastGu * eastGu) + (northGu * northGu));
        }
    }
    return lengthGu;
}

void CheckLotsReachStreets(const Layout& layout, Mistakes& mistakes) {
    const std::optional<Rings> land = StreetLandOf(layout);
    std::optional<Rings> grown =
        land.has_value() ? OffsetRings(*land, kStreetReachGu, OffsetJoin::Mitre) : std::nullopt;
    std::optional<BoundedRings> reach;
    if (grown.has_value()) {
        reach.emplace(std::move(*grown));
    }
    const double minFrontGu = static_cast<double>(MetresToGu(kMinStreetFrontM));
    for (std::size_t i = 0; i < layout.mLots.size(); ++i) {
        const Lot& lot = layout.mLots[i];
        // The Lot of an Amenity that takes the whole Block of an Amenity, such as a churchyard on
        // the green, is reached across the open land around it. One that takes a part, such as a
        // town hall on its market square, was cut at a street and has to reach it.
        if (lot.mAmenity.has_value() && lot.mBlock < layout.mBlocks.size() &&
            layout.mBlocks[lot.mBlock].mAmenity.has_value() &&
            lot.mArea == layout.mBlocks[lot.mBlock].mArea) {
            continue;
        }
        const Rings& area = lot.mArea;
        std::optional<Rings> band;
        if (reach.has_value()) {
            // The rings away from the Lot don't change the land on it. The giant ring around a
            // whole network stays, but the holes of the other Blocks go.
            band =
                Boolean(BooleanOperation::Intersection, area, reach->Near(BoundsOf(area.front())));
        }
        // A band of width w along a front of length l has a perimeter of 2 * (l + w), and w is at
        // most kStreetReachGu.
        if (!band.has_value() || PerimeterGu(*band) / 2.0 < minFrontGu) {
            Report(mistakes, Kind::LotAwayFromStreets, At(LayoutElement::Lot, i));
        }
    }
}

// The lowest street in `street`'s network so far, shortening the way there.
std::size_t Root(std::vector<std::size_t>& parent, std::size_t street) {
    while (parent[street] != street) {
        parent[street] = parent[parent[street]];
        street = parent[street];
    }
    return street;
}

void CheckNetwork(const Layout& layout, Mistakes& mistakes) {
    const std::vector<Street>& streets = layout.mStreets;
    // Each point of each centre line, with its street, sorted by point so that the streets that
    // share one lie together. Ties go by street, a total order (ADR 0001).
    struct StreetPoint {
        GridPoint mPoint = {};
        std::size_t mStreet = 0;
        auto operator<=>(const StreetPoint&) const = default;
    };
    std::vector<StreetPoint> points;
    for (std::size_t street = 0; street < streets.size(); ++street) {
        for (const GridPoint& point : streets[street].mCentreLine) {
            points.push_back({.mPoint = point, .mStreet = street});
        }
    }
    std::ranges::sort(points);
    std::vector<std::size_t> parent(streets.size());
    std::iota(parent.begin(), parent.end(), std::size_t{0});
    for (std::size_t i = 1; i < points.size(); ++i) {
        if (points[i].mPoint == points[i - 1].mPoint) {
            const std::size_t a = Root(parent, points[i].mStreet);
            const std::size_t b = Root(parent, points[i - 1].mStreet);
            parent[std::max(a, b)] = std::min(a, b);
        }
    }
    for (std::size_t street = 1; street < streets.size(); ++street) {
        if (Root(parent, street) == street) {
            Report(mistakes, Kind::StreetsNotConnected, At(LayoutElement::Street, 0),
                   At(LayoutElement::Street, street));
        }
    }

    // Every segment, with its street, to find centre lines that meet without a shared point.
    struct Segment {
        std::size_t mStreet = 0;
        GridPoint mFrom = {};
        GridPoint mTo = {};
    };
    std::vector<Segment> segments;
    std::vector<Bounds> bounds;
    for (std::size_t street = 0; street < streets.size(); ++street) {
        const Path& line = streets[street].mCentreLine;
        for (std::size_t i = 1; i < line.size(); ++i) {
            segments.push_back({.mStreet = street, .mFrom = line[i - 1], .mTo = line[i]});
            bounds.push_back(BoundsOf(std::span(line).subspan(i - 1, 2)));
        }
    }
    for (const auto& [a, b] : TouchingPairs(bounds)) {
        const Segment& first = segments[a];
        const Segment& second = segments[b];
        if (first.mStreet == second.mStreet) {
            continue;
        }
        const SegmentIntersection meet =
            IntersectSegments(first.mFrom, first.mTo, second.mFrom, second.mTo);
        const auto isEnd = [&](const Segment& segment) {
            return meet.mPoint == segment.mFrom || meet.mPoint == segment.mTo;
        };
        const bool atSharedPoint =
            meet.mContact == SegmentContact::Touching && isEnd(first) && isEnd(second);
        if (meet.mContact != SegmentContact::None && !atSharedPoint) {
            Report(mistakes, Kind::StreetsMeetWithoutSharedPoint,
                   At(LayoutElement::Street, std::min(first.mStreet, second.mStreet)),
                   At(LayoutElement::Street, std::max(first.mStreet, second.mStreet)));
        }
    }
}

using Check = void (*)(const Layout&, Mistakes&);

// The checks of the data, which the geometry functions need sound.
constexpr std::array<Check, 11> kDataChecks{&CheckIndices,       &CheckAreas,     &CheckStreets,
                                            &CheckFootprintData, &CheckPartners,  &CheckWallLines,
                                            &CheckTrees,         &CheckFootpaths, &CheckCentre,
                                            &CheckLines,         &CheckStation};

// The checks of the geometry. A new one goes here.
constexpr std::array<Check, 12> kGeometryChecks{
    &CheckOverlaps,           &CheckLotsReachStreets,      &CheckNetwork,
    &CheckFootprintsInLots,   &CheckBuildingsOnOthersLand, &CheckLotOverlaps,
    &CheckBlockOverlaps,      &CheckPhasesConnected,       &CheckBlockSizes,
    &CheckCornerLandOverlaps, &CheckBuildingsOnLines,      &CheckBlocksOnLines};

Mistakes Run(std::span<const Check> checks, const Layout& layout) {
    Mistakes mistakes;
    for (const Check check : checks) {
        check(layout, mistakes);
    }
    std::ranges::sort(mistakes);
    const auto [repeated, end] = std::ranges::unique(mistakes);
    mistakes.erase(repeated, end);
    return mistakes;
}

std::string Name(const ElementIndex& element) {
    const char* kind = "";
    switch (element.mElement) {
    case LayoutElement::District:
        kind = "District";
        break;
    case LayoutElement::Street:
        kind = "street";
        break;
    case LayoutElement::Block:
        kind = "Block";
        break;
    case LayoutElement::Lot:
        kind = "Lot";
        break;
    case LayoutElement::Footprint:
        kind = "Footprint";
        break;
    case LayoutElement::OpenLand:
        kind = "open land";
        break;
    case LayoutElement::WallLine:
        kind = "wall line";
        break;
    case LayoutElement::Phase:
        kind = "Phase";
        break;
    case LayoutElement::Tree:
        kind = "tree";
        break;
    case LayoutElement::Footpath:
        kind = "footpath";
        break;
    case LayoutElement::Water:
        kind = "water";
        break;
    case LayoutElement::Centre:
        // There is only one, so it has no number.
        return "the Centre";
    case LayoutElement::CornerLand:
        kind = "Corner land";
        break;
    // There is only one of each, so it has no number.
    case LayoutElement::River:
        return "the river";
    case LayoutElement::Railway:
        return "the railway";
    case LayoutElement::Passage:
        kind = "Passage";
        break;
    case LayoutElement::Station:
        return "the station";
    }
    return std::format("{} {}", kind, element.mIndex);
}

} // namespace

std::vector<LayoutMistake> CheckLayout(const Layout& layout) noexcept {
    Mistakes mistakes = Run(kDataChecks, layout);
    if (!mistakes.empty()) {
        return mistakes;
    }
    return Run(kGeometryChecks, layout);
}

std::vector<LayoutMistake> CheckOlderPhasesKept(const Layout& before, const Layout& after) {
    Mistakes mistakes;
    const auto compare = [&mistakes](LayoutElement element, const auto& older, const auto& newer) {
        for (std::size_t i = 0; i < older.size(); ++i) {
            if (i >= newer.size()) {
                Report(mistakes, Kind::ElementMissing, At(element, i));
            } else if (!(older[i] == newer[i])) {
                Report(mistakes, Kind::ElementChanged, At(element, i));
            }
        }
    };
    compare(LayoutElement::District, before.mDistricts, after.mDistricts);
    compare(LayoutElement::Street, before.mStreets, after.mStreets);
    compare(LayoutElement::Block, before.mBlocks, after.mBlocks);
    compare(LayoutElement::Lot, before.mLots, after.mLots);
    compare(LayoutElement::Footprint, before.mFootprints, after.mFootprints);
    compare(LayoutElement::OpenLand, before.mOpenLand, after.mOpenLand);
    compare(LayoutElement::WallLine, before.mWalls, after.mWalls);
    compare(LayoutElement::Phase, before.mPhases, after.mPhases);
    compare(LayoutElement::Tree, before.mTrees, after.mTrees);
    compare(LayoutElement::Footpath, before.mFootpaths, after.mFootpaths);
    compare(LayoutElement::Water, before.mWater, after.mWater);
    compare(LayoutElement::CornerLand, before.mCornerLand, after.mCornerLand);
    compare(LayoutElement::Passage, before.mPassages, after.mPassages);
    if (before.mCentre != after.mCentre) {
        Report(mistakes, Kind::ElementChanged, At(LayoutElement::Centre, 0));
    }
    // A river or a railway that is there stays as it is, and so does how it looks in a Borough.
    const bool boroughChanged = before.mLinesInBorough != after.mLinesInBorough;
    const auto compareLine = [&](LayoutElement element, const auto& older, const auto& newer) {
        if (!older.has_value()) {
            return;
        }
        if (!newer.has_value()) {
            Report(mistakes, Kind::ElementMissing, At(element, 0));
        } else if (!(*older == *newer) || boroughChanged) {
            Report(mistakes, Kind::ElementChanged, At(element, 0));
        }
    };
    compareLine(LayoutElement::River, before.mRiver, after.mRiver);
    compareLine(LayoutElement::Railway, before.mRailway, after.mRailway);
    if (!before.mRiver.has_value() && after.mRiver.has_value()) {
        Report(mistakes, Kind::RiverAdded, At(LayoutElement::River, 0));
    }
    // A later Phase may add a station, but one that is there stays as it is.
    if (before.mStation.has_value()) {
        if (!after.mStation.has_value()) {
            Report(mistakes, Kind::ElementMissing, At(LayoutElement::Station, 0));
        } else if (*before.mStation != *after.mStation) {
            Report(mistakes, Kind::ElementChanged, At(LayoutElement::Station, 0));
        }
    }
    std::ranges::sort(mistakes);
    return mistakes;
}

std::vector<LayoutMistake> CheckStoreys(const Layout& layout, const StoreysTable& table) noexcept {
    Mistakes mistakes = Run(kDataChecks, layout);
    if (!mistakes.empty()) {
        return mistakes;
    }
    // The range of each District, when the table has one.
    std::vector<std::optional<StoreysRange>> ranges(layout.mDistricts.size());
    for (std::size_t d = 0; d < layout.mDistricts.size(); ++d) {
        const District& district = layout.mDistricts[d];
        const auto row = table.find(district.mDistrictKind);
        if (row == table.end()) {
            Report(mistakes, Kind::DistrictKindNotInTable, At(LayoutElement::District, d));
            continue;
        }
        const auto column = row->second.find(layout.mPhases[district.mPhase].mRank);
        if (column == row->second.end()) {
            Report(mistakes, Kind::RankNotInTable, At(LayoutElement::District, d),
                   At(LayoutElement::Phase, district.mPhase));
            continue;
        }
        ranges[d] = column->second;
    }
    for (std::size_t i = 0; i < layout.mFootprints.size(); ++i) {
        const Footprint& footprint = layout.mFootprints[i];
        const Lot& lot = layout.mLots[footprint.mLot];
        if (footprint.mPart != BuildingPart::MainBuilding || lot.mAmenity.has_value()) {
            continue;
        }
        const std::uint32_t district = DistrictOf(layout, footprint);
        const std::optional<StoreysRange>& range = ranges[district];
        if (range.has_value() &&
            (footprint.mStoreys < range->mLowest || footprint.mStoreys > range->mHighest)) {
            Report(mistakes, Kind::StoreysOutsideTable, At(LayoutElement::Footprint, i),
                   At(LayoutElement::District, district));
        }
    }
    std::ranges::sort(mistakes);
    return mistakes;
}

std::string Describe(const LayoutMistake& mistake) {
    const std::string first = Name(mistake.mFirst);
    const std::string second = mistake.mSecond.has_value() ? Name(*mistake.mSecond) : "";
    switch (mistake.mKind) {
    case Kind::IndexOutOfRange:
        return std::format("{} names {}, which isn't in the Layout", first, second);
    case Kind::PointOutsideGridLimit:
        // For a street it can be the land around a point that lies beyond the limit.
        return std::format("{} reaches beyond the grid limit", first);
    case Kind::RingNotSimple:
        return std::format("{} has a ring that isn't simple", first);
    case Kind::RingNotCanonical:
        return std::format("{} has rings that aren't canonical", first);
    case Kind::CentreLineTooShort:
        return std::format("{} has a centre line of fewer than two points", first);
    case Kind::CentreLineRepeatsPoint:
        return std::format("{} has a point twice in a row on its centre line", first);
    case Kind::WaterWidthNotPositive:
        return std::format("{} has water of a width of 0 or less", first);
    case Kind::HalfWidthNotPositive:
        return std::format("{} has a half width of 0 or less", first);
    case Kind::TooFewStoreys:
        return std::format("{} has fewer than one storey", first);
    case Kind::SharedWallsNotOnePerEdge:
        return std::format("{} hasn't one shared-wall entry for each edge", first);
    case Kind::LotIsOwnPartner:
        return std::format("{} is its own partner", first);
    case Kind::PartnersNotMutual:
        return std::format("{} names {} as its partner, which doesn't name it back", first, second);
    case Kind::MainBuildingBelongsToAnother:
        return std::format("{} is a Main Building but names a Main Building it belongs to", first);
    case Kind::NotAMainBuilding:
        return std::format("{} names {} as its Main Building, which isn't one", first, second);
    case Kind::FacesNotOnePerEdge:
        return std::format("{} hasn't one wall face for each edge", first);
    case Kind::NeighbourEavesNotOnePerEdge:
        return std::format("{} hasn't one neighbour's eaves entry for each edge", first);
    case Kind::WallLineTooShort:
        return std::format("{} has fewer than two points", first);
    case Kind::LotNotInItsBlock:
        return std::format("{} names {}, which isn't in its Block", first, second);
    case Kind::CrownRadiusOutOfRange:
        return std::format("{} has a crown radius outside {} to {} m", first, kMinCrownRadiusM,
                           kMaxCrownRadiusM);
    case Kind::EraNotThatOfPhase:
        return std::format("{} has another Era than {}, which made it", first, second);
    case Kind::StationLotNotStation:
        return std::format("{} names {}, which isn't a station's Lot that takes its whole Block",
                           first, second);
    case Kind::StationBuildingsNotOne:
        return std::format("{} names {}, which hasn't exactly one building, a Main Building", first,
                           second);
    case Kind::StationFrontNotAnEdge:
        return std::format("{} names a front that isn't an edge of {}", first, second);
    case Kind::BuildingsOverlap:
        return std::format("{} and {} overlap", first, second);
    case Kind::LotAwayFromStreets:
        return std::format("{} doesn't reach a street", first);
    case Kind::StreetsNotConnected:
        return std::format("{} has no connection to {}", second, first);
    case Kind::StreetsMeetWithoutSharedPoint:
        return std::format("{} and {} meet without a shared point", first, second);
    case Kind::FootprintOutsideLot:
        return std::format("{} reaches outside {}", first, second);
    case Kind::BuildingOnStreet:
        return std::format("{} covers more than {} m² of the land of the streets", first,
                           kMaxBuildingOnLandSquareM);
    case Kind::BuildingOnOlderPhase:
        return std::format("{} covers more than {} m² of {}, which is older", first,
                           kMaxBuildingOnLandSquareM, second);
    case Kind::LotsOverlap:
    case Kind::BlocksOverlap:
        return std::format("{} and {} overlap", first, second);
    case Kind::PhaseWithoutDistrict:
        return std::format("{} has no District", first);
    case Kind::DistrictApart:
        return std::format("{} isn't connected to the Districts of the earlier Phases", first);
    case Kind::BlockTooLarge:
        return std::format("{} is larger than {} m²", first, kMaxBlockSquareM);
    case Kind::CornerLandOverlapsBlock:
        return std::format("{} and {} overlap", first, second);
    case Kind::BuildingOnRiverOrRailway:
        return std::format("{} stands on the land of {}", first, second);
    case Kind::BlockOnRiverOrRailway:
        return std::format("{} reaches into the land of {} by more than {} m²", first, second,
                           kMaxBlockOnLinesSquareM);
    case Kind::ElementChanged:
        return std::format("{} has changed", first);
    case Kind::ElementMissing:
        return std::format("{} is missing", first);
    case Kind::RiverAdded:
        return std::format("{} was added by a later Phase", first);
    case Kind::DistrictKindNotInTable:
        return std::format("{} has a District Kind that the table lacks", first);
    case Kind::RankNotInTable:
        return std::format("{} has a District Kind whose row in the table lacks the Rank of {}",
                           first, second);
    case Kind::StoreysOutsideTable:
        return std::format("{} has storeys outside the table's range for {}", first, second);
    }
    return std::format("{}: unknown mistake", first);
}

} // namespace CityGrammar::Detail
