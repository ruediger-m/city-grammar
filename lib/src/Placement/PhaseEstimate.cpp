#include "Placement/PhaseEstimate.hpp"

#include "Basics/Logging.hpp"
#include "Blocks/BlockCorners.hpp"
#include "Blocks/Blocks.hpp"
#include "Geometry/Grid.hpp"
#include "Geometry/Polygon.hpp"
#include "Growth/PhaseFacts.hpp"
#include "Growth/Phases.hpp"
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
#include <vector>

namespace CityGrammar::Detail {

namespace {

// The Amenities that have a Main Building of their own.
constexpr std::array<AmenityKind, 6> kWithMainBuilding = {
    AmenityKind::Church, AmenityKind::School,     AmenityKind::TownHall,
    AmenityKind::Court,  AmenityKind::MarketHall, AmenityKind::Kindergarten};

// The District Kind of District `district`, if the Rule File of its Era has it; else none.
const DistrictKind* KindNamedIn(const District& district, std::span<const RuleFile> files) {
    const auto file = std::ranges::find(files, district.mEra, &RuleFile::mEra);
    return file == files.end() ? nullptr : DistrictKindNamed(*file, district.mDistrictKind);
}

// The District Kind of District `district`, if it says how many Main Buildings fit; else none.
const DistrictKind* KindOf(const District& district, std::span<const RuleFile> files) {
    const DistrictKind* kind = KindNamedIn(district, files);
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

// Cuts the corners of the Blocks and then the Lots of the Districts of Phase `phase` of `layout`
// whose District Kind cuts its Lots by draws (CutByDraws), as the Blocks and Lots steps do, and
// returns the indices of those Districts in order, with `executor` for AddLots. A District whose
// Lots can't be cut is left out. So the outline of such a Phase depends on its Lots (ADR 0010).
std::vector<std::uint32_t> CutLotsByDraws(Layout& layout, std::uint32_t phase,
                                          std::span<const RuleFile> files,
                                          const SettlementSettings& settings, Executor* executor,
                                          LogSink* logSink) {
    std::vector<std::uint32_t> districts;
    for (std::size_t d = 0; d < layout.mDistricts.size(); ++d) {
        const District& district = layout.mDistricts[d];
        const DistrictKind* kind = KindNamedIn(district, files);
        if (district.mPhase == phase && kind != nullptr && CutByDraws(*kind)) {
            districts.push_back(static_cast<std::uint32_t>(d));
        }
    }
    if (districts.empty()) {
        return districts;
    }
    const Result<std::vector<ResolvedPhase>> phases = ResolvePhases(settings, files);
    if (!phases.has_value() || phase >= phases.value().size()) {
        return {};
    }
    const ResolvedPhase& resolved = phases.value()[phase];
    const RuleFile& file = files[resolved.mRuleFile];
    std::vector<std::uint32_t> cut;
    for (const std::uint32_t district : districts) {
        CutBlockCorners(layout, district, settings.mSeed, logSink);
        if (AddLots(layout, district, file, settings.mSeed, PhaseFactsOf(resolved), executor,
                    logSink)
                .has_value()) {
            cut.push_back(district);
        }
    }
    return cut;
}

} // namespace

double EstimatePhaseMainBuildings(Layout& layout, std::uint32_t phase,
                                  std::span<const RuleFile> files,
                                  const SettlementSettings& settings, Executor* executor,
                                  LogSink* logSink) {
    for (std::size_t district = 0; district < layout.mDistricts.size(); ++district) {
        if (layout.mDistricts[district].mPhase == phase) {
            AddBlocks(layout, static_cast<std::uint32_t>(district), logSink);
        }
    }
    AddPhaseAmenities(layout, phase, files, settings, logSink);
    const std::vector<std::uint32_t> byDraws =
        CutLotsByDraws(layout, phase, files, settings, executor, logSink);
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
        if (std::ranges::binary_search(byDraws, block.mDistrict)) {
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
    for (const Lot& lot : layout.mLots) {
        if (std::ranges::binary_search(byDraws, layout.mBlocks[lot.mBlock].mDistrict)) {
            mainBuildings += 1.0;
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
