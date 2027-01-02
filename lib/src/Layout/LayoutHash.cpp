#include "Layout/LayoutHash.hpp"

#include "Basics/CopySafeVariant.hpp"
#include "Basics/Hash.hpp"
#include "Geometry/Grid.hpp"
#include "Layout/Layout.hpp"

#include <algorithm>
#include <bit>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <format>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <type_traits>
#include <variant>
#include <vector>

namespace CityGrammar::Detail {

namespace {

// Adds a line to `lines` when the lists `first` and `second`, called `name`, differ.
template <class T>
void CompareLists(std::string_view name, std::span<const T> first, std::span<const T> second,
                  std::vector<std::string>& lines) {
    std::size_t index = 0;
    while (index < first.size() && index < second.size() && first[index] == second[index]) {
        ++index;
    }
    if (index == first.size() && index == second.size()) {
        return;
    }
    lines.push_back(std::format("Their {} differ: {} and {} of them, the first different at {}",
                                name, first.size(), second.size(), index));
}

// Mixes the words of a Layout in one after the other. Each Add of a struct names every field of it,
// so that it doesn't compile when the struct gets a new one. That one then needs its place in the
// hash, or a comment that says why it has none.
class LayoutHasher {
public:
    template <std::integral Word>
    void Add(Word word) noexcept {
        // HashPrefix that hashes nothing mixes the state, then the word, each as Hash does.
        mState = HashPrefix().Hash(mState, word);
        ++mWords;
    }

    template <class Enum>
        requires std::is_enum_v<Enum>
    void Add(Enum value) noexcept {
        Add(static_cast<std::underlying_type_t<Enum>>(value));
    }

    void Add(bool value) noexcept { Add(value ? 1U : 0U); }

    // By its bits, so that every system gives the same words for the same double.
    void Add(double value) noexcept { Add(std::bit_cast<std::uint64_t>(value)); }

    void Add(const std::string& text) noexcept {
        Add(text.size());
        Add(HashText(text));
    }

    void Add(const GridPoint& point) noexcept {
        const auto& [east, north] = point;
        Add(east);
        Add(north);
    }

    template <class Value>
    void Add(const std::optional<Value>& value) noexcept {
        Add(value.has_value());
        if (value.has_value()) {
            Add(*value);
        }
    }

    // A number or a word, as a KeptChoice holds it.
    void Add(const CopySafeVariant<double, std::string>& value) noexcept {
        Add(value.index());
        if (const double* number = std::get_if<double>(&value)) {
            Add(*number);
        } else if (const std::string* word = std::get_if<std::string>(&value)) {
            Add(*word);
        }
    }

    // std::vector<bool> has no references to its elements, so it gets a loop of its own.
    void Add(const std::vector<bool>& values) noexcept {
        Add(values.size());
        for (const bool value : values) {
            Add(value);
        }
    }

    template <class Value>
    void Add(const std::vector<Value>& values) noexcept {
        Add(values.size());
        for (const Value& value : values) {
            Add(value);
        }
    }

    void Add(const Phase& phase) noexcept {
        const auto& [era, rank, mainBuildingsAsked, mainBuildingsMade] = phase;
        Add(era);
        Add(rank);
        Add(mainBuildingsAsked);
        Add(mainBuildingsMade);
    }

    void Add(const District& district) noexcept {
        const auto& [outline, era, districtKind, phase] = district;
        Add(outline);
        Add(era);
        Add(districtKind);
        Add(phase);
    }

    // Without mIsGreenAxis, which HashLayout adds only for a street that is one.
    void Add(const Street& street) noexcept {
        const auto& [centreLine, halfWidthGu, isMainStreet, isGreenAxis] = street;
        Add(centreLine);
        Add(halfWidthGu);
        Add(isMainStreet);
    }

    // Without mPartOf, which HashLayout adds only for a Block that has it.
    void Add(const Block& block) noexcept {
        const auto& [district, area, amenity, partOf] = block;
        Add(district);
        Add(area);
        Add(amenity);
    }

    void Add(const KeptChoice& kept) noexcept {
        const auto& [choice, result] = kept;
        Add(choice);
        Add(result);
    }

    void Add(const LotDraw& draw) noexcept {
        const auto& [cutFor, facing] = draw;
        Add(cutFor);
        Add(facing);
    }

    // Without mDraw, which HashLayout adds only when a Lot has one.
    void Add(const Lot& lot) noexcept {
        const auto& [block, area, partner, amenity, keptChoices, draw] = lot;
        Add(block);
        Add(area);
        Add(partner);
        Add(amenity);
        Add(keptChoices);
    }

    // Without mPlacedBy and mStoreysFrom, which are part of no hash of the Layout.
    void Add(const Footprint& footprint) noexcept {
        const auto& [lot, outline, sharedWalls, storeys, eavesHeightGu, roofType, part,
                     mainBuilding, roofPitch, baseHeightGu, groundFloorHeightGu, storeyHeightGu,
                     faces, neighbourEavesGu, buildingKey, placedBy, storeysFrom] = footprint;
        Add(lot);
        Add(outline);
        Add(sharedWalls);
        Add(storeys);
        Add(eavesHeightGu);
        Add(roofType);
        Add(part);
        Add(mainBuilding);
        Add(roofPitch);
        Add(baseHeightGu);
        Add(groundFloorHeightGu);
        Add(storeyHeightGu);
        Add(faces);
        Add(neighbourEavesGu);
        Add(buildingKey);
    }

    void Add(const OpenLand& land) noexcept {
        const auto& [kind, block, lot, area] = land;
        Add(kind);
        Add(block);
        Add(lot);
        Add(area);
    }

    void Add(const WallLine& wall) noexcept {
        const auto& [block, lot, line] = wall;
        Add(block);
        Add(lot);
        Add(line);
    }

    void Add(const Tree& tree) noexcept {
        const auto& [place, crownRadiusGu, model] = tree;
        Add(place);
        Add(crownRadiusGu);
        Add(model);
    }

    void Add(const Footpath& footpath) noexcept {
        const auto& [centreLine, halfWidthGu] = footpath;
        Add(centreLine);
        Add(halfWidthGu);
    }

    void Add(const CornerLand& land) noexcept {
        const auto& [kind, area] = land;
        Add(kind);
        Add(area);
    }

    void Add(const River& river) noexcept {
        const auto& [centreLine, waterWidthGu, water, land] = river;
        Add(centreLine);
        Add(waterWidthGu);
        Add(water);
        Add(land);
    }

    void Add(const Railway& railway) noexcept {
        const auto& [centreLine, land] = railway;
        Add(centreLine);
        Add(land);
    }

    void Add(const Passage& passage) noexcept {
        const auto& [street, line, area] = passage;
        Add(street);
        Add(line);
        Add(area);
    }

    void Add(const Station& station) noexcept {
        const auto& [lot, front, middle] = station;
        Add(lot);
        Add(front);
        Add(middle);
    }

    // The state with the number of words mixed in last.
    [[nodiscard]] std::uint64_t Finish() const noexcept {
        return MixBits(mState ^ (mWords * kGoldenGamma));
    }

private:
    std::uint64_t mState = 0;
    std::uint64_t mWords = 0;
};

} // namespace

std::uint64_t HashLayout(const Layout& layout) noexcept {
    // Names every field of Layout, as each Add of a struct does for its own.
    const auto& [phases, centre, districts, streets, blocks, lots, footprints, openLand, walls,
                 trees, footpaths, water, cornerLand, river, railway, linesInBorough, passages,
                 station] = layout;
    LayoutHasher hasher;
    hasher.Add(phases);
    hasher.Add(centre);
    hasher.Add(districts);
    hasher.Add(streets);
    hasher.Add(blocks);
    hasher.Add(lots);
    hasher.Add(footprints);
    hasher.Add(openLand);
    hasher.Add(walls);
    hasher.Add(trees);
    hasher.Add(footpaths);
    hasher.Add(water);
    // Corner land, Block::mPartOf and Lot::mDraw only when there is any, so that the hash of every
    // Layout without them stays as it was before they came. With one of the last two, the list of
    // Corner land goes in even when it is empty, so that the words after it never read as Corner
    // land.
    const bool hasPartOf =
        std::ranges::any_of(blocks, [](const Block& block) { return block.mPartOf.has_value(); });
    const bool hasDraw =
        std::ranges::any_of(lots, [](const Lot& lot) { return lot.mDraw.has_value(); });
    if (hasPartOf || hasDraw || !cornerLand.empty()) {
        hasher.Add(cornerLand);
    }
    for (std::size_t i = 0; i < blocks.size(); ++i) {
        if (const std::optional<std::uint32_t>& partOf = blocks[i].mPartOf; partOf.has_value()) {
            hasher.Add(i);
            hasher.Add(*partOf);
        }
    }
    if (hasDraw) {
        // No Block has this index, so what follows never reads as another mPartOf.
        hasher.Add(blocks.size());
        for (const Lot& lot : lots) {
            hasher.Add(lot.mDraw);
        }
    }
    // The river, the railway and the Passages only when there is any, as Corner land, so that the
    // hash of every Layout without them stays as it was before they came. The words before them
    // say how many Lots and Blocks there are, so that they never read as a Lot's Draw.
    if (river.has_value() || railway.has_value() || !passages.empty()) {
        hasher.Add(lots.size());
        hasher.Add(blocks.size());
        hasher.Add(river);
        hasher.Add(railway);
        hasher.Add(linesInBorough);
        hasher.Add(passages);
    }
    // The green axes only for a street that is one, so that the hash of every Layout without one
    // stays as it was before they came. The number of streets before each says that it is one.
    for (std::size_t i = 0; i < streets.size(); ++i) {
        if (streets[i].mIsGreenAxis) {
            hasher.Add(streets.size());
            hasher.Add(i);
        }
    }
    // The station only when there is one, so that the hash of every Layout without one stays as it
    // was before it came. The number of Footprints before it, a word that doesn't follow the
    // Passages otherwise, says that a station follows.
    if (station.has_value()) {
        hasher.Add(footprints.size());
        hasher.Add(*station);
    }
    return hasher.Finish();
}

std::vector<std::string> LayoutDifferences(const Layout& first, const Layout& second) {
    // Names every field of Layout, as HashLayout does, so that a new one needs its place here too.
    const auto& [phases, centre, districts, streets, blocks, lots, footprints, openLand, walls,
                 trees, footpaths, water, cornerLand, river, railway, linesInBorough, passages,
                 station] = first;
    std::vector<std::string> lines;
    const std::uint64_t firstHash = HashLayout(first);
    const std::uint64_t secondHash = HashLayout(second);
    if (firstHash != secondHash) {
        lines.push_back(
            std::format("Their hashes differ: {:016x} and {:016x}", firstHash, secondHash));
    }
    CompareLists<Phase>("Phases", phases, second.mPhases, lines);
    if (centre != second.mCentre) {
        lines.push_back(std::format("Their Centres differ: ({}, {}) and ({}, {})", centre.mEast,
                                    centre.mNorth, second.mCentre.mEast, second.mCentre.mNorth));
    }
    CompareLists<District>("Districts", districts, second.mDistricts, lines);
    CompareLists<Street>("streets", streets, second.mStreets, lines);
    for (std::size_t i = 0; i < streets.size() && i < second.mStreets.size(); ++i) {
        if (streets[i].mIsGreenAxis != second.mStreets[i].mIsGreenAxis) {
            lines.push_back(
                std::format("Street {} is a green axis in one and not in the other", i));
            break;
        }
    }
    CompareLists<Block>("Blocks", blocks, second.mBlocks, lines);
    CompareLists<Lot>("Lots", lots, second.mLots, lines);
    CompareLists<Footprint>("Footprints", footprints, second.mFootprints, lines);
    CompareLists<OpenLand>("open land", openLand, second.mOpenLand, lines);
    CompareLists<WallLine>("walls", walls, second.mWalls, lines);
    CompareLists<Tree>("trees", trees, second.mTrees, lines);
    CompareLists<Footpath>("footpaths", footpaths, second.mFootpaths, lines);
    CompareLists<Rings>("water", water, second.mWater, lines);
    CompareLists<CornerLand>("pieces of Corner land", cornerLand, second.mCornerLand, lines);
    if (river != second.mRiver) {
        lines.emplace_back("Their rivers differ");
    }
    if (railway != second.mRailway) {
        lines.emplace_back("Their railways differ");
    }
    if (linesInBorough != second.mLinesInBorough) {
        lines.emplace_back("One of their river and railway lies in a Borough, the other not");
    }
    CompareLists<Passage>("Passages", passages, second.mPassages, lines);
    if (station != second.mStation) {
        lines.emplace_back("Their stations differ");
    }
    return lines;
}

} // namespace CityGrammar::Detail
