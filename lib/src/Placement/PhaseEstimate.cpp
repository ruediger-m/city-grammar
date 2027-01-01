#include "Placement/PhaseEstimate.hpp"

#include "Basics/Logging.hpp"
#include "Blocks/Blocks.hpp"
#include "Geometry/Grid.hpp"
#include "Geometry/Polygon.hpp"
#include "Layout/Layout.hpp"
#include "Layout/StreetLand.hpp"
#include "Lots/Lots.hpp"
#include "Placement/LotAmenities.hpp"
#include "Placement/PhaseAmenities.hpp"
#include "Rules/Facts.hpp"
#include "Rules/RuleFile.hpp"

#include <CityGrammar/Executor.hpp>
#include <CityGrammar/Log.hpp>
#include <CityGrammar/SettlementSettings.hpp>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>

namespace CityGrammar::Detail {

namespace {

// The Amenities that have a Main Building of their own.
constexpr std::array<AmenityKind, 6> kWithMainBuilding = {
    AmenityKind::Church, AmenityKind::School,     AmenityKind::TownHall,
    AmenityKind::Court,  AmenityKind::MarketHall, AmenityKind::Kindergarten};

// The District Kind of District `district`, if it says how many Main Buildings fit; else none.
const DistrictKind* KindOf(const District& district, std::span<const RuleFile> files) {
    const auto file = std::ranges::find(files, district.mEra, &RuleFile::mEra);
    if (file == files.end()) {
        return nullptr;
    }
    const DistrictKind* kind = DistrictKindNamed(*file, district.mDistrictKind);
    if (kind == nullptr || !kind->mMainBuildingsFit.has_value()) {
        return nullptr;
    }
    return kind;
}

// The street front of `ring` on the land `reach`, in metres, without its short sides: the edges
// that IsShortSide finds against its longest edge (LongestEdge). A ring of fewer than four edges
// has none.
double LongSidesFrontM(const Ring& ring, std::span<const Ring> reach) {
    const std::size_t count = ring.size();
    const auto direction = [&](std::size_t i) {
        const GridPoint& from = ring[i];
        const GridPoint& to = ring[(i + 1) % count];
        return GridPoint{.mEast = to.mEast - from.mEast, .mNorth = to.mNorth - from.mNorth};
    };
    const bool shortSides = count >= 4;
    const GridPoint longest = shortSides ? direction(LongestEdge(ring)) : GridPoint{};
    double frontM = 0.0;
    for (std::size_t i = 0; i < count; ++i) {
        const GridPoint& from = ring[i];
        const GridPoint& to = ring[(i + 1) % count];
        if (!(shortSides && IsShortSide(longest, direction(i))) && MiddleOnLand(reach, from, to)) {
            frontM += DistanceM(from, to);
        }
    }
    return frontM;
}

} // namespace

double EstimatePhaseMainBuildings(Layout& layout, std::uint32_t phase,
                                  std::span<const RuleFile> files,
                                  const SettlementSettings& settings, Executor* /*executor*/,
                                  LogSink* logSink) {
    for (std::size_t district = 0; district < layout.mDistricts.size(); ++district) {
        if (layout.mDistricts[district].mPhase == phase) {
            AddBlocks(layout, static_cast<std::uint32_t>(district), logSink);
        }
    }
    AddPhaseAmenities(layout, phase, files, settings, logSink);
    const std::optional<Rings> reach = StreetReach(layout);
    if (!reach.has_value()) {
        Log(logSink, LogLevel::Error, LogSource::Settlement,
            "The land of the streets could not be worked out, so the estimate of Phase {} counts "
            "no street front.",
            phase + 1);
    }
    double mainBuildings = 0.0;
    for (const Block& block : layout.mBlocks) {
        const District& district = layout.mDistricts[block.mDistrict];
        if (district.mPhase != phase) {
            continue;
        }
        if (block.mAmenity.has_value()) {
            if (!block.mPartOf.has_value() &&
                std::ranges::find(kWithMainBuilding, *block.mAmenity) != kWithMainBuilding.end()) {
                mainBuildings += 1.0;
            }
            continue;
        }
        const double squareM = TwiceAreaToSquareMetres(TwiceSignedArea(block.mArea));
        const DistrictKind* kind = KindOf(district, files);
        if (squareM < kLeastEstimatedBlockSquareM || kind == nullptr ||
            !kind->mMainBuildingsFit.has_value()) {
            continue;
        }
        const MainBuildingsFit& fit = *kind->mMainBuildingsFit;
        if (fit.mPer == MainBuildingsPer::HectareOfBlocks) {
            mainBuildings += squareM * fit.mCount.mValue / 10000.0;
        } else if (reach.has_value() && !block.mArea.empty()) {
            const double frontM =
                ShortSidesGetNoLots(*kind)
                    ? LongSidesFrontM(block.mArea.front(), *reach)
                    : StreetFrontM(std::span<const Ring>(block.mArea.data(), 1), *reach);
            mainBuildings += frontM * fit.mCount.mValue / 100.0;
        }
    }
    // The Amenities that take Lots take the Lots of houses counted above: a rain basin or a
    // playground one, a kindergarten three for its one building.
    for (const DueLotAmenity& amenity : DueLotAmenities(layout, phase, files, settings)) {
        const double lots = amenity.mKind == AmenityKind::Kindergarten
                                ? static_cast<double>(kKindergartenLots) - 1.0
                                : 1.0;
        mainBuildings -= lots * static_cast<double>(amenity.mCount);
    }
    return std::max(mainBuildings, 0.0);
}

} // namespace CityGrammar::Detail
