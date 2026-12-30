#include "Rules/Facts.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace CityGrammar::Detail {

namespace {

constexpr std::array<std::string_view, 4> kRanks = {"village", "small_town", "middle_sized_town",
                                                    "big_city"};
constexpr std::array<std::string_view, 2> kRegions = {"north", "centre_and_south"};
// In the order of Rank and of Region, which RankWord() and RegionWord() index them by.
static_assert(kRanks.size() == static_cast<std::size_t>(Rank::BigCity) + 1);
static_assert(kRegions.size() == static_cast<std::size_t>(Region::CentreAndSouth) + 1);
// In the order of RoofKind.
constexpr std::array<std::string_view, 5> kRoofs = {"flat", "gabled", "hipped", "mansard",
                                                    "steep_to_street"};
constexpr std::array<std::string_view, 3> kWallFaces = {"street", "courtyard", "neighbour"};
// `none` first, so that the names of the Amenities follow in the order of AmenityKind.
constexpr std::array<std::string_view, 15> kAmenityWords = {
    "none",       "green",    "market_square", "church", "town_hall",
    "square",     "school",   "kindergarten",  "park",   "playground",
    "rain_basin", "cemetery", "market_hall",   "court",  "station"};
// `none` first, then in the order of DrawKind of Layout/Layout.hpp.
constexpr std::array<std::string_view, 4> kCutForWords = {"none", "single_house", "semi_detached",
                                                          "small_apartment_building"};

constexpr Fact Everywhere(std::string_view name, FactKind kind,
                          std::span<const std::string_view> words = {}) {
    return {.mName = name,
            .mKind = kind,
            .mWords = words,
            .mEverywhere = true,
            .mInLots = true,
            .mInPlacement = true,
            .mInBuildings = true};
}

// In all three sections, but not for a whole District or Block.
constexpr Fact InEverySection(std::string_view name, FactKind kind) {
    return {.mName = name,
            .mKind = kind,
            .mWords = {},
            .mEverywhere = false,
            .mInLots = true,
            .mInPlacement = true,
            .mInBuildings = true};
}

constexpr Fact InLotsAndPlacement(std::string_view name, FactKind kind) {
    return {.mName = name,
            .mKind = kind,
            .mWords = {},
            .mEverywhere = false,
            .mInLots = true,
            .mInPlacement = true,
            .mInBuildings = false};
}

constexpr Fact InPlacement(std::string_view name, FactKind kind,
                           std::span<const std::string_view> words = {}) {
    return {.mName = name,
            .mKind = kind,
            .mWords = words,
            .mEverywhere = false,
            .mInLots = false,
            .mInPlacement = true,
            .mInBuildings = false};
}

constexpr Fact InBuildings(std::string_view name, FactKind kind,
                           std::span<const std::string_view> words = {}) {
    return {.mName = name,
            .mKind = kind,
            .mWords = words,
            .mEverywhere = false,
            .mInLots = false,
            .mInPlacement = false,
            .mInBuildings = true};
}

constexpr auto kNumber = FactKind::Number;
constexpr auto kYesNo = FactKind::YesNo;
constexpr auto kWords = FactKind::Words;

constexpr std::array kFacts = {
    Everywhere("rank", kWords, kRanks),
    Everywhere("region", kWords, kRegions),
    Everywhere("centre.distance", kNumber),
    // The number of Main Buildings the Phase asks for.
    Everywhere("phase.main_buildings", kNumber),
    // The number of Main Buildings asked for in this Phase and all Phases before it.
    Everywhere("settlement.main_buildings", kNumber),
    InEverySection("street.main", kYesNo),
    InLotsAndPlacement("street.width", kNumber),
    InLotsAndPlacement("block.area", kNumber),
    InLotsAndPlacement("block.depth", kNumber),
    InPlacement("lot.width", kNumber),
    InPlacement("lot.depth", kNumber),
    InPlacement("lot.area", kNumber),
    // 1 is the longest side of the Block, then on around it.
    InPlacement("side.number", kNumber),
    InPlacement("lot.corner", kYesNo),
    InPlacement("block.park", kYesNo),
    InPlacement("street.park", kYesNo),
    // The Amenity the Lot is for, or `none`.
    InPlacement("lot.amenity", kWords, kAmenityWords),
    // What the Draw of the village edge that gave the Lot gave it, or `none`.
    InPlacement("lot.cut_for", kWords, kCutForWords),
    InBuildings("building.storeys", kNumber),
    InBuildings("building.eaves_height", kNumber),
    InBuildings("storey.number", kNumber),
    InBuildings("building.corner", kYesNo),
    InBuildings("storey.top", kYesNo),
    InBuildings("building.roof", kWords, kRoofs),
    InBuildings("building.part", kWords, kBuildingPartWords),
    InBuildings("wall.faces", kWords, kWallFaces),
    // The Amenity the building is for, or `none`.
    InBuildings("building.amenity", kWords, kAmenityWords),
    // The heights that Placement worked out, so that a facade still fits when they change.
    InBuildings("building.base_height", kNumber),
    InBuildings("building.ground_floor_height", kNumber),
    InBuildings("building.storey_height", kNumber),
    // The shorter side of the building.
    InBuildings("building.depth", kNumber),
};

constexpr std::array kShapes = {
    Shape{.mName = "Front", .mInPlacement = true, .mInBuildings = false},
    Shape{.mName = "SideWing", .mInPlacement = true, .mInBuildings = false},
    Shape{.mName = "RearBuilding", .mInPlacement = true, .mInBuildings = false},
    Shape{.mName = "Green", .mInPlacement = true, .mInBuildings = false},
    // Paved.
    Shape{.mName = "Courtyard", .mInPlacement = true, .mInBuildings = false},
    // In Placement a small building, which belongs to the building it touches. In Buildings a
    // part of the facade, in front of its piece of wall.
    Shape{.mName = "Bay", .mInPlacement = true, .mInBuildings = true},
    Shape{.mName = "Garage", .mInPlacement = true, .mInBuildings = false},
    // A wall or a fence with a gate.
    Shape{.mName = "Wall", .mInPlacement = true, .mInBuildings = false},
    // With nave, tower and choir.
    Shape{.mName = "Church", .mInPlacement = true, .mInBuildings = false},
    // A small one in a courtyard, which the rules for the courtyard place, not `amenities`.
    Shape{.mName = "Playground", .mInPlacement = true, .mInBuildings = false},
    // A garden shed.
    Shape{.mName = "Shed", .mInPlacement = true, .mInBuildings = false},
    Shape{.mName = "Window", .mInPlacement = false, .mInBuildings = true},
    Shape{.mName = "Shops", .mInPlacement = false, .mInBuildings = true},
    // A piece of wall or roof with nothing on it.
    Shape{.mName = "Plain", .mInPlacement = false, .mInBuildings = true},
    Shape{.mName = "Door", .mInPlacement = false, .mInBuildings = true},
    // A gate that a cart can pass, to the courtyard or into a barn.
    Shape{.mName = "Gateway", .mInPlacement = false, .mInBuildings = true},
    Shape{.mName = "ShutteredWindow", .mInPlacement = false, .mInBuildings = true},
    // A window in timber framing.
    Shape{.mName = "TimberWindow", .mInPlacement = false, .mInBuildings = true},
    // Timber framing without a window.
    Shape{.mName = "TimberWall", .mInPlacement = false, .mInBuildings = true},
    // A tall window with a balcony in front.
    Shape{.mName = "Balcony", .mInPlacement = false, .mInBuildings = true},
    // A strip that sticks out under the eaves.
    Shape{.mName = "Cornice", .mInPlacement = false, .mInBuildings = true},
    // A flat strip between two storeys.
    Shape{.mName = "Band", .mInPlacement = false, .mInBuildings = true},
    // A small window with a roof of its own, on a roof.
    Shape{.mName = "Dormer", .mInPlacement = false, .mInBuildings = true},
    // Near the ridge.
    Shape{.mName = "Chimney", .mInPlacement = false, .mInBuildings = true},
    // They fill their piece of the roof.
    Shape{.mName = "SolarPanels", .mInPlacement = false, .mInBuildings = true},
    // A bay with a flat roof at the top of its piece, so that a cornice can run on above it.
    Shape{.mName = "FlatBay", .mInPlacement = false, .mInBuildings = true},
};

} // namespace

bool Fact::ExistsIn(Section section) const noexcept {
    switch (section) {
    case Section::Lots:
        return mInLots;
    case Section::Placement:
        return mInPlacement;
    case Section::Buildings:
        return mInBuildings;
    }
    return false;
}

std::span<const Fact> Facts() noexcept {
    return kFacts;
}

const Fact* FindFact(std::string_view name) noexcept {
    for (const Fact& fact : kFacts) {
        if (fact.mName == name) {
            return &fact;
        }
    }
    return nullptr;
}

std::vector<std::string> FactsIn(Section section) noexcept {
    std::vector<std::string> names;
    for (const Fact& fact : kFacts) {
        if (fact.ExistsIn(section)) {
            names.emplace_back(fact.mName);
        }
    }
    return names;
}

std::span<const std::string_view> AmenityNames() noexcept {
    return std::span<const std::string_view>(kAmenityWords).subspan(1);
}

std::span<const std::string_view> CutForWords() noexcept {
    return kCutForWords;
}

std::span<const std::string_view> RoofNames() noexcept {
    return kRoofs;
}

std::string_view RoofName(RoofKind kind) noexcept {
    return RoofNames()[static_cast<std::size_t>(kind)];
}

std::span<const std::string_view> RankWords() noexcept {
    return kRanks;
}

std::string_view RankWord(Rank rank) noexcept {
    return kRanks[static_cast<std::size_t>(rank)];
}

std::optional<Rank> RankOfWord(std::string_view word) noexcept {
    const auto found = std::ranges::find(kRanks, word);
    if (found == kRanks.end()) {
        return std::nullopt;
    }
    return static_cast<Rank>(found - kRanks.begin());
}

std::span<const std::string_view> RegionWords() noexcept {
    return kRegions;
}

std::string_view RegionWord(Region region) noexcept {
    return kRegions[static_cast<std::size_t>(region)];
}

std::optional<RoofKind> FindRoof(std::string_view name) noexcept {
    const auto found = std::ranges::find(kRoofs, name);
    if (found == kRoofs.end()) {
        return std::nullopt;
    }
    return static_cast<RoofKind>(found - kRoofs.begin());
}

bool Shape::ExistsIn(Section section) const noexcept {
    switch (section) {
    case Section::Lots:
        return false;
    case Section::Placement:
        return mInPlacement;
    case Section::Buildings:
        return mInBuildings;
    }
    return false;
}

std::span<const Shape> Shapes() noexcept {
    return kShapes;
}

const Shape* FindShape(std::string_view name) noexcept {
    for (const Shape& shape : kShapes) {
        if (shape.mName == name) {
            return &shape;
        }
    }
    return nullptr;
}

} // namespace CityGrammar::Detail
