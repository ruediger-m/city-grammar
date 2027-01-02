#pragma once

#include "Buildings/BuildingMesh.hpp"
#include "Facades/Facade.hpp"
#include "Geometry/Grid.hpp"
#include "Rules/BuildingLook.hpp"

#include <cstddef>

// The building of a station as a mesh: walls, a hipped roof, windows, two wide doors, a band, a
// cornice, eaves and a plinth. It has no Rule File: it looks like a school of the Gründerzeit,
// whatever a Rule File says, so its sizes are the constants below. The 3D buildings make the
// station of a Layout with it (MakeBuildingObjects in Objects/BuildingObjects.hpp).

namespace CityGrammar::Detail {

/// The station's storeys, and how high its base, its ground floor and its upper storey are, in
/// metres: those of a school in `placement` of rules/gruenderzeit.toml, but with 2 storeys instead
/// of 3. Its eaves lie at the top of the upper storey, since a public building has no attic.
inline constexpr std::size_t kStationStoreys = 2;
inline constexpr double kStationBaseM = 1.0;
inline constexpr double kStationGroundFloorM = 4.4;
inline constexpr double kStationStoreyM = 4.2;
/// The slope of its hipped roof, a rise over a run: `roof_pitch` of a school.
inline constexpr double kStationSlope = 0.8;
/// How far its eaves stick out and how high its plinth is, in metres: `eaves_overhang` and
/// `plinth_height` of a school in `[tenements.buildings]`.
inline constexpr double kStationEavesOverhangM = 0.3;
inline constexpr double kStationPlinthM = 1.0;
/// Its windows: their width, their height and how far their sill lies above the floor, in metres,
/// as `window_width`, `window_height` and `window_sill` of a school.
inline constexpr double kStationWindowWidthM = 1.5;
inline constexpr double kStationWindowHeightM = 2.6;
inline constexpr double kStationWindowSillM = 0.75;
/// The piece of a wall that holds one window, in metres: `PublicWindows`, `repeat 3: Window`.
inline constexpr double kStationWindowPieceM = 3.0;
/// The piece of a wall that holds the wide door of two leaves, and the least room for windows on
/// each side of it, in metres: `PublicEntrance`, `3.6: WideDoor` between `at least 3`.
inline constexpr double kStationDoorPieceM = 3.6;
inline constexpr double kStationBesideDoorM = 3.0;
/// How high the band above the ground floor of the front is, and the cornice under its eaves, in
/// metres: `PublicGroundFloor`, `0.2: Band`, and `PublicFloor`, `0.5: Cornice`.
inline constexpr double kStationBandM = 0.2;
inline constexpr double kStationCorniceM = 0.5;

/// What the building of a station is made from.
struct StationBuildingInput {
    /// Its outline: 4 grid points, counter-clockwise, a rectangle, 45 x 14 m in a Settlement, each
    /// within kBuildingReachGu of mZero, east and north.
    Ring mOutline;
    /// The edge that faces the square, the front. The edge opposite it, mFront + 2, faces the
    /// platforms, and the other two are the short sides.
    std::size_t mFront = 0;
    /// The grid point the mesh's positions are measured from.
    GridPoint mZero;
    /// How much it shows.
    LevelOfDetail mDetail = LevelOfDetail::Full;
};

/// The walls and roof of the station as MakeBuildingMesh takes them: its outline, with the front
/// at the street and the other sides free, walls from the ground up to the eaves at kStationBaseM
/// + kStationGroundFloorM + kStationStoreyM, 9.6 m, and a hipped roof of kStationSlope. On an
/// outline 14 m deep its ridge lies 5.6 m above the eaves. Precondition: that of
/// StationBuildingInput.
[[nodiscard]] Building StationBuilding(const StationBuildingInput& input);

/// What the station looks like: `brick` walls, the ground floor too, a `slate` roof,
/// `white_frame` frames, and the sizes of its eaves, plinth and windows above.
[[nodiscard]] BuildingLook StationLook() noexcept;

/// The station of `input` as one mesh, measured from `input.mZero`: one part for each colour, in
/// the order of Colours(), that share no points.
///
/// Its walls and roof are MakeBuildingMesh's of StationBuilding, in the colours of StationLook,
/// and its eaves and plinth MakeBuildingAdditions'. On its walls stand the Shapes that AddShape
/// makes, as a school's rules would lay them out, with the floor of the ground floor at
/// kStationBaseM and that of the upper storey at the top of the ground floor:
///
/// - Each storey of a wall has windows, each in the middle of a piece kStationWindowPieceM long,
///   or longer when they don't fill the wall, as many as fit with kCutRepeatSlackM to spare, or one
///   window across the whole wall where none fits.
/// - The front and the side towards the platforms have a wide door of two leaves in the middle of
///   their ground floor, in a piece kStationDoorPieceM long, the two halves each a `Door`, with the
///   windows on each side of it, where at least kStationBesideDoorM is left on each side, to
///   within kFacadeRoundingGu. A shorter wall has only windows.
/// - The front has a `Band` kStationBandM high at the top of its ground floor, and a `Cornice`
///   kStationCorniceM high under its eaves, and it is the only wall at the street.
/// - The short sides have only windows.
///
/// In LevelOfDetail::Simpler the Shapes and the eaves show what they show of other buildings, and
/// LevelOfDetail::WallsAndRoofs has only the walls and the roof. Within a colour, the walls and
/// the roof come first, then what stands on the walls in the order of the edges, then the eaves
/// and the plinth. Precondition: that of StationBuildingInput.
[[nodiscard]] FacadeMesh MakeStation(const StationBuildingInput& input);

} // namespace CityGrammar::Detail
