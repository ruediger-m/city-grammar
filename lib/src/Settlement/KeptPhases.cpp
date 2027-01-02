#include "Settlement/KeptPhases.hpp"

#include "Growth/Phases.hpp"
#include "Layout/Layout.hpp"
#include "Layout/PhaseEnds.hpp"
#include "Settlement/PhaseKeys.hpp"
#include "Settlement/SettlementAccess.hpp"

#include <CityGrammar/Settlement.hpp>
#include <CityGrammar/SettlementSettings.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <utility>
#include <vector>

namespace CityGrammar::Detail {

namespace {

// Whether each list was at most as long at `first` as at `second`, and the river, the railway and
// the station there at `first` only when they were at `second`. Whether the lines lie in a Borough
// can't tell.
bool NoLonger(const PhaseEnd& first, const PhaseEnd& second) {
    // Names every field of PhaseEnd, so that this doesn't compile when it gets a new one.
    const auto& [phases, districts, streets, blocks, lots, footprints, openLand, walls, trees,
                 footpaths, water, cornerLand, passages, river, railway, linesInBorough, station] =
        first;
    return phases <= second.mPhases && districts <= second.mDistricts &&
           streets <= second.mStreets && blocks <= second.mBlocks && lots <= second.mLots &&
           footprints <= second.mFootprints && openLand <= second.mOpenLand &&
           walls <= second.mWalls && trees <= second.mTrees && footpaths <= second.mFootpaths &&
           water <= second.mWater && cornerLand <= second.mCornerLand &&
           passages <= second.mPassages && (!river || second.mRiver) &&
           (!railway || second.mRailway) && (!station || second.mStation);
}

// Whether `last` says what it needs to say for an edit to take over its Phases: how each Phase was
// resolved, its keys, and how long the lists were after each of its halves, growing from one to
// the next and ending with the lists of its Layout as they are.
bool KnowsItsPhases(const Layout& layout, const SettlementOrigin& origin) {
    const std::size_t phases = layout.mPhases.size();
    if (phases == 0 || origin.mResolvedPhases.size() != phases || origin.mKeys.size() != phases ||
        origin.mPhaseEnds.size() != phases || origin.mFirstHalfEnds.size() != phases ||
        origin.mPhaseEnds.back() != EndOf(layout)) {
        return false;
    }
    for (std::size_t p = 0; p < phases; ++p) {
        if (!NoLonger(origin.mFirstHalfEnds[p], origin.mPhaseEnds[p]) ||
            (p > 0 && !NoLonger(origin.mPhaseEnds[p - 1], origin.mFirstHalfEnds[p]))) {
            return false;
        }
    }
    return true;
}

// Whether the settings of the whole Settlement, apart from its Phases, are the same.
bool SameWhole(const SettlementSettings& first, const SettlementSettings& second) {
    return first.mSeed == second.mSeed && first.mBorough == second.mBorough &&
           first.mRegion == second.mRegion && first.mRiver == second.mRiver &&
           first.mRailway == second.mRailway;
}

// Whether `first` and `second` are the same Phase, wherever their Rule Files stand.
bool SamePhase(const ResolvedPhase& first, const ResolvedPhase& second) {
    ResolvedPhase moved = second;
    moved.mRuleFile = first.mRuleFile;
    return first == moved;
}

// The origin of `last` when an edit can take anything over from it, else null.
const SettlementOrigin* UsableOrigin(const Settlement* last, const SettlementSettings& settings) {
    if (last == nullptr) {
        return nullptr;
    }
    const SettlementOrigin& origin = SettlementAccess::OriginOf(*last);
    if (!KnowsItsPhases(SettlementAccess::LayoutOf(*last), origin) ||
        !SameWhole(origin.mSettings, settings)) {
        return nullptr;
    }
    return &origin;
}

// Where each index of the first half of a Phase of the last Settlement goes in the new Layout.
class IndexMover {
public:
    IndexMover(const SettlementOrigin& origin, std::size_t phase, std::size_t keptWhole,
               std::span<const PhaseEnd> phaseEnds, std::span<const PhaseEnd> firstHalfEnds)
        : mOrigin(origin), mPhase(phase), mKeptWhole(keptWhole), mPhaseEnds(phaseEnds),
          mFirstHalfEnds(firstHalfEnds) {}

    // Where the element `index` of the list that `list` counts goes, if it is one that a first
    // half taken over made, or the second half of a Phase taken over whole.
    [[nodiscard]] std::optional<std::uint32_t> Moved(std::size_t PhaseEnd::* list,
                                                     std::uint32_t index) const {
        for (std::size_t q = 0; q <= mPhase; ++q) {
            const std::size_t oldFrom = q == 0 ? 0 : mOrigin.mPhaseEnds[q - 1].*list;
            const std::size_t oldHalf = mOrigin.mFirstHalfEnds[q].*list;
            const std::size_t newFrom = q == 0 ? 0 : mPhaseEnds[q - 1].*list;
            if (index >= oldFrom && index < oldHalf) {
                return static_cast<std::uint32_t>(newFrom + (index - oldFrom));
            }
            if (q == mPhase) {
                break;
            }
            const std::size_t oldEnd = mOrigin.mPhaseEnds[q].*list;
            if (index >= oldHalf && index < oldEnd) {
                // Only a second half taken over whole stands as it was.
                if (q >= mKeptWhole) {
                    return std::nullopt;
                }
                return static_cast<std::uint32_t>(mFirstHalfEnds[q].*list + (index - oldHalf));
            }
        }
        return std::nullopt;
    }

    // Moves `index`, as Moved says; false when it can't.
    [[nodiscard]] bool Move(std::size_t PhaseEnd::* list, std::uint32_t& index) const {
        const std::optional<std::uint32_t> moved = Moved(list, index);
        if (!moved.has_value()) {
            return false;
        }
        index = *moved;
        return true;
    }

    [[nodiscard]] bool Move(std::size_t PhaseEnd::* list,
                            std::optional<std::uint32_t>& index) const {
        return !index.has_value() || Move(list, *index);
    }

    [[nodiscard]] bool Move(District& district) const {
        auto& [outline, era, districtKind, phase] = district;
        return Move(&PhaseEnd::mPhases, phase);
    }

    [[nodiscard]] bool Move(Block& block) const {
        auto& [district, area, amenity, partOf] = block;
        return Move(&PhaseEnd::mDistricts, district) && Move(&PhaseEnd::mBlocks, partOf);
    }

    [[nodiscard]] bool Move(Lot& lot) const {
        // A kept choice and a Draw name nothing by its index.
        auto& [block, area, partner, amenity, keptChoices, draw] = lot;
        return Move(&PhaseEnd::mBlocks, block) && Move(&PhaseEnd::mLots, partner);
    }

    [[nodiscard]] bool Move(Footprint& footprint) const {
        auto& [lot, outline, sharedWalls, storeys, eavesHeightGu, roofType, part, mainBuilding,
               roofPitch, baseHeightGu, groundFloorHeightGu, storeyHeightGu, faces,
               neighbourEavesGu, buildingKey, placedBy, storeysFrom] = footprint;
        return Move(&PhaseEnd::mLots, lot) && Move(&PhaseEnd::mFootprints, mainBuilding);
    }

    [[nodiscard]] bool Move(OpenLand& land) const {
        auto& [kind, block, lot, area] = land;
        return Move(&PhaseEnd::mBlocks, block) && Move(&PhaseEnd::mLots, lot);
    }

    [[nodiscard]] bool Move(WallLine& wall) const {
        auto& [block, lot, line] = wall;
        return Move(&PhaseEnd::mBlocks, block) && Move(&PhaseEnd::mLots, lot);
    }

    [[nodiscard]] bool Move(Passage& passage) const {
        auto& [street, line, area] = passage;
        return Move(&PhaseEnd::mStreets, street);
    }

    [[nodiscard]] bool Move(Station& station) const {
        auto& [lot, front, middle] = station;
        return Move(&PhaseEnd::mLots, lot);
    }

    // The elements that name nothing by an index, each with all its fields named, so that one that
    // gets an index doesn't compile until it moves here too.
    [[nodiscard]] static bool Move(const Phase& phase) {
        [[maybe_unused]] const auto& [era, rank, asked, made] = phase;
        return true;
    }

    [[nodiscard]] static bool Move(const Street& street) {
        [[maybe_unused]] const auto& [centreLine, halfWidthGu, isMainStreet, isGreenAxis] = street;
        return true;
    }

    [[nodiscard]] static bool Move(const Tree& tree) {
        [[maybe_unused]] const auto& [place, crownRadiusGu, model] = tree;
        return true;
    }

    [[nodiscard]] static bool Move(const Footpath& footpath) {
        [[maybe_unused]] const auto& [centreLine, halfWidthGu] = footpath;
        return true;
    }

    [[nodiscard]] static bool Move(const CornerLand& land) {
        [[maybe_unused]] const auto& [kind, area] = land;
        return true;
    }

    [[nodiscard]] static bool Move(const Rings& /*water*/) { return true; }

private:
    const SettlementOrigin& mOrigin;
    std::size_t mPhase;
    std::size_t mKeptWhole;
    std::span<const PhaseEnd> mPhaseEnds;
    std::span<const PhaseEnd> mFirstHalfEnds;
};

// The elements `from` to `to` of `list`, each moved by `mover`; std::nullopt when one can't be.
template <class Element>
std::optional<std::vector<Element>> MovedPart(const std::vector<Element>& list, std::size_t from,
                                              std::size_t to, const IndexMover& mover) {
    std::vector<Element> part(list.begin() + static_cast<std::ptrdiff_t>(from),
                              list.begin() + static_cast<std::ptrdiff_t>(to));
    for (Element& element : part) {
        if (!mover.Move(element)) {
            return std::nullopt;
        }
    }
    return part;
}

template <class Element>
void Append(std::vector<Element>& list, std::vector<Element>&& part) {
    list.insert(list.end(), std::make_move_iterator(part.begin()),
                std::make_move_iterator(part.end()));
}

} // namespace

std::size_t KeptPhases(const Settlement* last, const SettlementSettings& settings,
                       std::span<const ResolvedPhase> phases, std::span<const PhaseKeys> keys) {
    const SettlementOrigin* origin = UsableOrigin(last, settings);
    if (origin == nullptr) {
        return 0;
    }
    const std::size_t most = std::min(phases.size(), origin->mResolvedPhases.size());
    std::size_t kept = 0;
    while (kept < most && SamePhase(phases[kept], origin->mResolvedPhases[kept]) &&
           keys[kept].mWhole == origin->mKeys[kept].mWhole) {
        ++kept;
    }
    return kept;
}

TakenOver TakeOverPhases(const Settlement* last, const SettlementSettings& settings,
                         std::span<const ResolvedPhase> phases, std::span<const PhaseKeys> keys) {
    const std::size_t kept = KeptPhases(last, settings, phases, keys);
    if (kept == 0) {
        return {};
    }
    const SettlementOrigin& origin = SettlementAccess::OriginOf(*last);
    const auto end = static_cast<std::ptrdiff_t>(kept);
    TakenOver taken{
        .mKept = kept,
        .mLayout = LayoutUpTo(SettlementAccess::LayoutOf(*last), origin.mPhaseEnds[kept - 1]),
        .mPhaseEnds = {origin.mPhaseEnds.begin(), origin.mPhaseEnds.begin() + end},
        .mFirstHalfEnds = {origin.mFirstHalfEnds.begin(), origin.mFirstHalfEnds.begin() + end}};
    for (std::size_t p = 0; p < kept; ++p) {
        taken.mOlderReads.push_back(origin.mKeys[p].mOlderReads);
    }
    return taken;
}

bool KeepsFirstHalf(const Settlement* last, const SettlementSettings& settings, std::size_t phase,
                    const ResolvedPhase& resolved, const PhaseKeys& keys) {
    const SettlementOrigin* origin = UsableOrigin(last, settings);
    if (origin == nullptr || phase >= origin->mResolvedPhases.size()) {
        return false;
    }
    const PhaseKeys& before = origin->mKeys[phase];
    return SamePhase(resolved, origin->mResolvedPhases[phase]) &&
           keys.mFirstHalf == before.mFirstHalf && keys.mOlderReads == before.mOlderReads;
}

bool TakeOverFirstHalf(Layout& layout, const Settlement& last, std::size_t phase,
                       std::size_t keptWhole, std::span<const PhaseEnd> phaseEnds,
                       std::span<const PhaseEnd> firstHalfEnds) {
    const SettlementOrigin& origin = SettlementAccess::OriginOf(last);
    const Layout& old = SettlementAccess::LayoutOf(last);
    const PhaseEnd from = phase == 0 ? PhaseEnd{} : origin.mPhaseEnds[phase - 1];
    const PhaseEnd& to = origin.mFirstHalfEnds[phase];
    const IndexMover mover(origin, phase, keptWhole, phaseEnds, firstHalfEnds);
    // Names every field of Layout, so that this doesn't compile when Layout gets a new one, which
    // the first half may add to.
    const auto& [phases, centre, districts, streets, blocks, lots, footprints, openLand, walls,
                 trees, footpaths, water, cornerLand, river, railway, linesInBorough, passages,
                 station] = old;
    auto newPhases = MovedPart(phases, from.mPhases, to.mPhases, mover);
    auto newDistricts = MovedPart(districts, from.mDistricts, to.mDistricts, mover);
    auto newStreets = MovedPart(streets, from.mStreets, to.mStreets, mover);
    auto newBlocks = MovedPart(blocks, from.mBlocks, to.mBlocks, mover);
    auto newLots = MovedPart(lots, from.mLots, to.mLots, mover);
    auto newFootprints = MovedPart(footprints, from.mFootprints, to.mFootprints, mover);
    auto newOpenLand = MovedPart(openLand, from.mOpenLand, to.mOpenLand, mover);
    auto newWalls = MovedPart(walls, from.mWalls, to.mWalls, mover);
    auto newTrees = MovedPart(trees, from.mTrees, to.mTrees, mover);
    auto newFootpaths = MovedPart(footpaths, from.mFootpaths, to.mFootpaths, mover);
    auto newWater = MovedPart(water, from.mWater, to.mWater, mover);
    auto newCornerLand = MovedPart(cornerLand, from.mCornerLand, to.mCornerLand, mover);
    auto newPassages = MovedPart(passages, from.mPassages, to.mPassages, mover);
    std::optional<Station> newStation = std::nullopt;
    const bool addsStation = to.mStation && !from.mStation;
    if (addsStation) {
        newStation = station;
        if (!newStation.has_value() || !mover.Move(*newStation)) {
            return false;
        }
    }
    if (!newPhases || !newDistricts || !newStreets || !newBlocks || !newLots || !newFootprints ||
        !newOpenLand || !newWalls || !newTrees || !newFootpaths || !newWater || !newCornerLand ||
        !newPassages) {
        return false;
    }
    Append(layout.mPhases, std::move(*newPhases));
    Append(layout.mDistricts, std::move(*newDistricts));
    Append(layout.mStreets, std::move(*newStreets));
    Append(layout.mBlocks, std::move(*newBlocks));
    Append(layout.mLots, std::move(*newLots));
    Append(layout.mFootprints, std::move(*newFootprints));
    Append(layout.mOpenLand, std::move(*newOpenLand));
    Append(layout.mWalls, std::move(*newWalls));
    Append(layout.mTrees, std::move(*newTrees));
    Append(layout.mFootpaths, std::move(*newFootpaths));
    Append(layout.mWater, std::move(*newWater));
    Append(layout.mCornerLand, std::move(*newCornerLand));
    Append(layout.mPassages, std::move(*newPassages));
    // The Centre comes with the Growth of the first Phase, and the river and the railway with the
    // Phase that lays them out. Whether they lie in a Borough never changes after the first.
    if (phase == 0) {
        layout.mCentre = centre;
    }
    if (to.mRiver && !from.mRiver) {
        layout.mRiver = river;
    }
    if (to.mRailway && !from.mRailway) {
        layout.mRailway = railway;
    }
    layout.mLinesInBorough = to.mLinesInBorough;
    if (addsStation) {
        layout.mStation = newStation;
    }
    return true;
}

} // namespace CityGrammar::Detail
