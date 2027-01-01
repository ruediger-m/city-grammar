#pragma once

#include "Geometry/Grid.hpp"
#include "Growth/ConvexPieces.hpp"
#include "Layout/Layout.hpp"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <utility>
#include <vector>

// How the land and the streets of a later Phase keep beside an older road through the fields that
// one of its Main Streets takes over. The road never changes (ADR 0005), so it can't take the
// points where new streets would meet it. The sketch is in doubles, as ADR 0009 says.

namespace CityGrammar::Detail {

/// How far beside an older road the new land along it ends, in metres. An older street never
/// changes (ADR 0005), so it can't take the points where new streets would meet it: the land of
/// a side that runs along an older road through the fields ends this far beside the road instead,
/// with a new street of its own along that edge.
inline constexpr double kShortOfOlderM = 1.0;

/// The stretch of a Main Street of the Phase that lies on the road through the fields of an older
/// one, which the older one keeps.
struct OlderStretch {
    /// The points of the Main Street's line there, up to the last point of the older road where the
    /// Phase reaches it.
    Path mLine = {};
    /// The index of the older street.
    std::size_t mOlder = 0;
    /// The last point of the older road, where the new Main Street starts, when it is written.
    std::optional<GridPoint> mNewFrom = std::nullopt;
};

/// A new street beside an older road, and the one that would link it to the road.
struct StreetBeside {
    Street mStreet = {};
    /// From the end of mStreet further out on to the next point that the road holds, on the road's
    /// own land: twice kShortOfOlderM narrower than the road.
    Street mLink = {};
};

/// New land moved beside the older roads, and the streets along the edges that moved.
struct LandBeside {
    NewLand mLand = {};
    std::vector<StreetBeside> mStreets = {};
};

/// The older roads through the fields that the Main Streets of a later Phase take over.
class OlderRoads {
public:
    /// None yet, of the older streets `streets`, beside which the older buildings `buildings`
    /// stand. Both have to outlive it.
    OlderRoads(std::span<const Street> streets, std::span<const Footprint> buildings)
        : mStreets(streets), mBuildings(buildings) {}

    /// Adds `stretch`. Precondition: its line isn't empty, and mOlder names an older street.
    void Add(OlderStretch stretch) { mStretches.push_back(std::move(stretch)); }

    /// Moves both ends of `line` beside the roads: an end on a stretch, but where a new Main Street
    /// starts, moves along the line as it was until it lies kShortOfOlderM off the road, and past
    /// any bend back to the road on the road's own land, so that the street ends where the corners
    /// of the land do (Beside). The points it passes go, and no point comes twice in a row. A line
    /// too short for both ends stays as it is.
    void MoveEndsBeside(Path& line) const;

    /// `land` with its edges along the roads, where a street runs, moved kShortOfOlderM beside
    /// them. Each run of such edges is a street of its own, of half the width `halfWidthGu`. But
    /// where a street that wide would cover more than kMaxBuildingOnLandSquareM of an older
    /// building, as where the road runs along the old edge with buildings on its other side, the
    /// new streets beside that road are only as wide as the road.
    /// - A point between two such edges moves square to the road. But in each run the first of them
    ///   that the road holds, with neighbours that move, stays on it, so that the street beside the
    ///   road meets it there. Not one next to an end of the run that lies nearer to it than
    ///   `halfWidthGu`: that end moves along its other edge, so the street would turn across the
    ///   road there, and the land of that short stretch would reach as far as half the width along
    ///   the other edge, as onto the houses of the old edge beside the border street.
    /// - A point at the end of a run moves along its other edge, as the street there moves
    ///   (MoveEndsBeside), and the points of that edge that it passes go. Where the other edge
    ///   meets the road at a slant, the end can pass points beside the road next to it, too: those
    ///   go, or the street would turn back there.
    /// - Corners that move onto one point become one, with the edge after it.
    /// - Where a new Main Street starts, the point stays.
    /// std::nullopt when Clipper2 fails, which on the grid is our bug.
    [[nodiscard]] std::optional<LandBeside> Beside(const NewLand& land,
                                                   std::int64_t halfWidthGu) const;

private:
    /// The index of `stretch`, one of mStretches, among them.
    [[nodiscard]] std::size_t IndexOf(const OlderStretch& stretch) const noexcept {
        return static_cast<std::size_t>(&stretch - mStretches.data());
    }

    /// The stretch that holds `point`, if any.
    [[nodiscard]] const OlderStretch* StretchOf(const GridPoint& point) const;

    /// The stretch along which the edge from `a` to `b` runs, if any.
    [[nodiscard]] const OlderStretch* StretchAlong(const GridPoint& a, const GridPoint& b) const;

    /// Whether `point` stays where it is on a stretch: where the new Main Street starts.
    [[nodiscard]] bool StaysOn(const GridPoint& point) const;

    /// The centre line of the older street of `stretch`.
    [[nodiscard]] const Path& LineOf(const OlderStretch& stretch) const;

    /// The segment of the older street of `stretch` nearest `point`, the first of those as near.
    [[nodiscard]] std::size_t OlderSegment(const OlderStretch& stretch,
                                           const GridPoint& point) const;

    /// `point`, on the older road of `stretch`, moved kShortOfOlderM off it, to its left as the
    /// road runs when `left` is set, else to its right.
    [[nodiscard]] GridPoint OffRoad(const GridPoint& point, const OlderStretch& stretch,
                                    bool left) const;

    /// Where `chain`, which starts on the older road of `stretch`, gets kShortOfOlderM off it, and
    /// how many of its points after the first it passes by then; none when it never does. Where a
    /// point of it comes back nearer before it leaves the road's own land, half the road's width
    /// off, the place after that point counts, or a street beside the road would cross it there.
    /// Where it never leaves that land, the first place counts.
    [[nodiscard]] std::optional<std::pair<GridPoint, std::size_t>>
    WalkOff(std::span<const GridPoint> chain, const OlderStretch& stretch) const;

    /// Where `line` starts once its first point has moved beside the road (MoveEndsBeside), and how
    /// many of the points after its first one it passes.
    [[nodiscard]] std::pair<GridPoint, std::size_t> StartBeside(const Path& line) const;

    /// The street that links `beside`, a street beside the older road of `stretch`, to that road
    /// (StreetBeside::mLink).
    [[nodiscard]] Street LinkOn(const Path& beside, const OlderStretch& stretch) const;

    /// For each corner of `land`, whether it stays on the road between two edges `along` it, as
    /// Beside says.
    [[nodiscard]] std::vector<bool> StaysOf(const NewLand& land, const std::vector<bool>& along,
                                            std::span<const std::int64_t> halfWidthsGu) const;

    /// LandBeside, and beside which stretch, by its index, each of its streets runs.
    struct StretchedBeside {
        LandBeside mBeside = {};
        std::vector<std::size_t> mStretchOf = {};
    };

    /// Beside, with half the width of the streets beside each road in `halfWidthsGu`, by stretch.
    [[nodiscard]] StretchedBeside BesideAsWide(const NewLand& land,
                                               std::span<const std::int64_t> halfWidthsGu) const;

    /// Whether `street` covers more than kMaxBuildingOnLandSquareM of an older building.
    /// std::nullopt when Clipper2 fails, which on the grid is our bug.
    [[nodiscard]] std::optional<bool> CoversABuilding(const Street& street) const;

    std::span<const Street> mStreets;
    std::span<const Footprint> mBuildings;
    std::vector<OlderStretch> mStretches;
};

} // namespace CityGrammar::Detail
