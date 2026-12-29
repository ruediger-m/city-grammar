#pragma once

#include "Rules/Evaluation.hpp"
#include "Rules/RuleFile.hpp"

#include <cstddef>

// Carries out the keys of `[kind.buildings]` that say how one building looks: its colours and the
// sizes of its eaves, plinth, windows and an extra floor on a flat roof. Nothing asks this yet; the
// 3D buildings will, for each building.

namespace CityGrammar::Detail {

/// How far the eaves of a gabled or hipped roof stick out when the District Kind says nothing, in
/// metres. A flat roof has none then.
inline constexpr double kDefaultEavesOverhangM = 0.35;
/// The same for a mansard. Eaves go on outwards with the slope of the roof, so on a steep roof they
/// have to be shorter, or they hang down over the windows.
inline constexpr double kDefaultMansardOverhangM = 0.12;
/// The same for a roof that is steep to the street, on all its sides.
inline constexpr double kDefaultSteepToStreetOverhangM = 0.2;
/// The width of a window when the District Kind says nothing, in metres.
inline constexpr double kDefaultWindowWidthM = 1.0;
/// The height of a window when the District Kind says nothing, in metres.
inline constexpr double kDefaultWindowHeightM = 1.4;
/// How far a sill lies above its floor when the District Kind says nothing, in metres.
inline constexpr double kDefaultWindowSillM = 0.85;

/// What the keys of `[kind.buildings]` give one building. Each colour is an index in Colours().
struct BuildingLook {
    /// The colour of its walls, one for walls.
    std::size_t mWallColour = 0;
    /// The colour of the walls of its ground floor, one for walls.
    std::size_t mGroundFloorColour = 0;
    /// The colour of its roof, one for roofs.
    std::size_t mRoofColour = 0;
    /// The colour of the flatter upper part of a mansard roof, and of the yard side and upper part
    /// of `steep_to_street`, one for roofs.
    std::size_t mUpperRoofColour = 0;
    /// The colour of its window frames: `white_frame` or `dark_frame`.
    std::size_t mFrameColour = 0;
    /// How far its eaves stick out, in metres, at least 0.
    double mEavesOverhangM = 0.0;
    /// The height of the stone base along the foot of its walls, in metres, at least 0.
    double mPlinthHeightM = 0.0;
    /// The width of a window, in metres, above 0.
    double mWindowWidthM = 0.0;
    /// The height of a window, in metres, above 0.
    double mWindowHeightM = 0.0;
    /// How far the sill of a window lies above its floor, in metres, at least 0.
    double mWindowSillM = 0.0;
    /// How far an extra floor on its flat roof is set back, in metres, at least 0. 0 means no extra
    /// floor, and so does any roof but a flat one.
    double mSetBackFloorM = 0.0;
};

/// What the keys of `[kind.buildings]` of `kind` give the building at `place`, whose Place::mPiece
/// is the building's, so that its rolls are its own. `facts` are the
/// facts of Buildings for the whole building, `building.roof` and `building.base_height` among
/// them, which the caller has set. `evaluator` is an Evaluator for `kind` and the Settlement's
/// seed. Every roll goes through it with the name of its key, so each key is rolled once per
/// building, and adding or changing a key rolls no other again.
///
/// Each value comes from the first case of its key that applies and gives a usable value: a colour
/// always, a size when it is finite and within its limit. Without one: `cream` walls, `red` roofs
/// and `white_frame` frames; the ground floor as the walls and the upper roof as the roof, the
/// colours this building got; eaves of 0.35 m, but 0.12 m on a mansard, 0.2 m on a roof that is
/// `steep_to_street` and 0 on a flat one; a plinth as high as `building.base_height`; windows 1.0 m
/// wide and 1.4 m high with sills 0.85 m above the floor; no extra floor. `set_back_floor` counts
/// only on a flat roof.
[[nodiscard]] BuildingLook WorkOutBuildingLook(Evaluator& evaluator, const DistrictKind& kind,
                                               const FactValues& facts,
                                               const Place& place) noexcept;

} // namespace CityGrammar::Detail
