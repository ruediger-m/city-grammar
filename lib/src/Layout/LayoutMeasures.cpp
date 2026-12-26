#include "Layout/LayoutMeasures.hpp"

#include "Basics/Assert.hpp"
#include "Geometry/Clipper.hpp"
#include "Geometry/Grid.hpp"
#include "Geometry/Int128.hpp"
#include "Geometry/Polygon.hpp"
#include "Geometry/Rings.hpp"
#include "Layout/Layout.hpp"
#include "Layout/StreetLand.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <utility>
#include <vector>

namespace CityGrammar::Detail {

namespace {

// What a District, or the Settlement, holds, with areas as exact sums of twice square grid units,
// and the values its Spreads are taken from. Bounds: every area lies within the grid, at most
// (2^31)^2 = 2^62 square grid units, so a sum of 2^63 twice such areas still stays within 2^127:
// far more elements than a Layout can hold.
struct Sums {
    std::uint32_t mMainBuildings = 0;
    std::uint32_t mOtherBuildings = 0;
    Int128 mTwiceAreaSquareGu = {};
    Int128 mTwiceStreetsSquareGu = {};
    Int128 mTwiceBlocksSquareGu = {};
    Int128 mTwiceFootprintsSquareGu = {};
    std::vector<Int128> mTwiceSquareGuOfEachBlock = {};
    std::vector<Int128> mTwiceSquareGuOfEachLot = {};
    std::vector<double> mBuiltShareOfEachLot = {};
    std::vector<std::int32_t> mStoreysOfEachMainBuilding = {};

    // The Settlement takes the values of all Districts together, not their Spreads.
    void Add(const Sums& other) noexcept {
        mMainBuildings += other.mMainBuildings;
        mOtherBuildings += other.mOtherBuildings;
        mTwiceAreaSquareGu = mTwiceAreaSquareGu + other.mTwiceAreaSquareGu;
        mTwiceStreetsSquareGu = mTwiceStreetsSquareGu + other.mTwiceStreetsSquareGu;
        mTwiceBlocksSquareGu = mTwiceBlocksSquareGu + other.mTwiceBlocksSquareGu;
        mTwiceFootprintsSquareGu = mTwiceFootprintsSquareGu + other.mTwiceFootprintsSquareGu;
        mTwiceSquareGuOfEachBlock.insert(mTwiceSquareGuOfEachBlock.end(),
                                         other.mTwiceSquareGuOfEachBlock.begin(),
                                         other.mTwiceSquareGuOfEachBlock.end());
        mTwiceSquareGuOfEachLot.insert(mTwiceSquareGuOfEachLot.end(),
                                       other.mTwiceSquareGuOfEachLot.begin(),
                                       other.mTwiceSquareGuOfEachLot.end());
        mBuiltShareOfEachLot.insert(mBuiltShareOfEachLot.end(), other.mBuiltShareOfEachLot.begin(),
                                    other.mBuiltShareOfEachLot.end());
        mStoreysOfEachMainBuilding.insert(mStoreysOfEachMainBuilding.end(),
                                          other.mStoreysOfEachMainBuilding.begin(),
                                          other.mStoreysOfEachMainBuilding.end());
    }
};

// The land as square metres and as a share of the area, both from the exact sums. The quotient
// of two doubles is the same on every system (ADR 0001).
Land LandOf(const Int128& twiceLandSquareGu, const Int128& twiceAreaSquareGu) noexcept {
    Land land{.mSquareM = TwiceAreaToSquareMetres(twiceLandSquareGu)};
    if (twiceAreaSquareGu.Sign() != 0) {
        land.mShare = ToDouble(twiceLandSquareGu) / ToDouble(twiceAreaSquareGu);
    }
    return land;
}

// The smallest, middle and largest of `values`, or std::nullopt when there are none. Ties need no
// tie-breaker, since only the values are kept, and doubles compare the same on every system
// (ADR 0001).
template <typename T>
std::optional<Spread<T>> SpreadOf(std::vector<T> values) noexcept {
    if (values.empty()) {
        return std::nullopt;
    }
    std::ranges::sort(values);
    return Spread<T>{.mSmallest = values.front(),
                     .mMiddle = values[(values.size() - 1) / 2],
                     .mLargest = values.back()};
}

// The Spread of exact areas, turned into square metres only now.
std::optional<Spread<double>> SquareMetresOf(std::vector<Int128> twiceAreasSquareGu) noexcept {
    const std::optional<Spread<Int128>> spread = SpreadOf(std::move(twiceAreasSquareGu));
    if (!spread) {
        return std::nullopt;
    }
    return Spread<double>{.mSmallest = TwiceAreaToSquareMetres(spread->mSmallest),
                          .mMiddle = TwiceAreaToSquareMetres(spread->mMiddle),
                          .mLargest = TwiceAreaToSquareMetres(spread->mLargest)};
}

Measures MeasuresOf(const Sums& sums) noexcept {
    return {.mMainBuildings = sums.mMainBuildings,
            .mOtherBuildings = sums.mOtherBuildings,
            .mAreaSquareM = TwiceAreaToSquareMetres(sums.mTwiceAreaSquareGu),
            .mStreets = LandOf(sums.mTwiceStreetsSquareGu, sums.mTwiceAreaSquareGu),
            .mBlocks = LandOf(sums.mTwiceBlocksSquareGu, sums.mTwiceAreaSquareGu),
            .mFootprints = LandOf(sums.mTwiceFootprintsSquareGu, sums.mTwiceAreaSquareGu),
            .mBlockSquareM = SquareMetresOf(sums.mTwiceSquareGuOfEachBlock),
            .mLotSquareM = SquareMetresOf(sums.mTwiceSquareGuOfEachLot),
            .mLotBuiltShare = SpreadOf(sums.mBuiltShareOfEachLot),
            .mMainBuildingStoreys = SpreadOf(sums.mStoreysOfEachMainBuilding)};
}

} // namespace

std::optional<LayoutMeasures> MeasureLayout(const Layout& layout) noexcept {
    std::vector<Sums> districts(layout.mDistricts.size());

    const std::optional<Rings> streetLand = StreetLand(layout.mStreets);
    if (!streetLand) {
        return std::nullopt;
    }
    for (std::size_t i = 0; i < layout.mDistricts.size(); ++i) {
        const Rings& outline = layout.mDistricts[i].mOutline;
        districts[i].mTwiceAreaSquareGu = TwiceSignedArea(outline);
        // Where a street runs along the border of two Districts, each gets the part inside its own
        // outline.
        const std::optional<Rings> streetsInside =
            Boolean(BooleanOperation::Intersection, *streetLand, outline);
        if (!streetsInside) {
            return std::nullopt;
        }
        districts[i].mTwiceStreetsSquareGu = TwiceSignedArea(*streetsInside);
    }

    // Through the indices, which CheckLayout has found in range.
    const auto sumsOf = [&districts](const Block& block) -> Sums& {
        CITY_GRAMMAR_ASSERT(block.mDistrict < districts.size(), "A Block names its District");
        return districts[block.mDistrict];
    };
    for (const Block& block : layout.mBlocks) {
        Sums& district = sumsOf(block);
        const Int128 twiceBlockSquareGu = TwiceSignedArea(block.mArea);
        district.mTwiceBlocksSquareGu = district.mTwiceBlocksSquareGu + twiceBlockSquareGu;
        district.mTwiceSquareGuOfEachBlock.push_back(twiceBlockSquareGu);
    }
    std::vector<Int128> twiceBuiltSquareGu(layout.mLots.size());
    for (const Footprint& footprint : layout.mFootprints) {
        CITY_GRAMMAR_ASSERT(footprint.mLot < layout.mLots.size(), "A Footprint names its Lot");
        const Lot& lot = layout.mLots[footprint.mLot];
        CITY_GRAMMAR_ASSERT(lot.mBlock < layout.mBlocks.size(), "A Lot names its Block");
        Sums& district = sumsOf(layout.mBlocks[lot.mBlock]);
        if (footprint.mIsMainBuilding) {
            ++district.mMainBuildings;
            district.mStoreysOfEachMainBuilding.push_back(footprint.mStoreys);
        } else {
            ++district.mOtherBuildings;
        }
        const Int128 twiceFootprintSquareGu = TwiceSignedArea(footprint.mOutline);
        district.mTwiceFootprintsSquareGu =
            district.mTwiceFootprintsSquareGu + twiceFootprintSquareGu;
        twiceBuiltSquareGu[footprint.mLot] =
            twiceBuiltSquareGu[footprint.mLot] + twiceFootprintSquareGu;
    }
    for (std::size_t i = 0; i < layout.mLots.size(); ++i) {
        const Lot& lot = layout.mLots[i];
        CITY_GRAMMAR_ASSERT(lot.mBlock < layout.mBlocks.size(), "A Lot names its Block");
        Sums& district = sumsOf(layout.mBlocks[lot.mBlock]);
        const Int128 twiceLotSquareGu = TwiceSignedArea(lot.mArea);
        // CheckLayout finds every Lot along a street, so with land. A Lot without Footprints has
        // the share 0: a value, not a missing one.
        CITY_GRAMMAR_ASSERT(twiceLotSquareGu.Sign() > 0, "A Lot has an area");
        district.mTwiceSquareGuOfEachLot.push_back(twiceLotSquareGu);
        district.mBuiltShareOfEachLot.push_back(ToDouble(twiceBuiltSquareGu[i]) /
                                                ToDouble(twiceLotSquareGu));
    }

    LayoutMeasures measures;
    measures.mDistricts.reserve(districts.size());
    Sums settlement;
    for (const Sums& district : districts) {
        measures.mDistricts.push_back(MeasuresOf(district));
        settlement.Add(district);
    }
    measures.mSettlement = MeasuresOf(settlement);
    return measures;
}

} // namespace CityGrammar::Detail
