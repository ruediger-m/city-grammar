#include "Objects/MadeFrom.hpp"

#include "Basics/Assert.hpp"
#include "Basics/NotEnoughMemory.hpp"
#include "Basics/RunTasks.hpp"
#include "Basics/Stop.hpp"
#include "Basics/WordHash.hpp"
#include "Geometry/Bounds.hpp"
#include "Geometry/Grid.hpp"
#include "Layout/Layout.hpp"
#include "Layout/StreetLand.hpp"
#include "Objects/BuildingObjects.hpp"
#include "Placement/LotPlace.hpp"
#include "Rules/BuildingRulesHash.hpp"
#include "Rules/Evaluation.hpp"
#include "Rules/RuleFile.hpp"

#include <CityGrammar/Executor.hpp>
#include <CityGrammar/Result.hpp>

#include <algorithm>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <utility>
#include <vector>

namespace CityGrammar::Detail {

namespace {

// Mixes what the buildings of one District are made from into a hash. Like RulesHasher in
// Rules/BuildingRulesHash.cpp, every struct it takes apart names all its fields in a structured
// binding, so that a new field doesn't compile until it goes in or is named here as left out, with
// its reason: a value that is forgotten would leave an old building standing after an edit.
class MadeFromHasher {
public:
    MadeFromHasher(const Layout& layout, const BoundedRings& reach, Region region,
                   std::span<const std::vector<std::uint32_t>> footprintsOfLot) noexcept
        : mLayout(layout), mReach(reach), mRegion(region), mFootprintsOfLot(footprintsOfLot) {}

    void Add(std::uint64_t word) { mHash.Add(word); }
    void Add(std::int64_t number) { mHash.Add(static_cast<std::uint64_t>(number)); }
    void Add(double number) { mHash.Add(number); }
    void Add(bool yes) { mHash.Add(static_cast<std::uint64_t>(yes ? 1U : 0U)); }
    void Add(const GridPoint& point) {
        Add(point.mEast);
        Add(point.mNorth);
    }

    template <class Optional>
    void AddOptional(const std::optional<Optional>& value) {
        Add(value.has_value());
        if (value.has_value()) {
            Add(static_cast<std::uint64_t>(*value));
        }
    }

    void Add(const std::string& text) {
        Add(static_cast<std::uint64_t>(text.size()));
        Add(HashText(text));
    }

    void Add(const FactValues& facts) {
        const auto& [values] = facts;
        Add(static_cast<std::uint64_t>(values.size()));
        for (const std::optional<FactValue>& value : values) {
            Add(value.has_value());
            if (!value.has_value()) {
                continue;
            }
            Add(static_cast<std::uint64_t>(value->index()));
            if (const double* number = std::get_if<double>(&*value)) {
                Add(*number);
            } else if (const bool* yes = std::get_if<bool>(&*value)) {
                Add(*yes);
            } else if (const std::string* word = std::get_if<std::string>(&*value)) {
                Add(*word);
            }
        }
    }

    void Add(const Place& place) {
        const auto& [phase, district, block, lot, partner, building, piece] = place;
        Add(static_cast<std::uint64_t>(phase));
        Add(static_cast<std::uint64_t>(district));
        Add(static_cast<std::uint64_t>(block));
        Add(static_cast<std::uint64_t>(lot));
        AddOptional(partner);
        Add(building);
        Add(piece);
    }

    // What of Lot `lot` the building of a Footprint on it reads.
    void AddLot(std::uint32_t lot) {
        // Its Block and partner are in the Place of the Lot of the Main Building, the only one a
        // Place is worked out for; its area shows in its facts and in its Footprints; and its Draw
        // says how Placement divides it, which shows in its Footprints.
        const auto& [block, area, partner, amenity, keptChoices, draw] = mLayout.mLots[lot];
        AddOptional(amenity);
        Add(static_cast<std::uint64_t>(keptChoices.size()));
        for (const KeptChoice& kept : keptChoices) {
            const auto& [choice, result] = kept;
            Add(choice);
            Add(static_cast<std::uint64_t>(result.index()));
            if (const double* number = std::get_if<double>(&result)) {
                Add(*number);
            } else if (const std::string* word = std::get_if<std::string>(&result)) {
                Add(*word);
            }
        }
    }

    void AddFootprint(std::uint32_t index) {
        // The rules that placed it and gave it its storeys are shown by the app, and made nothing.
        const auto& [lot, outline, sharedWalls, storeys, eavesHeightGu, roofType, part,
                     mainBuilding, roofPitch, baseHeightGu, groundFloorHeightGu, storeyHeightGu,
                     faces, neighbourEavesGu, buildingKey, placedBy, storeysFrom] =
            mLayout.mFootprints[index];
        Add(static_cast<std::uint64_t>(index));
        Add(static_cast<std::uint64_t>(lot));
        Add(static_cast<std::uint64_t>(outline.size()));
        for (const GridPoint& point : outline) {
            Add(point);
        }
        // mSharedWalls, mFaces and mNeighbourEavesGu have one entry for each point of the outline.
        Add(static_cast<std::uint64_t>(sharedWalls.size()));
        for (const bool shared : sharedWalls) {
            Add(shared);
        }
        Add(static_cast<std::int64_t>(storeys));
        Add(eavesHeightGu);
        Add(static_cast<std::uint64_t>(roofType));
        Add(static_cast<std::uint64_t>(part));
        AddOptional(mainBuilding);
        Add(roofPitch);
        Add(baseHeightGu);
        Add(groundFloorHeightGu);
        Add(storeyHeightGu);
        Add(static_cast<std::uint64_t>(faces.size()));
        for (const WallFace face : faces) {
            Add(static_cast<std::uint64_t>(face));
        }
        Add(static_cast<std::uint64_t>(neighbourEavesGu.size()));
        for (const std::optional<std::int64_t>& eaves : neighbourEavesGu) {
            Add(eaves.has_value());
            if (eaves.has_value()) {
                Add(*eaves);
            }
        }
        Add(buildingKey);
        AddLot(lot);
    }

    // One object: its Footprints, the Lot of its Main Building with its facts and Place, and the
    // number of each Footprint among those of that Lot, which keys its piece.
    void AddObject(std::span<const std::uint32_t> footprints) {
        Add(static_cast<std::uint64_t>(footprints.size()));
        const std::uint32_t lot = mLayout.mFootprints[footprints.front()].mLot;
        const std::uint32_t district = mLayout.mBlocks[mLayout.mLots[lot].mBlock].mDistrict;
        // FrontOfLot looks only at the middles of the Lot's edges, so the rings of the street land
        // near it give the same facts as all of them, sooner. A Lot without land has no front.
        const Rings& area = mLayout.mLots[lot].mArea;
        const Rings near = area.empty() ? Rings{} : mReach.Near(BoundsOf(area.front()));
        Add(FactsOfLot(mLayout, lot, mRegion, near));
        Add(PlaceOfLot(mLayout, lot, mLayout.mDistricts[district].mPhase));
        const std::span<const std::uint32_t> onLot = mFootprintsOfLot[lot];
        for (const std::uint32_t footprint : footprints) {
            AddFootprint(footprint);
            Add(static_cast<std::uint64_t>(std::ranges::find(onLot, footprint) - onLot.begin()));
        }
    }

    WordHash& Hash() noexcept { return mHash; }

private:
    const Layout& mLayout;
    const BoundedRings& mReach;
    Region mRegion;
    std::span<const std::vector<std::uint32_t>> mFootprintsOfLot;
    WordHash mHash;
};

// Makes the hashes as MadeFromHashes says, but throws when there isn't enough memory outside its
// tasks.
Result<std::vector<std::optional<std::uint64_t>>>
MakeHashes(const Layout& layout, const BuildingObjectsSettings& settings, Executor* executor,
           const std::atomic<bool>* stop) {
    // The Rule Files, the seed and the level of detail go into the hash of each District, and the
    // Region into the facts of each Lot. Which Districts are made says nothing of how.
    const auto& [files, seed, region, detail, districts] = settings;
    std::vector<std::vector<std::size_t>> objectsOf(layout.mDistricts.size());
    const std::vector<std::vector<std::uint32_t>> objects = ObjectFootprints(layout);
    for (std::size_t object = 0; object < objects.size(); ++object) {
        const Footprint& main = layout.mFootprints[objects[object].front()];
        const std::uint32_t district = layout.mBlocks[layout.mLots[main.mLot].mBlock].mDistrict;
        CITY_GRAMMAR_ASSERT(district < objectsOf.size(), "the District exists");
        objectsOf[district].push_back(object);
    }
    std::vector<std::vector<std::uint32_t>> footprintsOfLot(layout.mLots.size());
    for (std::uint32_t i = 0; i < layout.mFootprints.size(); ++i) {
        footprintsOfLot[layout.mFootprints[i].mLot].push_back(i);
    }
    if (IsStopped(stop)) {
        return Unexpected(StoppedError());
    }
    // As in MakeBuildingObjects, which would fail the same way.
    std::optional<Rings> streetReach = StreetReach(layout);
    if (!streetReach.has_value()) {
        return Unexpected(NotEnoughMemory("make the buildings"));
    }
    const BoundedRings reach(std::move(*streetReach));
    // One task for each object, so that a large District doesn't keep the other threads waiting:
    // working out the facts of a Lot takes most of the time.
    std::vector<std::uint64_t> ofObject(objects.size(), 0);
    const bool enoughMemory = TryTasks(executor, objects.size(), [&](std::size_t object) {
        if (IsStopped(stop)) {
            return;
        }
        MadeFromHasher hasher(layout, reach, region, footprintsOfLot);
        hasher.AddObject(objects[object]);
        ofObject[object] = hasher.Hash().Value();
    });
    // Tasks that saw the flag made nothing.
    if (IsStopped(stop)) {
        return Unexpected(StoppedError());
    }
    if (!enoughMemory) {
        return Unexpected(NotEnoughMemory("make the buildings"));
    }
    std::vector<std::optional<std::uint64_t>> hashes(layout.mDistricts.size());
    for (std::size_t d = 0; d < layout.mDistricts.size(); ++d) {
        // Its outline is drawn on the Plan, and none of its buildings reads it; its Era and
        // District Kind say which rules go in; and its Phase is in the Place of each Lot.
        const auto& [outline, era, districtKind, phase] = layout.mDistricts[d];
        const auto file = std::ranges::find(files, era, &RuleFile::mEra);
        const DistrictKind* kind =
            file != files.end() ? DistrictKindNamed(*file, districtKind) : nullptr;
        if (kind == nullptr) {
            continue;
        }
        WordHash hash;
        hash.Add(static_cast<std::uint64_t>(detail));
        hash.Add(seed);
        hash.Add(static_cast<std::uint64_t>(layout.mCentre.mEast));
        hash.Add(static_cast<std::uint64_t>(layout.mCentre.mNorth));
        hash.Add(static_cast<std::uint64_t>(d));
        AddBuildingRules(hash, *file, *kind);
        hash.Add(static_cast<std::uint64_t>(objectsOf[d].size()));
        for (const std::size_t object : objectsOf[d]) {
            hash.Add(ofObject[object]);
        }
        hashes[d] = hash.Value();
    }
    return hashes;
}

} // namespace

Result<std::vector<std::optional<std::uint64_t>>>
MadeFromHashes(const Layout& layout, const BuildingObjectsSettings& settings, Executor* executor,
               const std::atomic<bool>* stop) noexcept {
    try {
        return MakeHashes(layout, settings, executor, stop);
    } catch (...) {
        return Unexpected(NotEnoughMemory("make the buildings"));
    }
}

} // namespace CityGrammar::Detail
