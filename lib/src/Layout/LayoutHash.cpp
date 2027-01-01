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

// Mixes the words of a Layout in one after the other.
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
        Add(point.mEast);
        Add(point.mNorth);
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
        Add(phase.mEra);
        Add(phase.mRank);
        Add(phase.mMainBuildingsAsked);
        Add(phase.mMainBuildingsMade);
    }

    void Add(const District& district) noexcept {
        Add(district.mOutline);
        Add(district.mEra);
        Add(district.mDistrictKind);
        Add(district.mPhase);
    }

    void Add(const Street& street) noexcept {
        Add(street.mCentreLine);
        Add(street.mHalfWidthGu);
        Add(street.mIsMainStreet);
    }

    void Add(const Block& block) noexcept {
        Add(block.mDistrict);
        Add(block.mArea);
        Add(block.mAmenity);
    }

    void Add(const KeptChoice& kept) noexcept {
        Add(kept.mChoice);
        Add(kept.mResult);
    }

    void Add(const LotDraw& draw) noexcept {
        Add(draw.mCutFor);
        Add(draw.mFacing);
    }

    void Add(const Lot& lot) noexcept {
        Add(lot.mBlock);
        Add(lot.mArea);
        Add(lot.mPartner);
        Add(lot.mAmenity);
        Add(lot.mKeptChoices);
    }

    // Without mPlacedBy and mStoreysFrom, which are part of no hash of the Layout.
    void Add(const Footprint& footprint) noexcept {
        Add(footprint.mLot);
        Add(footprint.mOutline);
        Add(footprint.mSharedWalls);
        Add(footprint.mStoreys);
        Add(footprint.mEavesHeightGu);
        Add(footprint.mRoofType);
        Add(footprint.mPart);
        Add(footprint.mMainBuilding);
        Add(footprint.mRoofPitch);
        Add(footprint.mBaseHeightGu);
        Add(footprint.mGroundFloorHeightGu);
        Add(footprint.mStoreyHeightGu);
        Add(footprint.mFaces);
        Add(footprint.mNeighbourEavesGu);
        Add(footprint.mBuildingKey);
    }

    void Add(const OpenLand& land) noexcept {
        Add(land.mKind);
        Add(land.mBlock);
        Add(land.mLot);
        Add(land.mArea);
    }

    void Add(const WallLine& wall) noexcept {
        Add(wall.mBlock);
        Add(wall.mLot);
        Add(wall.mLine);
    }

    void Add(const Tree& tree) noexcept {
        Add(tree.mPlace);
        Add(tree.mCrownRadiusGu);
        Add(tree.mModel);
    }

    void Add(const Footpath& footpath) noexcept {
        Add(footpath.mCentreLine);
        Add(footpath.mHalfWidthGu);
    }

    void Add(const CornerLand& land) noexcept {
        Add(land.mKind);
        Add(land.mArea);
    }

    void Add(const River& river) noexcept {
        Add(river.mCentreLine);
        Add(river.mWaterWidthGu);
        Add(river.mWater);
        Add(river.mLand);
    }

    void Add(const Railway& railway) noexcept {
        Add(railway.mCentreLine);
        Add(railway.mLand);
    }

    void Add(const Passage& passage) noexcept {
        Add(passage.mStreet);
        Add(passage.mLine);
        Add(passage.mArea);
    }

    void Add(const Station& station) noexcept {
        Add(station.mLot);
        Add(station.mFront);
        Add(station.mMiddle);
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
    LayoutHasher hasher;
    hasher.Add(layout.mPhases);
    hasher.Add(layout.mCentre);
    hasher.Add(layout.mDistricts);
    hasher.Add(layout.mStreets);
    hasher.Add(layout.mBlocks);
    hasher.Add(layout.mLots);
    hasher.Add(layout.mFootprints);
    hasher.Add(layout.mOpenLand);
    hasher.Add(layout.mWalls);
    hasher.Add(layout.mTrees);
    hasher.Add(layout.mFootpaths);
    hasher.Add(layout.mWater);
    // Corner land, Block::mPartOf and Lot::mDraw only when there is any, so that the hash of every
    // Layout without them stays as it was before they came. With one of the last two, the list of
    // Corner land goes in even when it is empty, so that the words after it never read as Corner
    // land.
    const bool hasPartOf = std::ranges::any_of(
        layout.mBlocks, [](const Block& block) { return block.mPartOf.has_value(); });
    const bool hasDraw =
        std::ranges::any_of(layout.mLots, [](const Lot& lot) { return lot.mDraw.has_value(); });
    if (hasPartOf || hasDraw || !layout.mCornerLand.empty()) {
        hasher.Add(layout.mCornerLand);
    }
    for (std::size_t i = 0; i < layout.mBlocks.size(); ++i) {
        if (const std::optional<std::uint32_t>& partOf = layout.mBlocks[i].mPartOf;
            partOf.has_value()) {
            hasher.Add(i);
            hasher.Add(*partOf);
        }
    }
    if (hasDraw) {
        // No Block has this index, so what follows never reads as another mPartOf.
        hasher.Add(layout.mBlocks.size());
        for (const Lot& lot : layout.mLots) {
            hasher.Add(lot.mDraw);
        }
    }
    // The river, the railway and the Passages only when there is any, as Corner land, so that the
    // hash of every Layout without them stays as it was before they came. The words before them
    // say how many Lots and Blocks there are, so that they never read as a Lot's Draw.
    if (layout.mRiver.has_value() || layout.mRailway.has_value() || !layout.mPassages.empty()) {
        hasher.Add(layout.mLots.size());
        hasher.Add(layout.mBlocks.size());
        hasher.Add(layout.mRiver);
        hasher.Add(layout.mRailway);
        hasher.Add(layout.mLinesInBorough);
        hasher.Add(layout.mPassages);
    }
    // The green axes only for a street that is one, so that the hash of every Layout without one
    // stays as it was before they came. The number of streets before each says that it is one.
    for (std::size_t i = 0; i < layout.mStreets.size(); ++i) {
        if (layout.mStreets[i].mIsGreenAxis) {
            hasher.Add(layout.mStreets.size());
            hasher.Add(i);
        }
    }
    // The station only when there is one, so that the hash of every Layout without one stays as it
    // was before it came. The number of Footprints before it, a word that doesn't follow the
    // Passages otherwise, says that a station follows.
    if (layout.mStation.has_value()) {
        hasher.Add(layout.mFootprints.size());
        hasher.Add(*layout.mStation);
    }
    return hasher.Finish();
}

std::vector<std::string> LayoutDifferences(const Layout& first, const Layout& second) {
    std::vector<std::string> lines;
    const std::uint64_t firstHash = HashLayout(first);
    const std::uint64_t secondHash = HashLayout(second);
    if (firstHash != secondHash) {
        lines.push_back(
            std::format("Their hashes differ: {:016x} and {:016x}", firstHash, secondHash));
    }
    CompareLists<Phase>("Phases", first.mPhases, second.mPhases, lines);
    if (first.mCentre != second.mCentre) {
        lines.push_back(std::format("Their Centres differ: ({}, {}) and ({}, {})",
                                    first.mCentre.mEast, first.mCentre.mNorth, second.mCentre.mEast,
                                    second.mCentre.mNorth));
    }
    CompareLists<District>("Districts", first.mDistricts, second.mDistricts, lines);
    CompareLists<Street>("streets", first.mStreets, second.mStreets, lines);
    for (std::size_t i = 0; i < first.mStreets.size() && i < second.mStreets.size(); ++i) {
        if (first.mStreets[i].mIsGreenAxis != second.mStreets[i].mIsGreenAxis) {
            lines.push_back(
                std::format("Street {} is a green axis in one and not in the other", i));
            break;
        }
    }
    CompareLists<Block>("Blocks", first.mBlocks, second.mBlocks, lines);
    CompareLists<Lot>("Lots", first.mLots, second.mLots, lines);
    CompareLists<Footprint>("Footprints", first.mFootprints, second.mFootprints, lines);
    CompareLists<OpenLand>("open land", first.mOpenLand, second.mOpenLand, lines);
    CompareLists<WallLine>("walls", first.mWalls, second.mWalls, lines);
    CompareLists<Tree>("trees", first.mTrees, second.mTrees, lines);
    CompareLists<Footpath>("footpaths", first.mFootpaths, second.mFootpaths, lines);
    CompareLists<Rings>("water", first.mWater, second.mWater, lines);
    CompareLists<CornerLand>("pieces of Corner land", first.mCornerLand, second.mCornerLand, lines);
    if (first.mRiver != second.mRiver) {
        lines.emplace_back("Their rivers differ");
    }
    if (first.mRailway != second.mRailway) {
        lines.emplace_back("Their railways differ");
    }
    if (first.mLinesInBorough != second.mLinesInBorough) {
        lines.emplace_back("One of their river and railway lies in a Borough, the other not");
    }
    CompareLists<Passage>("Passages", first.mPassages, second.mPassages, lines);
    if (first.mStation != second.mStation) {
        lines.emplace_back("Their stations differ");
    }
    return lines;
}

} // namespace CityGrammar::Detail
