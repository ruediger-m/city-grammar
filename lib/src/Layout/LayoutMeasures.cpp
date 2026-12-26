#include "Layout/LayoutMeasures.hpp"

#include "Basics/Assert.hpp"
#include "Geometry/Clipper.hpp"
#include "Geometry/Grid.hpp"
#include "Geometry/Int128.hpp"
#include "Geometry/Polygon.hpp"
#include "Layout/Layout.hpp"
#include "Layout/StreetLand.hpp"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <vector>

namespace CityGrammar::Detail {

namespace {

// What a District, or the Settlement, holds, with areas as exact sums of twice square grid units.
// Bounds: every area lies within the grid, at most (2^31)^2 = 2^62 square grid units, so a sum of
// 2^63 twice such areas still stays within 2^127: far more elements than a Layout can hold.
struct Sums {
    std::uint32_t mMainBuildings = 0;
    std::uint32_t mOtherBuildings = 0;
    Int128 mTwiceAreaSquareGu = {};
    Int128 mTwiceStreetsSquareGu = {};
    Int128 mTwiceBlocksSquareGu = {};
    Int128 mTwiceFootprintsSquareGu = {};

    void Add(const Sums& other) noexcept {
        mMainBuildings += other.mMainBuildings;
        mOtherBuildings += other.mOtherBuildings;
        mTwiceAreaSquareGu = mTwiceAreaSquareGu + other.mTwiceAreaSquareGu;
        mTwiceStreetsSquareGu = mTwiceStreetsSquareGu + other.mTwiceStreetsSquareGu;
        mTwiceBlocksSquareGu = mTwiceBlocksSquareGu + other.mTwiceBlocksSquareGu;
        mTwiceFootprintsSquareGu = mTwiceFootprintsSquareGu + other.mTwiceFootprintsSquareGu;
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

Measures MeasuresOf(const Sums& sums) noexcept {
    return {.mMainBuildings = sums.mMainBuildings,
            .mOtherBuildings = sums.mOtherBuildings,
            .mAreaSquareM = TwiceAreaToSquareMetres(sums.mTwiceAreaSquareGu),
            .mStreets = LandOf(sums.mTwiceStreetsSquareGu, sums.mTwiceAreaSquareGu),
            .mBlocks = LandOf(sums.mTwiceBlocksSquareGu, sums.mTwiceAreaSquareGu),
            .mFootprints = LandOf(sums.mTwiceFootprintsSquareGu, sums.mTwiceAreaSquareGu)};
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
    for (const Block& block : layout.mBlocks) {
        CITY_GRAMMAR_ASSERT(block.mDistrict < districts.size(), "A Block names its District");
        Sums& district = districts[block.mDistrict];
        district.mTwiceBlocksSquareGu =
            district.mTwiceBlocksSquareGu + TwiceSignedArea(block.mArea);
    }
    for (const Footprint& footprint : layout.mFootprints) {
        CITY_GRAMMAR_ASSERT(footprint.mLot < layout.mLots.size(), "A Footprint names its Lot");
        const Lot& lot = layout.mLots[footprint.mLot];
        CITY_GRAMMAR_ASSERT(lot.mBlock < layout.mBlocks.size(), "A Lot names its Block");
        const Block& block = layout.mBlocks[lot.mBlock];
        CITY_GRAMMAR_ASSERT(block.mDistrict < districts.size(), "A Block names its District");
        Sums& district = districts[block.mDistrict];
        if (footprint.mIsMainBuilding) {
            ++district.mMainBuildings;
        } else {
            ++district.mOtherBuildings;
        }
        const std::span<const Ring> outline(&footprint.mOutline, 1);
        district.mTwiceFootprintsSquareGu =
            district.mTwiceFootprintsSquareGu + TwiceSignedArea(outline);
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
