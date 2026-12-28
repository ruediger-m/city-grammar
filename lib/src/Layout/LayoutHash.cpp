#include "Layout/LayoutHash.hpp"

#include "Basics/Hash.hpp"
#include "Geometry/Grid.hpp"
#include "Layout/Layout.hpp"

#include <bit>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <type_traits>
#include <variant>
#include <vector>

namespace CityGrammar::Detail {

namespace {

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
    void Add(const std::variant<double, std::string>& value) noexcept {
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
    return hasher.Finish();
}

} // namespace CityGrammar::Detail
