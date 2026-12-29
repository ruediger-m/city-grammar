#pragma once

#include "Geometry/Grid.hpp"
#include "Layout/Layout.hpp"
#include "Rules/Facts.hpp"
#include "Rules/RuleFile.hpp"
#include "Rules/TomlInput.hpp"

#include <cstdint>
#include <optional>
#include <span>
#include <string>

// What is at a point on the ground of a Layout, and which lines of the Rule File made it, so that
// the app can show what a person clicked and lead to the rule that placed it (#97). Nothing here
// changes a Layout or rolls anything, and nothing is kept between two calls. Every answer is a
// plain struct without pointers into the Layout or the Rule Files, so that a host can keep it.

namespace CityGrammar::Detail {

/// What is at a point on the ground: each as an index into its list of the Layout, or std::nullopt
/// for nothing. An edge belongs to the area, and holes don't. Where a point lies in two areas of
/// one list, on their shared edge or where they overlap, the one with the lower index wins.
struct WhatIsHere {
    /// The Footprint whose outline holds the point, in Layout::mFootprints.
    std::optional<std::uint32_t> mBuilding = std::nullopt;
    /// The Main Building that mBuilding belongs to, or mBuilding itself when it is one.
    std::optional<std::uint32_t> mMainBuilding = std::nullopt;
    /// The Lot of mBuilding, or else the Lot whose area holds the point.
    std::optional<std::uint32_t> mLot = std::nullopt;
    /// The Block of mLot, or else the Block whose area holds the point.
    std::optional<std::uint32_t> mBlock = std::nullopt;
    /// The District of mBlock, or else the District whose outline holds the point.
    std::optional<std::uint32_t> mDistrict = std::nullopt;
    /// When no building holds the point, the piece of Layout::mOpenLand that does.
    std::optional<std::uint32_t> mOpenLand = std::nullopt;
    /// When no Block holds the point, the street whose centre line is at most half its width away,
    /// the nearest of them, in Layout::mStreets.
    std::optional<std::uint32_t> mStreet = std::nullopt;

    friend bool operator==(const WhatIsHere&, const WhatIsHere&) = default;
};

/// What is at `point` on the ground of `layout`, as WhatIsHere says, exactly (ADR 0001). A point
/// outside everything gives nothing at all, which is no mistake. It looks at each element once, at
/// its rectangle first. Preconditions: `point` and every point of `layout` lie within the grid
/// limit, and every street is at most 2^31 grid units wide on each side.
[[nodiscard]] WhatIsHere FindWhatIsHere(const Layout& layout, const GridPoint& point) noexcept;

/// Where something stands in one of a list of Rule Files.
struct RulePlace {
    /// The position of the Rule File in the list.
    std::uint32_t mRuleFile = 0;
    /// Its line and column there, as Located::mPosition has them.
    FilePosition mPosition = {};

    friend bool operator==(const RulePlace& a, const RulePlace& b) noexcept {
        return a.mRuleFile == b.mRuleFile && a.mPosition.mLine == b.mPosition.mLine &&
               a.mPosition.mColumn == b.mPosition.mColumn;
    }
};

/// What a building is, and where the rules that made it stand.
struct AboutBuilding {
    /// Its storeys above the ground.
    std::int32_t mStoreys = 1;
    /// What part of a group of buildings it is.
    BuildingPart mPart = BuildingPart::MainBuilding;
    /// How it is roofed.
    RoofType mRoof = RoofType::Flat;
    /// The name of the District Kind of its District.
    std::string mDistrictKind = {};
    /// The name of the Era of its District.
    std::string mEra = {};
    /// The index of the Phase that made its District, in Layout::mPhases.
    std::uint32_t mPhase = 0;
    /// The Amenity of its Lot; std::nullopt for an ordinary Lot.
    std::optional<AmenityKind> mAmenity = std::nullopt;
    /// Where the rule that placed it stands, Footprint::mPlacedBy: the text after `do` in the case
    /// that applied, or the plain value. std::nullopt when that rule, its case, its District Kind
    /// or its Era is gone from the Rule Files.
    std::optional<RulePlace> mPlacedBy = std::nullopt;
    /// Where the rule for its storeys stands, Footprint::mStoreysFrom, as mPlacedBy.
    std::optional<RulePlace> mStoreysFrom = std::nullopt;

    friend bool operator==(const AboutBuilding&, const AboutBuilding&) = default;
};

/// What a District is, and where the techniques of its streets and Lots stand.
struct AboutDistrict {
    /// The name of its District Kind.
    std::string mDistrictKind = {};
    /// The name of its Era.
    std::string mEra = {};
    /// The index of the Phase that made it, in Layout::mPhases.
    std::uint32_t mPhase = 0;
    /// Where the word after `technique` of its `streets` stands; std::nullopt when its District
    /// Kind has none, or it, or its Era, is gone from the Rule Files.
    std::optional<RulePlace> mStreets = std::nullopt;
    /// Where the word after `technique` of its `lots` stands, as mStreets.
    std::optional<RulePlace> mLots = std::nullopt;

    friend bool operator==(const AboutDistrict&, const AboutDistrict&) = default;
};

/// What the Footprint at `footprint` of `layout` is, and where in `ruleFiles`, the Rule Files as
/// they are read now, the rules that made it stand. These may differ from the Rule Files that made
/// the Layout: what is gone from them gives no place, and the rest is still answered. The Rule File
/// is the first of the Era of the building's District, and the District Kind is the one that
/// Footprint::mPlacedBy and Footprint::mStoreysFrom name. What that District Kind took over with
/// `based_on` stands where the other District Kind has it. Precondition: `footprint` is an index
/// into Layout::mFootprints, and the indices of `layout` are right.
[[nodiscard]] AboutBuilding DescribeBuilding(const Layout& layout, std::uint32_t footprint,
                                             std::span<const RuleFile> ruleFiles) noexcept;

/// What the District at `district` of `layout` is, and where in `ruleFiles`, the Rule Files as
/// they are read now, the techniques of its streets and its Lots stand, as DescribeBuilding finds
/// them. Precondition: `district` is an index into Layout::mDistricts.
[[nodiscard]] AboutDistrict DescribeDistrict(const Layout& layout, std::uint32_t district,
                                             std::span<const RuleFile> ruleFiles) noexcept;

} // namespace CityGrammar::Detail
