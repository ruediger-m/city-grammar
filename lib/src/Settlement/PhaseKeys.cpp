#include "Settlement/PhaseKeys.hpp"

#include "Basics/Assert.hpp"
#include "Basics/WordHash.hpp"
#include "Geometry/Grid.hpp"
#include "Growth/Phases.hpp"
#include "Layout/Layout.hpp"
#include "Rules/PhaseRulesHash.hpp"
#include "Rules/RuleFile.hpp"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <vector>

namespace CityGrammar::Detail {

namespace {

void AddIndex(WordHash& hash, std::optional<std::uint32_t> index) {
    hash.AddFlag(index.has_value());
    hash.Add(static_cast<std::uint64_t>(index.value_or(0)));
}

void AddRing(WordHash& hash, const Ring& ring) {
    hash.Add(static_cast<std::uint64_t>(ring.size()));
    for (const GridPoint& point : ring) {
        hash.Add(static_cast<std::uint64_t>(point.mEast));
        hash.Add(static_cast<std::uint64_t>(point.mNorth));
    }
}

void AddRings(WordHash& hash, const Rings& rings) {
    hash.Add(static_cast<std::uint64_t>(rings.size()));
    for (const Ring& ring : rings) {
        AddRing(hash, ring);
    }
}

void AddLot(WordHash& hash, const Lot& lot) {
    // The choices kept for Placement are read only by Placement of the Lot's own District.
    const auto& [block, area, partner, amenity, keptChoices, draw] = lot;
    hash.Add(static_cast<std::uint64_t>(block));
    AddRings(hash, area);
    AddIndex(hash, partner);
    hash.AddFlag(amenity.has_value());
    hash.Add(static_cast<std::uint64_t>(amenity.value_or(AmenityKind{})));
    hash.AddFlag(draw.has_value());
    if (draw.has_value()) {
        const auto& [cutFor, facing] = *draw;
        hash.Add(static_cast<std::uint64_t>(cutFor));
        hash.Add(static_cast<std::uint64_t>(facing.mEast));
        hash.Add(static_cast<std::uint64_t>(facing.mNorth));
    }
}

void AddFootprint(WordHash& hash, const Footprint& footprint) {
    // No step of a first half reads the rest: the Amenities count Main Buildings by their Lots,
    // and the streets beside an older road look only at the outlines.
    const auto& [lot, outline, sharedWalls, storeys, eavesHeightGu, roofType, part, mainBuilding,
                 roofPitch, baseHeightGu, groundFloorHeightGu, storeyHeightGu, faces,
                 neighbourEavesGu, buildingKey, placedBy, storeysFrom] = footprint;
    hash.Add(static_cast<std::uint64_t>(lot));
    AddRing(hash, outline);
    hash.Add(static_cast<std::uint64_t>(part));
}

} // namespace

std::vector<PhaseKeys> KeysOfPhases(std::span<const RuleFile> files,
                                    std::span<const ResolvedPhase> phases) {
    // Each Rule File is hashed once, however many Phases build by it.
    std::vector<std::optional<PhaseKeys>> ofFile(files.size());
    WordHash firstHalf;
    WordHash whole;
    std::vector<PhaseKeys> keys;
    keys.reserve(phases.size());
    for (const ResolvedPhase& phase : phases) {
        CITY_GRAMMAR_ASSERT(phase.mRuleFile < files.size(), "the Phase names a Rule File");
        std::optional<PhaseKeys>& file = ofFile[phase.mRuleFile];
        if (!file.has_value()) {
            WordHash first;
            AddFirstHalfRules(first, files[phase.mRuleFile]);
            WordHash both;
            AddPhaseRules(both, files[phase.mRuleFile]);
            file = PhaseKeys{.mFirstHalf = first.Value(), .mWhole = both.Value()};
        }
        firstHalf.Add(file->mFirstHalf);
        whole.Add(file->mWhole);
        keys.push_back({.mFirstHalf = firstHalf.Value(), .mWhole = whole.Value()});
    }
    return keys;
}

std::uint64_t FirstHalfReads(const Layout& layout) {
    // Names every field of Layout, so that this doesn't compile when Layout gets a new one, which
    // a first half may read. Left out: what only the first halves write, the Phases but for the
    // Main Buildings each made, the Centre, the Districts, streets and Blocks, the water, the
    // Corner land, the river, the railway and the Passages; the Main Buildings each Phase made;
    // and the trees and footpaths, which no first half reads.
    const auto& [phases, centre, districts, streets, blocks, lots, footprints, openLand, walls,
                 trees, footpaths, water, cornerLand, river, railway, linesInBorough, passages,
                 station] = layout;
    WordHash hash;
    hash.Add(static_cast<std::uint64_t>(lots.size()));
    for (const Lot& lot : lots) {
        AddLot(hash, lot);
    }
    hash.Add(static_cast<std::uint64_t>(footprints.size()));
    for (const Footprint& footprint : footprints) {
        AddFootprint(hash, footprint);
    }
    // CutBlockCorners asks only which Blocks open land and walls name.
    hash.Add(static_cast<std::uint64_t>(openLand.size()));
    for (const OpenLand& land : openLand) {
        const auto& [kind, block, lot, area] = land;
        hash.Add(static_cast<std::uint64_t>(block));
    }
    hash.Add(static_cast<std::uint64_t>(walls.size()));
    for (const WallLine& wall : walls) {
        const auto& [block, lot, line] = wall;
        hash.Add(static_cast<std::uint64_t>(block));
    }
    hash.AddFlag(station.has_value());
    if (station.has_value()) {
        const auto& [lot, front, middle] = *station;
        hash.Add(static_cast<std::uint64_t>(lot));
        hash.Add(static_cast<std::uint64_t>(front));
        hash.Add(static_cast<std::uint64_t>(middle.mEast));
        hash.Add(static_cast<std::uint64_t>(middle.mNorth));
    }
    return hash.Value();
}

} // namespace CityGrammar::Detail
