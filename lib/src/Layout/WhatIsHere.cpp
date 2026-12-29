#include "Layout/WhatIsHere.hpp"

#include "Basics/Assert.hpp"
#include "Geometry/Bounds.hpp"
#include "Geometry/Grid.hpp"
#include "Geometry/Int128.hpp"
#include "Geometry/Polygon.hpp"
#include "Layout/Layout.hpp"
#include "Rules/Facts.hpp"
#include "Rules/RuleFile.hpp"
#include "Rules/TomlInput.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string_view>
#include <vector>

namespace CityGrammar::Detail {

namespace {

// The widest a street may be on each side, so that the squares below stay within Int128.
constexpr std::int64_t kWidestHalfStreetGu = std::int64_t{1} << 31;

bool InBounds(const Bounds& bounds, const GridPoint& point) noexcept {
    return point.mEast >= bounds.mWest && point.mEast <= bounds.mEast &&
           point.mNorth >= bounds.mSouth && point.mNorth <= bounds.mNorth;
}

// Whether the rectangle round all rings of an area holds the point. A ring winds around no point
// outside its rectangle.
bool InBoundsOfRings(const Rings& rings, const GridPoint& point) noexcept {
    bool any = false;
    Bounds all{};
    for (const Ring& ring : rings) {
        if (ring.empty()) {
            continue;
        }
        const Bounds bounds = BoundsOf(ring);
        if (!any) {
            all = bounds;
            any = true;
            continue;
        }
        all.mWest = std::min(all.mWest, bounds.mWest);
        all.mSouth = std::min(all.mSouth, bounds.mSouth);
        all.mEast = std::max(all.mEast, bounds.mEast);
        all.mNorth = std::max(all.mNorth, bounds.mNorth);
    }
    return any && InBounds(all, point);
}

// Whether an area of outer rings and holes holds the point, its edges included and its holes not.
// The outer rings don't overlap and each hole lies in one of them, so the point lies in the area
// when it lies inside an odd number of rings.
bool AreaHolds(const Rings& rings, const GridPoint& point) noexcept {
    if (!InBoundsOfRings(rings, point)) {
        return false;
    }
    bool inside = false;
    for (const Ring& ring : rings) {
        switch (Locate(ring, point)) {
        case RingSide::OnEdge:
            return true;
        case RingSide::Inside:
            inside = !inside;
            break;
        case RingSide::Outside:
            break;
        }
    }
    return inside;
}

bool RingHolds(const Ring& ring, const GridPoint& point) noexcept {
    return !ring.empty() && InBounds(BoundsOf(ring), point) &&
           Locate(ring, point) != RingSide::Outside;
}

// The first area of `elements` that holds the point, by `area`, which gives an element's rings.
template <class Element, class AreaOf>
std::optional<std::uint32_t> FirstHolding(const std::vector<Element>& elements,
                                          const GridPoint& point, AreaOf area) noexcept {
    for (std::size_t i = 0; i < elements.size(); ++i) {
        if (AreaHolds(area(elements[i]), point)) {
            return static_cast<std::uint32_t>(i);
        }
    }
    return std::nullopt;
}

// The quotient and remainder of a numerator, at least 0, by a denominator above 0. A long division
// bit by bit, because Int128 has none.
struct Division {
    Int128 mQuotient;
    Int128 mRemainder;
};

Division Divide(const Int128& numerator, const Int128& denominator) noexcept {
    CITY_GRAMMAR_ASSERT(numerator.Sign() >= 0 && denominator.Sign() > 0,
                        "a numerator at least 0 and a denominator above 0");
    constexpr int kWordBits = 64;
    Int128 quotient;
    Int128 remainder;
    for (int bit = (2 * kWordBits) - 1; bit >= 0; --bit) {
        const std::uint64_t word =
            bit >= kWordBits ? static_cast<std::uint64_t>(numerator.High()) : numerator.Low();
        // The remainder stays below the denominator, so doubling it can't overflow.
        const bool set = ((word >> (bit % kWordBits)) & 1U) != 0;
        remainder = remainder + remainder + Int128(set ? 1 : 0);
        quotient = quotient + quotient;
        if (remainder >= denominator) {
            remainder = remainder - denominator;
            quotient = quotient + Int128(1);
        }
    }
    return {.mQuotient = quotient, .mRemainder = remainder};
}

// The square of a distance as a fraction, exactly: mNumerator / mDenominator, with a numerator of
// at most 2^126 and a denominator from 1 to 2^63.
struct SquaredDistance {
    Int128 mNumerator;
    Int128 mDenominator;
};

// Whether `a` is less than `b`. Their whole parts are compared first, then the remainders, whose
// cross products are each below the product of the denominators, at most 2^126.
bool Less(const SquaredDistance& a, const SquaredDistance& b) noexcept {
    const Division first = Divide(a.mNumerator, a.mDenominator);
    const Division second = Divide(b.mNumerator, b.mDenominator);
    if (first.mQuotient != second.mQuotient) {
        return first.mQuotient < second.mQuotient;
    }
    return first.mRemainder * b.mDenominator < second.mRemainder * a.mDenominator;
}

// The square of the distance from `point` to the segment from `from` to `to`, its ends included.
// Each difference is at most 2^31, so each square, the dot product and the squared length are at
// most 2^63, and the cross product is at most 2^63, with a square of at most 2^126.
SquaredDistance ToSegment(const GridPoint& point, const GridPoint& from,
                          const GridPoint& to) noexcept {
    const std::int64_t alongEast = to.mEast - from.mEast;
    const std::int64_t alongNorth = to.mNorth - from.mNorth;
    const std::int64_t pointEast = point.mEast - from.mEast;
    const std::int64_t pointNorth = point.mNorth - from.mNorth;
    const Int128 dot = Multiply(pointEast, alongEast) + Multiply(pointNorth, alongNorth);
    const Int128 squaredLength = Multiply(alongEast, alongEast) + Multiply(alongNorth, alongNorth);
    if (dot.Sign() <= 0 || squaredLength.Sign() == 0) {
        return {.mNumerator = Multiply(pointEast, pointEast) + Multiply(pointNorth, pointNorth),
                .mDenominator = Int128(1)};
    }
    if (dot >= squaredLength) {
        const std::int64_t east = point.mEast - to.mEast;
        const std::int64_t north = point.mNorth - to.mNorth;
        return {.mNumerator = Multiply(east, east) + Multiply(north, north),
                .mDenominator = Int128(1)};
    }
    const Int128 cross = Multiply(alongEast, pointNorth) - Multiply(alongNorth, pointEast);
    return {.mNumerator = cross * cross, .mDenominator = squaredLength};
}

// The square of the distance from `point` to the centre line of `street`, when that is at most half
// its width; std::nullopt when it is farther.
std::optional<SquaredDistance> NearStreet(const Street& street, const GridPoint& point) noexcept {
    const std::int64_t halfGu = street.mHalfWidthGu;
    CITY_GRAMMAR_ASSERT(halfGu >= 0 && halfGu <= kWidestHalfStreetGu,
                        "a street at most 2^31 grid units wide on each side");
    const Path& line = street.mCentreLine;
    if (line.empty() || !InBounds(Grown(BoundsOf(line), halfGu), point)) {
        return std::nullopt;
    }
    // The square of half the width, at most 2^62, times a squared length, at most 2^63, is at most
    // 2^125.
    const Int128 squaredHalf = Multiply(halfGu, halfGu);
    std::optional<SquaredDistance> nearest;
    // A centre line of one point, which a Layout never has, counts as a segment of no length.
    const std::size_t segments = std::max<std::size_t>(line.size() - 1, 1);
    for (std::size_t i = 0; i < segments; ++i) {
        const GridPoint& from = line[i];
        const GridPoint& to = line[std::min(i + 1, line.size() - 1)];
        if (!InBounds(Grown(BoundsOf(std::array{from, to}), halfGu), point)) {
            continue;
        }
        const SquaredDistance distance = ToSegment(point, from, to);
        if (distance.mNumerator > squaredHalf * distance.mDenominator) {
            continue;
        }
        if (!nearest.has_value() || Less(distance, *nearest)) {
            nearest = distance;
        }
    }
    return nearest;
}

// The street nearest the point of those whose centre line is at most half their width away, the
// one with the lower index of two as near.
std::optional<std::uint32_t> NearestStreet(const Layout& layout, const GridPoint& point) noexcept {
    std::optional<std::uint32_t> nearest;
    std::optional<SquaredDistance> nearestDistance;
    for (std::size_t i = 0; i < layout.mStreets.size(); ++i) {
        const std::optional<SquaredDistance> distance = NearStreet(layout.mStreets[i], point);
        if (distance.has_value() &&
            (!nearestDistance.has_value() || Less(*distance, *nearestDistance))) {
            nearest = static_cast<std::uint32_t>(i);
            nearestDistance = distance;
        }
    }
    return nearest;
}

// The first Rule File of `era` in `ruleFiles`, by its position there.
std::optional<std::uint32_t> RuleFileOf(std::span<const RuleFile> ruleFiles,
                                        std::string_view era) noexcept {
    for (std::size_t i = 0; i < ruleFiles.size(); ++i) {
        if (ruleFiles[i].mEra == era) {
            return static_cast<std::uint32_t>(i);
        }
    }
    return std::nullopt;
}

const DistrictKind* KindOf(const RuleFile& file, std::string_view name) noexcept {
    const auto found = std::ranges::find(file.mDistrictKinds, name, &DistrictKind::mName);
    return found != file.mDistrictKinds.end() ? &*found : nullptr;
}

// Where the `do` of case `caseNumber` of `cases` stands, or the plain value, which is one case.
template <class T>
std::optional<FilePosition> PositionOfCase(const Cases<T>& cases,
                                           std::uint32_t caseNumber) noexcept {
    if (caseNumber >= cases.size()) {
        return std::nullopt;
    }
    return cases[caseNumber].mDo.mPosition;
}

// Where the case of the rule that `source` names stands in `file`.
std::optional<FilePosition> PositionOfRule(const RuleFile& file,
                                           const RuleSource& source) noexcept {
    const DistrictKind* kind = KindOf(file, source.mDistrictKind);
    if (kind == nullptr) {
        return std::nullopt;
    }
    if (source.mSection == Section::Lots) {
        // The Lots section has no rules that place a building.
        return std::nullopt;
    }
    // `storeys` is a key, not a rule: the name of a rule starts with a capital letter.
    if (source.mSection == Section::Placement && source.mName == "storeys") {
        return PositionOfCase(kind->mStoreys, source.mCase);
    }
    const std::vector<RuleDefinition>& rules =
        source.mSection == Section::Placement ? kind->mPlacementRules : kind->mBuildingsRules;
    const auto rule = std::ranges::find(rules, source.mName, &RuleDefinition::mName);
    if (rule == rules.end()) {
        return std::nullopt;
    }
    return PositionOfCase(rule->mCases, source.mCase);
}

// `position` in the Rule File at `ruleFile`, or nothing.
std::optional<RulePlace> InFile(std::uint32_t ruleFile,
                                const std::optional<FilePosition>& position) noexcept {
    if (!position.has_value()) {
        return std::nullopt;
    }
    return RulePlace{.mRuleFile = ruleFile, .mPosition = *position};
}

// Where the word after `technique` of `technique` stands, in its first case.
std::optional<FilePosition>
PositionOfTechnique(const std::optional<Technique>& technique) noexcept {
    const Cases<Value>* cases = CasesOf(technique, "technique");
    if (cases == nullptr) {
        return std::nullopt;
    }
    return PositionOfCase(*cases, 0);
}

} // namespace

WhatIsHere FindWhatIsHere(const Layout& layout, const GridPoint& point) noexcept {
    CITY_GRAMMAR_ASSERT(IsWithinGridLimit(point), "the point lies within the grid limit");
    WhatIsHere here;
    for (std::size_t i = 0; i < layout.mFootprints.size(); ++i) {
        const Footprint& footprint = layout.mFootprints[i];
        if (RingHolds(footprint.mOutline, point)) {
            here.mBuilding = static_cast<std::uint32_t>(i);
            here.mMainBuilding = footprint.mMainBuilding.value_or(static_cast<std::uint32_t>(i));
            here.mLot = footprint.mLot;
            break;
        }
    }
    if (!here.mLot.has_value()) {
        here.mLot = FirstHolding(layout.mLots, point,
                                 [](const Lot& lot) -> const Rings& { return lot.mArea; });
    }
    if (here.mLot.has_value()) {
        CITY_GRAMMAR_ASSERT(*here.mLot < layout.mLots.size(), "the Lot exists");
        here.mBlock = layout.mLots[*here.mLot].mBlock;
    } else {
        here.mBlock = FirstHolding(layout.mBlocks, point,
                                   [](const Block& block) -> const Rings& { return block.mArea; });
    }
    if (here.mBlock.has_value()) {
        CITY_GRAMMAR_ASSERT(*here.mBlock < layout.mBlocks.size(), "the Block exists");
        here.mDistrict = layout.mBlocks[*here.mBlock].mDistrict;
    } else {
        here.mDistrict =
            FirstHolding(layout.mDistricts, point, [](const District& district) -> const Rings& {
                return district.mOutline;
            });
        here.mStreet = NearestStreet(layout, point);
    }
    if (!here.mBuilding.has_value()) {
        here.mOpenLand =
            FirstHolding(layout.mOpenLand, point,
                         [](const OpenLand& land) -> const Rings& { return land.mArea; });
    }
    return here;
}

AboutBuilding DescribeBuilding(const Layout& layout, std::uint32_t footprint,
                               std::span<const RuleFile> ruleFiles) noexcept {
    CITY_GRAMMAR_ASSERT(footprint < layout.mFootprints.size(), "the Footprint exists");
    const Footprint& building = layout.mFootprints[footprint];
    CITY_GRAMMAR_ASSERT(building.mLot < layout.mLots.size(), "its Lot exists");
    const Lot& lot = layout.mLots[building.mLot];
    CITY_GRAMMAR_ASSERT(lot.mBlock < layout.mBlocks.size(), "its Block exists");
    const std::uint32_t districtIndex = layout.mBlocks[lot.mBlock].mDistrict;
    CITY_GRAMMAR_ASSERT(districtIndex < layout.mDistricts.size(), "its District exists");
    const District& district = layout.mDistricts[districtIndex];
    AboutBuilding about{.mStoreys = building.mStoreys,
                        .mPart = building.mPart,
                        .mRoof = building.mRoofType,
                        .mDistrictKind = district.mDistrictKind,
                        .mEra = district.mEra,
                        .mPhase = district.mPhase,
                        .mAmenity = lot.mAmenity};
    if (const std::optional<std::uint32_t> file = RuleFileOf(ruleFiles, district.mEra)) {
        about.mPlacedBy = InFile(*file, PositionOfRule(ruleFiles[*file], building.mPlacedBy));
        about.mStoreysFrom = InFile(*file, PositionOfRule(ruleFiles[*file], building.mStoreysFrom));
    }
    return about;
}

AboutDistrict DescribeDistrict(const Layout& layout, std::uint32_t district,
                               std::span<const RuleFile> ruleFiles) noexcept {
    CITY_GRAMMAR_ASSERT(district < layout.mDistricts.size(), "the District exists");
    const District& described = layout.mDistricts[district];
    AboutDistrict about{.mDistrictKind = described.mDistrictKind,
                        .mEra = described.mEra,
                        .mPhase = described.mPhase};
    const std::optional<std::uint32_t> file = RuleFileOf(ruleFiles, described.mEra);
    if (!file.has_value()) {
        return about;
    }
    const DistrictKind* kind = KindOf(ruleFiles[*file], described.mDistrictKind);
    if (kind == nullptr) {
        return about;
    }
    about.mStreets = InFile(*file, PositionOfTechnique(kind->mStreets));
    about.mLots = InFile(*file, PositionOfTechnique(kind->mLots));
    return about;
}

} // namespace CityGrammar::Detail
