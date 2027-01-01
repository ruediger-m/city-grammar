#pragma once

#include "Geometry/Grid.hpp"
#include "Growth/Directions.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string_view>
#include <vector>

// The forms of the Centre of a village and the Main Streets that leave it, sketched at one size,
// before Growth adds them and the Centre's Amenities to the Layout. The method follows the
// prototype of the Pre-industrial plan; every random value comes from Hash(seed, StreamId::Growth,
// Phase, GrowthRoll, ...) (ADR 0001).

namespace CityGrammar::Detail {

/// The form of the Centre, which the `centre` of a District Kind's `streets` gives.
enum class CentreForm : std::uint8_t {
    /// `green`: the road forks, runs round a long green with a pond, and joins again.
    Green,
    /// `road`: one road, which widens at the church.
    Road,
    /// `crossing`: Main Streets that meet at the church.
    Crossing,
    /// `market`: a crooked market square at the Centre, with Main Streets round it and leaving it.
    Market,
};

/// The form called `word` in a Rule File, or none when no form that Growth builds is called so.
[[nodiscard]] std::optional<CentreForm> FindCentreForm(std::string_view word) noexcept;

/// The questions that Growth rolls, each a word of Hash(seed, StreamId::Growth, Phase, question,
/// ...). The list is append-only: a new question goes at the end, and none is reused or
/// renumbered.
enum class GrowthRoll : std::uint8_t {
    /// Which way the form lies, or the rows of a planned town.
    FormDirection = 0,
    /// How a Main Street's direction differs from an even spread, per Main Street.
    StreetDirection = 1,
    /// How a Main Street bends, per Main Street and step.
    StreetBend = 2,
    /// How much of a Main Street is built, per Main Street.
    StreetBuilt = 3,
    /// How far the green bows to one side.
    GreenBow = 4,
    /// Where along its length the green is widest.
    GreenWidest = 5,
    /// How far each point of the side of the green lies from its middle, per side and point.
    GreenSide = 6,
    /// To which side of the road the church stands.
    ChurchSide = 7,
    /// Which way the churchyard lies.
    ChurchyardDirection = 8,
    /// How far each corner of the churchyard lies from its middle, per corner.
    ChurchyardCorner = 9,
    /// How long the pond is at each corner, per corner.
    PondLength = 10,
    /// How wide the pond is at each corner, per corner.
    PondWidth = 11,
    /// Where along a street the first junction of its lanes lies, per street.
    FirstJunction = 12,
    /// How far each next junction of a street's lanes lies, per street and junction.
    NextJunction = 13,
    /// How far a junction is shifted along its street, per street, junction and side.
    JunctionShift = 14,
    /// How soon a junction's lane is tried, per street, junction and side.
    JunctionPriority = 15,
    /// Which way a lane leaves its street, per street, junction and side, and attempt.
    LaneDirection = 16,
    /// How long each step of a lane is, per street, junction and side, attempt and step.
    LaneStep = 17,
    /// How a lane bends at each step, per street, junction and side, attempt and step.
    LaneBend = 18,
    /// Whether a lane that reaches the fields ends there, per street, junction and side, and
    /// attempt.
    LaneDeadEnd = 19,
    /// How wide a lane is, per lane and piece of it.
    LaneWidth = 20,
    /// How far a link between open ends bows outwards, per lane.
    LinkBow = 21,
    /// How far the lanes reach from the Centre, per direction round the circle.
    LaneReach = 22,
    /// Where each corner of the market square lies, per corner and axis.
    MarketCorner = 23,
    /// Which way the lane round the town lies, and how far its middle lies from the Centre, per
    /// axis.
    TownLaneShape = 24,
    /// How far each point of the lane round the town lies from its middle, per point.
    TownLanePoint = 25,
    /// How far and to which side the parallel rows of a planned town bow.
    RowsBow = 26,
    /// How far a row of a planned town lies off its place, per row.
    RowShift = 27,
    /// How far a cross street of a planned town lies off its place, per cross street.
    CrossStreetShift = 28,
    /// Where the market square of a planned town lies: beside which side of the Main Street, and
    /// towards which end of the rows the churchyard follows it, per question.
    MarketSquarePlace = 29,
    /// Whether the Centre of a first Phase that grows as a later one has four or five Main
    /// Streets.
    CentreStreetCount = 30,
    /// Which way the first Main Street of such a Centre leaves it.
    CentreStreetsDirection = 31,
    /// How far each Main Street of such a Centre is turned from an even spread, per Main Street.
    CentreStreetTurn = 32,
    /// Which way the first arm of the Main Street through the Centre of a first Phase of the
    /// village edge leaves it (Growth/MainStreetThroughCentre.hpp).
    MainStreetDirection = 33,
    /// How far the other arm of that Main Street is turned from the opposite of the first.
    MainStreetBend = 34,
    /// How far each point of the outline round that Main Street moves in or out, per point.
    MainStreetEdge = 35,
};

/// A number in [0, 1) for the question `roll` of Phase `phase`, about the element `first`, and
/// within it `second`.
[[nodiscard]] double RollOf(std::uint64_t seed, std::size_t phase, GrowthRoll roll,
                            std::size_t first = 0, std::size_t second = 0) noexcept;

/// The four words that name the element a lane's question is asked about: the street, its
/// junction and side, the attempt and the step.
using LaneKey = std::array<std::size_t, 4>;

/// A number in [0, 1) for the question `roll` of Phase `phase`, about the element `key` of a lane.
[[nodiscard]] double LaneRollOf(std::uint64_t seed, std::size_t phase, GrowthRoll roll,
                                const LaneKey& key) noexcept;

/// The length of the green at the size factor 1, along its middle, in metres. The size factors
/// that Growth tries run from 0.7 to 1.5, so this is about 190 m at 20 Main Buildings, the
/// smallest size.
inline constexpr double kGreenLengthM = 270.0;

/// The width of the green where it is widest, between the edges of its streets, in metres.
inline constexpr double kGreenWidthM = 48.0;

/// The length of the built road of the form `road` at the size factor 1, in metres.
inline constexpr double kRoadLengthM = 280.0;

/// How far the Main Streets of the form `crossing` reach at the size factor 1, in metres.
inline constexpr double kCrossingReachM = 125.0;

/// The number of Main Streets of the form `crossing` in a village without lanes.
inline constexpr std::size_t kCrossingStreets = 3;

/// How far the Main Streets of the form `crossing` reach at the size factor 1 in a village with
/// lanes, and how many there are, as in the prototype.
inline constexpr double kLanesCrossingReachM = 190.0;
inline constexpr std::size_t kLanesCrossingStreets = 5;

/// The number of Main Streets that leave the market square, one from the middle of each side.
inline constexpr std::size_t kMarketStreets = 4;

/// How far the Main Streets that leave the market square are built at the size factor 1, in
/// metres: beyond the lane round the town, where the built part then ends.
inline constexpr double kMarketStreetBuiltM = 150.0;

/// How far out from the Centre the Main Streets after the first two branch off one of them, in
/// metres, so that at most two cross at the Centre.
inline constexpr double kBranchOffM = 60.0;

/// How long each Main Street runs on beyond its built part, as a road through the fields, in
/// metres: far enough that it leaves the District's outline.
inline constexpr double kFieldRoadM = 200.0;

/// About how long each straight piece of a Main Street is, in metres.
inline constexpr double kStreetStepM = 17.0;

/// A Main Street as sketched: its centre line, built from its first point up to its point
/// mBuiltPoints - 1, and a road through the fields after that.
struct SketchedStreet {
    /// Its centre line on the grid, which ends in the fields: its last segment says where it leads.
    Path mCentreLine = {};
    /// How many of its first points are built: 1 when none of it is.
    std::size_t mBuiltPoints = 1;
    /// On how many sides of its built part Main Buildings stand: 1 round the market square, else 2.
    std::uint32_t mFrontSides = 2;
    /// For a Main Street round the green, how many of its first points lie along the green, where
    /// Main Buildings stand on one side only; 0 for the others.
    std::size_t mGreenPoints = 0;
};

/// The green of the form `green`, as sketched.
struct GreenSketch {
    /// The area between the middles of the two streets round it, one ring on the grid.
    Ring mBetweenStreets = {};
    /// Its middle, from one end to the other, in metres.
    std::vector<PointM> mMiddle = {};
    /// The index in mMiddle of the Centre, where the green is widest.
    std::size_t mCentre = 0;
};

/// The Centre and its Main Streets at one size.
struct CentreSketch {
    /// The form.
    CentreForm mForm = CentreForm::Road;
    /// The Centre.
    GridPoint mCentre = {};
    /// The Main Streets. Each one's centre line holds every point where it meets another one.
    std::vector<SketchedStreet> mStreets = {};
    /// The green, for the form `green`.
    std::optional<GreenSketch> mGreen = std::nullopt;
    /// The directions in which to look for a place for the churchyard from the Centre, the best
    /// first; none for the form `green`, whose churchyard lies on the green.
    std::vector<Direction> mChurchDirections = {};
    /// For the form `market`, the centre line of the Main Streets round the market square, one ring
    /// on the grid, counter-clockwise; empty for the other forms.
    Ring mMarketRing = {};
    /// For the form `market`, the direction along the market square.
    Direction mMarketAlong = {};
    /// For the form `market`, how far from the Centre the place of the churchyard is looked for
    /// first, in metres.
    double mChurchFromM = 0.0;
};

/// The length and width of the market square, in metres, when its `market_square` doesn't say.
inline constexpr double kMarketSquareLengthM = 48.0;
inline constexpr double kMarketSquareWidthM = 29.0;

/// The size of a market square: its area in square metres, which gives its size, and its length
/// and width in metres, the longer first, which give its shape.
struct MarketSquareSize {
    double mAreaSquareM = 1400.0;
    double mLengthM = kMarketSquareLengthM;
    double mWidthM = kMarketSquareWidthM;
};

/// What a sketch depends on besides its form.
struct SketchSize {
    /// The seed of the Settlement.
    std::uint64_t mSeed = 0;
    /// The index of the Phase.
    std::size_t mPhase = 0;
    /// The size factor, which scales the built length of the Main Streets.
    double mFactor = 1.0;
    /// The width of a Main Street, with its pavements, in metres.
    double mStreetWidthM = 13.0;
    /// For the form `green`, how far each road that leaves the green is built, in metres.
    double mRoadBuiltM = 0.0;
    /// For the forms `green` and `road`, how far each side road is built, in metres: roads that
    /// leave them from the side and cut the land beside them in two; none when it is 0.
    double mSideRoadBuiltM = 0.0;
    /// For the form `crossing`, how many Main Streets there are, and how far they reach at the size
    /// factor 1, in metres.
    std::size_t mCrossingStreets = kCrossingStreets;
    double mCrossingReachM = kCrossingReachM;
    /// For the form `crossing`, how often its Main Streets were drawn before: each number draws
    /// them with rolls of their own.
    std::size_t mCrossingDrawing = 0;
    /// For the form `market`, the size of the market square.
    MarketSquareSize mSquare = {};
};

/// The Centre and Main Streets of `form` at `size`, as the prototype lays them out:
/// - `green`: a green kGreenLengthM times the factor long and kGreenWidthM wide, bowed to one side
///   and widest at the Centre, between two Main Streets. Each one runs along one side of the green
///   from one of its ends to the other, then on as a road, built SketchSize::mRoadBuiltM, into the
///   fields. With SketchSize::mSideRoadBuiltM, two more Main Streets come after them, roads that
///   leave the middle of each side of the green, at the Centre, outwards at right angles to the
///   green, each built as far as that says. The roads bend less than the other Main Streets.
/// - `road`: two Main Streets from the Centre in opposite directions, each half of kRoadLengthM
///   times the factor long. With SketchSize::mSideRoadBuiltM, two more come after them: from the
///   middle of the built part of each, one road at right angles to the left of the first and one
///   to its right, so on either side of the road, each built as far as that says.
/// - `crossing`: SketchSize::mCrossingStreets Main Streets spread round the Centre, about
///   SketchSize::mCrossingReachM times the factor long. The first two meet at the Centre, and each
///   other one branches off the one of them nearest its direction, kBranchOffM out. Five or more
///   can cross each other elsewhere, at every size, so SketchSize::mCrossingDrawing draws others.
/// - `market`: a crooked market square at the Centre, of the length, width and area of
///   SketchSize, the length along a direction picked by chance. Four Main Streets run round it,
///   their centre lines half a street width beyond its edges, each from one corner to the next and
///   holding the middle point between them. From each middle point a Main Street leaves outwards,
///   built kMarketStreetBuiltM times the factor. These four come after the four round the square.
/// Each Main Street bends a little at each step, and runs on kFieldRoadM beyond its built part.
[[nodiscard]] CentreSketch SketchCentre(CentreForm form, const SketchSize& size);

/// The street front of `sketch` in metres: the length of the built part of each Main Street times
/// its number of sides with Main Buildings, so twice its length, but once along the green.
[[nodiscard]] double StreetFrontM(const CentreSketch& sketch) noexcept;

/// Whether the centre lines of `streets` meet only at points that both hold, where neither
/// crosses nor touches the other otherwise, and whether none meets itself but at its next point.
/// Exact. Precondition: every point lies within the grid limit, and no centre line has the same
/// point twice in a row.
[[nodiscard]] bool MeetOnlyAtSharedPoints(std::span<const SketchedStreet> streets) noexcept;

} // namespace CityGrammar::Detail
