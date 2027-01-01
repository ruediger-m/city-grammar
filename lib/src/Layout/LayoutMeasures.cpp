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
#include <array>
#include <cstddef>
#include <cstdint>
#include <format>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace CityGrammar::Detail {

namespace {

// The number of OpenLandKinds.
constexpr std::size_t kOpenLandKinds = static_cast<std::size_t>(OpenLandKind::Square) + 1;

// Puts the values of `from` at the end of `to`.
template <typename T>
void Append(std::vector<T>& to, const std::vector<T>& from) {
    to.insert(to.end(), from.begin(), from.end());
}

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
    // Indexed by OpenLandKind.
    std::array<Int128, kOpenLandKinds> mTwiceOpenLandSquareGu = {};
    std::vector<Int128> mTwiceSquareGuOfEachBlock = {};
    // Of each Block of Lots: a Block that an Amenity takes whole is left out.
    std::vector<std::uint32_t> mMainBuildingsOfEachBlock = {};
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
        for (std::size_t kind = 0; kind < kOpenLandKinds; ++kind) {
            mTwiceOpenLandSquareGu[kind] =
                mTwiceOpenLandSquareGu[kind] + other.mTwiceOpenLandSquareGu[kind];
        }
        Append(mTwiceSquareGuOfEachBlock, other.mTwiceSquareGuOfEachBlock);
        Append(mMainBuildingsOfEachBlock, other.mMainBuildingsOfEachBlock);
        Append(mTwiceSquareGuOfEachLot, other.mTwiceSquareGuOfEachLot);
        Append(mBuiltShareOfEachLot, other.mBuiltShareOfEachLot);
        Append(mStoreysOfEachMainBuilding, other.mStoreysOfEachMainBuilding);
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
std::optional<Spread<double>> SquareMetresOf(std::vector<Int128> twiceSquareGuOfEach) noexcept {
    const std::optional<Spread<Int128>> spread = SpreadOf(std::move(twiceSquareGuOfEach));
    if (!spread) {
        return std::nullopt;
    }
    return Spread<double>{.mSmallest = TwiceAreaToSquareMetres(spread->mSmallest),
                          .mMiddle = TwiceAreaToSquareMetres(spread->mMiddle),
                          .mLargest = TwiceAreaToSquareMetres(spread->mLargest)};
}

Measures MeasuresOf(const Sums& sums) noexcept {
    const auto openLand = [&sums](OpenLandKind kind) {
        return LandOf(sums.mTwiceOpenLandSquareGu[static_cast<std::size_t>(kind)],
                      sums.mTwiceAreaSquareGu);
    };
    return {.mMainBuildings = sums.mMainBuildings,
            .mOtherBuildings = sums.mOtherBuildings,
            .mAreaSquareM = TwiceAreaToSquareMetres(sums.mTwiceAreaSquareGu),
            .mStreets = LandOf(sums.mTwiceStreetsSquareGu, sums.mTwiceAreaSquareGu),
            .mBlocks = LandOf(sums.mTwiceBlocksSquareGu, sums.mTwiceAreaSquareGu),
            .mFootprints = LandOf(sums.mTwiceFootprintsSquareGu, sums.mTwiceAreaSquareGu),
            .mGreen = openLand(OpenLandKind::Green),
            .mCourtyards = openLand(OpenLandKind::Courtyard),
            .mPlaygrounds = openLand(OpenLandKind::Playground),
            .mGardens = openLand(OpenLandKind::Garden),
            .mSquares = openLand(OpenLandKind::Square),
            .mBlockSquareM = SquareMetresOf(sums.mTwiceSquareGuOfEachBlock),
            .mMainBuildingsPerBlock = SpreadOf(sums.mMainBuildingsOfEachBlock),
            .mLotSquareM = SquareMetresOf(sums.mTwiceSquareGuOfEachLot),
            .mLotBuiltShare = SpreadOf(sums.mBuiltShareOfEachLot),
            .mMainBuildingStoreys = SpreadOf(sums.mStoreysOfEachMainBuilding)};
}

// The cells of one row of MeasuresTable, label first.
using Row = std::vector<std::string>;

std::string SquareMetresText(double squareM) {
    return std::format("{:.0f}", squareM);
}

std::string ShareText(double share) {
    return std::format("{:.1f}", share * 100.0);
}

std::string CountText(std::int64_t count) {
    return std::format("{}", count);
}

std::string ShareCell(const std::optional<double>& share) {
    return share ? ShareText(*share) : "-";
}

// `smallest/middle/largest`, each part written by `text`, or `-` when the Spread is missing.
template <typename T, typename Text>
std::string SpreadCell(const std::optional<Spread<T>>& spread, Text text) {
    if (!spread) {
        return "-";
    }
    return std::format("{}/{}/{}", text(spread->mSmallest), text(spread->mMiddle),
                       text(spread->mLargest));
}

// A column of MeasuresTable after the label: its header, and how it writes the cell of a row. Each
// header stays next to its cell, so the two can't fall out of order.
struct Column {
    const char* mHeader;
    std::string (*mCell)(const Measures& measures);
};

constexpr std::array<Column, 23> kColumns = {{
    {"Area m2", [](const Measures& m) { return SquareMetresText(m.mAreaSquareM); }},
    {"Streets m2", [](const Measures& m) { return SquareMetresText(m.mStreets.mSquareM); }},
    {"Streets %", [](const Measures& m) { return ShareCell(m.mStreets.mShare); }},
    {"Blocks m2", [](const Measures& m) { return SquareMetresText(m.mBlocks.mSquareM); }},
    {"Blocks %", [](const Measures& m) { return ShareCell(m.mBlocks.mShare); }},
    {"Footprints m2", [](const Measures& m) { return SquareMetresText(m.mFootprints.mSquareM); }},
    {"Footprints %", [](const Measures& m) { return ShareCell(m.mFootprints.mShare); }},
    {"Green m2", [](const Measures& m) { return SquareMetresText(m.mGreen.mSquareM); }},
    {"Green %", [](const Measures& m) { return ShareCell(m.mGreen.mShare); }},
    {"Courtyards m2", [](const Measures& m) { return SquareMetresText(m.mCourtyards.mSquareM); }},
    {"Courtyards %", [](const Measures& m) { return ShareCell(m.mCourtyards.mShare); }},
    {"Playgrounds m2", [](const Measures& m) { return SquareMetresText(m.mPlaygrounds.mSquareM); }},
    {"Playgrounds %", [](const Measures& m) { return ShareCell(m.mPlaygrounds.mShare); }},
    {"Gardens m2", [](const Measures& m) { return SquareMetresText(m.mGardens.mSquareM); }},
    {"Gardens %", [](const Measures& m) { return ShareCell(m.mGardens.mShare); }},
    {"Squares m2", [](const Measures& m) { return SquareMetresText(m.mSquares.mSquareM); }},
    {"Squares %", [](const Measures& m) { return ShareCell(m.mSquares.mShare); }},
    {"Main", [](const Measures& m) { return CountText(m.mMainBuildings); }},
    {"Other", [](const Measures& m) { return CountText(m.mOtherBuildings); }},
    {"Block sizes m2",
     [](const Measures& m) { return SpreadCell(m.mBlockSquareM, SquareMetresText); }},
    {"Lot sizes m2", [](const Measures& m) { return SpreadCell(m.mLotSquareM, SquareMetresText); }},
    {"Lot built %", [](const Measures& m) { return SpreadCell(m.mLotBuiltShare, ShareText); }},
    {"Storeys", [](const Measures& m) { return SpreadCell(m.mMainBuildingStoreys, CountText); }},
}};

Row RowOf(std::string label, const Measures& measures) {
    Row row;
    row.reserve(kColumns.size() + 1);
    row.push_back(std::move(label));
    for (const Column& column : kColumns) {
        row.push_back(column.mCell(measures));
    }
    return row;
}

Row HeaderRow() {
    Row row;
    row.reserve(kColumns.size() + 1);
    row.emplace_back();
    for (const Column& column : kColumns) {
        row.emplace_back(column.mHeader);
    }
    return row;
}

} // namespace

std::string MeasuresTable(const LayoutMeasures& measures) {
    std::vector<Row> rows;
    rows.reserve(measures.mDistricts.size() + 2);
    rows.push_back(HeaderRow());
    for (std::size_t i = 0; i < measures.mDistricts.size(); ++i) {
        rows.push_back(RowOf(std::format("District {}", i), measures.mDistricts[i]));
    }
    rows.push_back(RowOf("Settlement", measures.mSettlement));

    // Widths in bytes, which is right because the text is ASCII.
    std::vector<std::size_t> widths(rows.front().size(), 0);
    for (const Row& row : rows) {
        for (std::size_t column = 0; column < row.size(); ++column) {
            widths[column] = std::max(widths[column], row[column].size());
        }
    }
    std::string table;
    for (const Row& row : rows) {
        // The last cell is right-aligned and never empty, so no line ends in spaces.
        std::string line = std::format("{:<{}}", row.front(), widths.front());
        for (std::size_t column = 1; column < row.size(); ++column) {
            line += std::format("  {:>{}}", row[column], widths[column]);
        }
        table += line;
        table += '\n';
    }
    return table;
}

std::optional<LayoutMeasures> MeasureLayout(const Layout& layout) noexcept {
    std::vector<Sums> districts(layout.mDistricts.size());

    const std::optional<Rings> streetLand = StreetLandOf(layout);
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
    std::vector<std::uint32_t> mainBuildingsOfBlock(layout.mBlocks.size(), 0);
    for (const Footprint& footprint : layout.mFootprints) {
        CITY_GRAMMAR_ASSERT(footprint.mLot < layout.mLots.size(), "A Footprint names its Lot");
        const Lot& lot = layout.mLots[footprint.mLot];
        CITY_GRAMMAR_ASSERT(lot.mBlock < layout.mBlocks.size(), "A Lot names its Block");
        Sums& district = sumsOf(layout.mBlocks[lot.mBlock]);
        if (footprint.mPart == BuildingPart::MainBuilding) {
            ++district.mMainBuildings;
            ++mainBuildingsOfBlock[lot.mBlock];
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
    for (std::size_t i = 0; i < layout.mBlocks.size(); ++i) {
        if (!layout.mBlocks[i].mAmenity.has_value()) {
            sumsOf(layout.mBlocks[i]).mMainBuildingsOfEachBlock.push_back(mainBuildingsOfBlock[i]);
        }
    }
    for (const OpenLand& land : layout.mOpenLand) {
        CITY_GRAMMAR_ASSERT(land.mBlock < layout.mBlocks.size(), "Open land names its Block");
        Int128& sum = sumsOf(layout.mBlocks[land.mBlock])
                          .mTwiceOpenLandSquareGu[static_cast<std::size_t>(land.mKind)];
        sum = sum + TwiceSignedArea(land.mArea);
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
