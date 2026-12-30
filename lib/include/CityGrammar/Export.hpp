#pragma once

#include <CityGrammar/Plan.hpp>
#include <CityGrammar/Result.hpp>
#include <CityGrammar/Settlement.hpp>

#include <atomic>
#include <cstdint>
#include <vector>

// A finished Settlement as the bytes of a file, to open in other programs, and the values that say
// how it was made.

namespace CityGrammar {

class Executor;
class LogSink;

/// How much each building of a GLB file shows.
enum class GlbDetail : std::uint8_t {
    /// Fewer pieces, for buildings seen from further away: a window at the street is one frame and
    /// one pane, elsewhere only the pane. The option `simpler`.
    Simpler,
    /// Only the walls and the roofs. The option `walls_and_roofs`.
    WallsAndRoofs,
    /// Every frame, pane, shutter, slab and railing. The option `full`.
    Full,
};

/// The options of MakeGlb.
struct GlbOptions {
    /// How much each building shows.
    GlbDetail mDetail = GlbDetail::Simpler;
};

/// The values that say how `settlement` was made, in this order, each a name of ours and a text:
///
/// - `City Grammar`: the version of City Grammar, such as `0.1.0`;
/// - `Seed`, such as `4`;
/// - `Borough`: `yes` or `no`;
/// - `Region`: its word of the fact `region`, such as `centre_and_south`;
/// - for each Phase, counted from 1 as n: `Phase n Era`, as its Rule File spells it;
///   `Phase n District Kinds`, as the Rule File names them, in the order of its Districts and
///   joined by `, `; `Phase n Rank`, its word of the fact `rank`, such as `small_town`;
///   `Phase n Main Buildings`, how many it made, and `Phase n Main Buildings asked for`; and only
///   when its Rule File isn't the one that ships for its Era, byte for byte, `Phase n Rule File`
///   with the value `changed`, and nothing more about it.
///
/// No value holds a path or the name of a person. The names keep to the rules of an OriginValue
/// for a PNG. Precondition: `settlement` was not moved from.
[[nodiscard]] std::vector<OriginValue> OriginValuesOf(const Settlement& settlement) noexcept;

/// The Settlement as the bytes of a GLB file, plain glTF 2.0, to open in programs such as Blender
/// and Godot. It writes no file.
///
/// The tree of objects: `settlement_01` at the top, its zero point at the Centre, with x to the
/// east, y up and z to the south, in metres. Below it, one object for each District, named by its
/// District Kind, such as `grown_town_district_01`, and below that one object for each Main
/// Building with the buildings that belong to it, such as `building_00147`, standing at the middle
/// of the rectangle round the Main Building's outline and turned so that its front faces the
/// street. A building of a Lot with an Amenity has the Amenity's word instead, such as
/// `church_00012`. The number counts all buildings of the Settlement, in the order of the Layout,
/// from 1. Below the Settlement too: `ground_01`, `walls_01` for the walls on open land, and
/// `trees_01`, which holds one object for each tree, such as `tree_00001`. The trees share at most
/// two meshes. A name from a Rule File never comes last, and each character in it that isn't an
/// ASCII letter, a digit or `_` becomes `_`, so that Godot reads no command from a name.
///
/// Each material is named by its colour, such as `ochre_colour`, and only those that something
/// uses are in the file. Each building has the extra values `Era`, `District Kind`, `Storeys` of
/// its Main Building and, if it has one, `Amenity`, in the words of the Rule File. The file has
/// those of OriginValuesOf.
///
/// Its tasks run on `executor`, or on the calling thread when it is null, and the number of threads
/// never changes the bytes. Meshes in 3D may differ between systems by about 1 mm (ADR 0001).
/// `progress` hears, on the calling thread, the steps Step::Buildings, Step::Ground and
/// Step::Encoding, each with the share 0 when it starts and 1 when it ends, so it never goes down
/// and ends with 1. When the host sets the flag `stop`, from any thread, it returns soon with
/// ErrorCode::Stopped and nothing else. It logs under `LogSource::Settlement` to `logSink`, if
/// there is one.
///
/// Returns ErrorCode::OutOfRange for an option that isn't one of its values, and the first mistake
/// in making a building from the Rule Files that the Settlement was made from. Returns
/// ErrorCode::FileWriteFailed when the file would be larger than 4 GB, or there isn't enough
/// memory. Preconditions: `settlement` was not moved from, and it isn't called from inside a task
/// of `executor`.
[[nodiscard]] Result<std::vector<std::uint8_t>>
MakeGlb(const Settlement& settlement, const GlbOptions& options, Executor* executor,
        LogSink* logSink, ProgressRef progress = {},
        const std::atomic<bool>* stop = nullptr) noexcept;

} // namespace CityGrammar
