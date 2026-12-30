#pragma once

#include <CityGrammar/SettlementSettings.hpp>

#include <array>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

// The facts that the rules of a Rule File can ask about, the shapes their rules end in, and the
// names of the Amenities. They are tables in the code, because each new kind of rule adds to them.

namespace CityGrammar::Detail {

/// A section of a Rule File: the step whose rules it holds.
enum class Section : std::uint8_t {
    /// How Blocks are cut into Lots.
    Lots,
    /// Where the buildings and the open land go on a Lot.
    Placement,
    /// How each building looks.
    Buildings,
};

/// What values a fact takes.
enum class FactKind : std::uint8_t {
    /// A number, a length in metres or an area in square metres where it is one.
    Number,
    /// Yes or no.
    YesNo,
    /// One of the words of Fact::mWords.
    Words,
};

/// A fact about the place a rule is applied to, such as the width of the street.
struct Fact {
    /// Its name in the notation, such as "street.width".
    std::string_view mName;
    /// What values it takes.
    FactKind mKind;
    /// The words it can be, for FactKind::Words, and empty otherwise.
    std::span<const std::string_view> mWords;
    /// Whether it exists everywhere: for a whole District or Block too, not only at one place in
    /// it. Such a fact exists in all three sections. `street.main` exists in all three as well, but
    /// not everywhere, because a District and a Block have several streets.
    bool mEverywhere;
    /// Whether it exists in Section::Lots.
    bool mInLots;
    /// Whether it exists in Section::Placement.
    bool mInPlacement;
    /// Whether it exists in Section::Buildings.
    bool mInBuildings;

    /// Whether the fact exists in `section`.
    [[nodiscard]] bool ExistsIn(Section section) const noexcept;
};

/// Every fact, each once.
[[nodiscard]] std::span<const Fact> Facts() noexcept;

/// The fact called `name`, or null when there is none.
[[nodiscard]] const Fact* FindFact(std::string_view name) noexcept;

/// The names of the facts that exist in `section`, in the order of Facts().
[[nodiscard]] std::vector<std::string> FactsIn(Section section) noexcept;

/// Which Amenity something is, in the order of AmenityNames().
enum class AmenityKind : std::uint8_t {
    /// `green`
    Green,
    /// `market_square`
    MarketSquare,
    /// `church`
    Church,
    /// `town_hall`
    TownHall,
    /// `square`
    Square,
    /// `school`
    School,
    /// `kindergarten`
    Kindergarten,
    /// `park`
    Park,
    /// `playground`
    Playground,
    /// `rain_basin`
    RainBasin,
    /// `cemetery`
    Cemetery,
    /// `market_hall`
    MarketHall,
    /// `court`
    Court,
    /// `station`
    Station,
};

/// The names of the Amenities in a Rule File, such as "market_square", in the order of
/// AmenityKind. The facts `lot.amenity` and `building.amenity` are one of them or `none`.
[[nodiscard]] std::span<const std::string_view> AmenityNames() noexcept;

/// The words of the fact `lot.cut_for`: "none", then what a Draw of the village edge gives, in the
/// order of DrawKind in Layout/Layout.hpp, so that Placement takes the word of a DrawKind at its
/// index plus 1.
[[nodiscard]] std::span<const std::string_view> CutForWords() noexcept;

/// Which roof a building gets, in the order of RoofNames(). The Layout keeps it as its own
/// RoofType.
enum class RoofKind : std::uint8_t {
    /// `flat`
    Flat,
    /// `gabled`: slopes on two sides, with vertical gables.
    Gabled,
    /// `hipped`: slopes on all sides.
    Hipped,
    /// `mansard`: steep below and flatter above.
    Mansard,
    /// `steep_to_street`: steep at the street, nearly flat behind.
    SteepToStreet,
};

/// The names of the roofs in a Rule File, such as "gabled", in the order of RoofKind. The fact
/// `building.roof` is one of them.
[[nodiscard]] std::span<const std::string_view> RoofNames() noexcept;

/// The name of the roof `kind` in a Rule File, such as "gabled".
[[nodiscard]] std::string_view RoofName(RoofKind kind) noexcept;

/// The words of the fact `building.part`, in the order of the Layout's BuildingPart, which
/// PartWord() indexes them by. They are in the header so that Layout/FootprintKinds.cpp can check
/// at compile time that each part has one.
inline constexpr std::array<std::string_view, 6> kBuildingPartWords = {
    "main_building", "side_wing", "rear_building", "garage", "shed", "bay"};

/// The words of the fact `rank`, such as "small_town", in the order of Rank.
[[nodiscard]] std::span<const std::string_view> RankWords() noexcept;

/// The word of the fact `rank` for `rank`, such as "small_town".
[[nodiscard]] std::string_view RankWord(Rank rank) noexcept;

/// The Rank whose word of the fact `rank` is `word`, such as Rank::SmallTown for "small_town", or
/// std::nullopt for a word that is none of them.
[[nodiscard]] std::optional<Rank> RankOfWord(std::string_view word) noexcept;

/// The words of the fact `region`, such as "north", in the order of Region.
[[nodiscard]] std::span<const std::string_view> RegionWords() noexcept;

/// The word of the fact `region` for `region`, such as "north".
[[nodiscard]] std::string_view RegionWord(Region region) noexcept;

/// The roof called `name` in a Rule File, or none when no roof is called so.
[[nodiscard]] std::optional<RoofKind> FindRoof(std::string_view name) noexcept;

/// A shape that a rule can end in, which the program knows how to build.
struct Shape {
    /// Its name in the notation, such as "Front".
    std::string_view mName;
    /// Whether the rules of Section::Placement can end in it.
    bool mInPlacement;
    /// Whether the rules of Section::Buildings can end in it. Only `Bay` is in both sections, with
    /// a meaning in each: a small building in Placement, a part of a facade in Buildings.
    bool mInBuildings;

    /// Whether the rules of `section` can end in it.
    [[nodiscard]] bool ExistsIn(Section section) const noexcept;
};

/// Every shape, each once.
[[nodiscard]] std::span<const Shape> Shapes() noexcept;

/// The shape called `name`, or null when there is none.
[[nodiscard]] const Shape* FindShape(std::string_view name) noexcept;

} // namespace CityGrammar::Detail
