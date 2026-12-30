#pragma once

#include <CityGrammar/Plan.hpp>
#include <CityGrammar/Result.hpp>
#include <CityGrammar/Settlement.hpp>

#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

// What is at a point on the ground of a Settlement, what a building or a District is, and which
// lines of the Rule Files made it, so that a host can show what a person clicked and lead to the
// rule that placed it (#97). Nothing here changes a Settlement, and nothing is kept between two
// calls, so every function may be called from several threads at once with the same Settlement.
// Every answer is a plain struct with values of its own, without pointers into the Settlement or
// the texts, so that a host can keep it.

namespace CityGrammar {

/// What is at a point on the ground of a Settlement: each as its number, counted from 0, or
/// std::nullopt for nothing. An edge belongs to the area, and holes don't. Where a point lies in
/// two areas of one kind, on their shared edge or where they overlap, the one with the lower number
/// wins.
struct WhatIsHere {
    /// The building whose outline holds the point, which DescribeBuilding takes.
    std::optional<std::uint32_t> mBuilding = std::nullopt;
    /// The Main Building that mBuilding belongs to, or mBuilding itself when it is one.
    std::optional<std::uint32_t> mMainBuilding = std::nullopt;
    /// The Lot of mBuilding, or else the Lot whose area holds the point.
    std::optional<std::uint32_t> mLot = std::nullopt;
    /// The Block of mLot, or else the Block whose area holds the point.
    std::optional<std::uint32_t> mBlock = std::nullopt;
    /// The District of mBlock, or else the District whose outline holds the point, which
    /// DescribeDistrict takes.
    std::optional<std::uint32_t> mDistrict = std::nullopt;
    /// When no building holds the point, the piece of open land that does.
    std::optional<std::uint32_t> mOpenLand = std::nullopt;
    /// When no Block holds the point, the street whose centre line is at most half its width away,
    /// the nearest of them.
    std::optional<std::uint32_t> mStreet = std::nullopt;

    friend bool operator==(const WhatIsHere&, const WhatIsHere&) = default;
};

/// What is at `point`, in metres east and north of the origin, on the ground of `settlement`, as
/// WhatIsHere says. The point is rounded to the grid of the Settlement, 1/1024 m. A point outside
/// everything, one too far away for the grid, about 1,000 km, and one that isn't finite give
/// nothing at all, which is no mistake. Precondition: `settlement` was not moved from.
[[nodiscard]] WhatIsHere FindWhatIsHere(const Settlement& settlement, Point point) noexcept;

/// Where something stands in one of a list of texts of Rule Files.
struct RulePlace {
    /// The position of the text in the list, counted from 0.
    std::uint32_t mRuleFile = 0;
    /// The line in the text, counted from 1.
    std::int32_t mLine = 0;
    /// The column in the line, counted from 1 in characters.
    std::int32_t mColumn = 0;

    friend bool operator==(const RulePlace&, const RulePlace&) = default;
};

/// What a building is, and where the rules that made it stand.
struct AboutBuilding {
    /// Its storeys above the ground.
    std::int32_t mStoreys = 1;
    /// What part of a group of buildings it is, as a word of `building.part`, such as
    /// "main_building" or "side_wing".
    std::string mPart = {};
    /// How it is roofed, as a word of `roof`, such as "gabled".
    std::string mRoof = {};
    /// The name of the District Kind of its District.
    std::string mDistrictKind = {};
    /// The name of the Era of its District.
    std::string mEra = {};
    /// The Phase that made its District, counted from 0, as Settlement::Phases() lists them.
    std::uint32_t mPhase = 0;
    /// The Amenity of its Lot, as a word of `lot.amenity`, such as "church"; std::nullopt for an
    /// ordinary Lot.
    std::optional<std::string> mAmenity = std::nullopt;
    /// Its outline on the ground in metres east and north, counter-clockwise, its last point
    /// joining its first, which isn't repeated.
    std::vector<Point> mOutline = {};
    /// Where the rule that placed it stands: the text after `do` in the case that applied, or the
    /// plain value. std::nullopt when that rule, its case, its District Kind or its Era is gone
    /// from the Rule Files.
    std::optional<RulePlace> mPlacedBy = std::nullopt;
    /// Where the rule for its storeys stands, as mPlacedBy. A building that no rule for storeys
    /// gave them leads to the rule that placed it.
    std::optional<RulePlace> mStoreysFrom = std::nullopt;

    friend bool operator==(const AboutBuilding&, const AboutBuilding&) = default;
};

/// What a District is, and where the techniques of its streets and Lots stand.
struct AboutDistrict {
    /// The name of its District Kind.
    std::string mDistrictKind = {};
    /// The name of its Era.
    std::string mEra = {};
    /// The Phase that made it, counted from 0, as Settlement::Phases() lists them.
    std::uint32_t mPhase = 0;
    /// Its outline on the ground in metres east and north: an outer ring, then any holes, each as
    /// AboutBuilding::mOutline is.
    std::vector<std::vector<Point>> mOutline = {};
    /// Where the word after `technique` of its `streets` stands; std::nullopt when its District
    /// Kind has none, or it, or its Era, is gone from the Rule Files.
    std::optional<RulePlace> mStreets = std::nullopt;
    /// Where the word after `technique` of its `lots` stands, as mStreets.
    std::optional<RulePlace> mLots = std::nullopt;

    friend bool operator==(const AboutDistrict&, const AboutDistrict&) = default;
};

/// What the building `building` of `settlement` is, its number as WhatIsHere gives it, and where in
/// `ruleFiles`, the texts of the Rule Files as they are now, the rules that made it stand. These
/// may differ from the Rule Files that made the Settlement: what is gone from them gives no place,
/// and the rest is still answered. The rules are looked up in the first text of the Era of the
/// building's District. What a District Kind took over with `based_on` stands where the other
/// District Kind has it. It reads every text at each call, and keeps nothing.
///
/// Returns ErrorCode::OutOfRange when `building` names no building of `settlement`, such as one
/// that a host asks about late, after the Settlement it clicked was replaced. Returns the error of
/// the first text with a mistake, ErrorCode::RuleFileInvalid with its line, column and key path,
/// and a message that names the text by its place in `ruleFiles`, counted from 0. Preconditions:
/// `settlement` was not moved from, and the texts stay valid until it returns.
[[nodiscard]] Result<AboutBuilding>
DescribeBuilding(const Settlement& settlement, std::uint32_t building,
                 std::span<const std::string_view> ruleFiles) noexcept;

/// What the District `district` of `settlement` is, its number as WhatIsHere gives it, and where in
/// `ruleFiles` the techniques of its streets and its Lots stand, as DescribeBuilding finds them.
///
/// Returns ErrorCode::OutOfRange when `district` names no District of `settlement`, and the error
/// of the first text with a mistake, as DescribeBuilding does. Preconditions as DescribeBuilding's.
[[nodiscard]] Result<AboutDistrict>
DescribeDistrict(const Settlement& settlement, std::uint32_t district,
                 std::span<const std::string_view> ruleFiles) noexcept;

} // namespace CityGrammar
