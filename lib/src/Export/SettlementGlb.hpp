#pragma once

#include "Export/Glb.hpp"
#include "Layout/Layout.hpp"
#include "Objects/BuildingObjects.hpp"
#include "Objects/GroundObjects.hpp"
#include "Rules/Facts.hpp"

#include <CityGrammar/Plan.hpp>

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

// The objects of a whole Settlement put together into a GlbScene, for MakeGlb: the tree of
// objects, their names, the materials they use and their extra values.

namespace CityGrammar::Detail {

/// A word from a Rule File as a part of a name of the file: each character, in UTF-8, that isn't an
/// ASCII letter, a digit or `_` becomes one `_`, so that a program such as Godot reads no command
/// from it. An empty word stays empty.
[[nodiscard]] std::string NamePart(std::string_view word);

/// The name of the material of the colour with the index `colour` in Colours(), such as
/// `ochre_colour`: one colour can be for walls, roofs and the ground, so our own word ends it.
/// Precondition: `colour` indexes Colours().
[[nodiscard]] std::string MaterialName(std::size_t colour);

/// The Amenity of the BuildingObject whose Main Building is Footprint `footprint`: the Amenity of
/// its Lot, when the Footprint is a Main Building, or none. Precondition: `footprint` indexes a
/// Footprint of `layout` whose Lot exists.
[[nodiscard]] std::optional<AmenityKind> AmenityOfBuilding(const Layout& layout,
                                                           std::uint32_t footprint) noexcept;

/// The scene of a whole Settlement whose Layout is `layout`, with `buildings`, those of
/// MakeBuildingObjects, `ground`, that of MakeGroundObjects, and `values`, the values of the file,
/// as MakeGlb says. Positions are in metres from the Centre, which is ground.mZero.
///
/// Each mesh has the name of its object, and the two tree models are `light_tree_01` and
/// `dark_tree_01`. Only the colours that a triangle of a mesh in the scene uses become materials,
/// in the order of Colours(), each with a roughness of 0.85, and `glass` 0.2. An object whose mesh
/// has no triangles is in the tree without a mesh. `river_01` and `railway_01` are in the tree only
/// when the Layout has that line. With Surroundings, GroundObjects::mSurroundings, one object
/// `surroundings_01` with their one mesh follows `ground_01`, so that a person can delete it and
/// keep the fields.
///
/// When the host sets the flag `stop`, it gives up soon with a scene that is incomplete, and the
/// caller tells that from the flag. Precondition: `buildings` and `ground` were made from
/// `layout`.
[[nodiscard]] GlbScene SettlementScene(const Layout& layout,
                                       const std::vector<BuildingObject>& buildings,
                                       const GroundObjects& ground,
                                       std::span<const OriginValue> values,
                                       const std::atomic<bool>* stop = nullptr);

} // namespace CityGrammar::Detail
