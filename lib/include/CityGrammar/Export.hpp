#pragma once

#include <CityGrammar/Plan.hpp>
#include <CityGrammar/Progress.hpp>
#include <CityGrammar/Result.hpp>
#include <CityGrammar/Settlement.hpp>

#include <atomic>
#include <cstdint>
#include <string>
#include <vector>

// A finished Settlement as the bytes of a file, to open in other programs or to print, and the
// values that say how it was made.

namespace CityGrammar {

class Executor;
class LogSink;
class Surroundings;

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
/// - only for a Settlement with a river: `River` with the value `yes`, then `River side`, its word
///   such as `west`, `River distance` and `River width`, in metres such as `280 m` and `45.5 m`,
///   each only when its settings give it;
/// - only for a Settlement with a railway: the same with `Railway`, without a width;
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
/// from 1. Below the Settlement too: `ground_01`, `river_01` and `railway_01` with their bridges,
/// each only in a Settlement that has one, `walls_01` for the walls on open land, and `trees_01`,
/// which holds one object for each tree, such as `tree_00001`. The trees share at most two meshes.
/// A name from a Rule File never comes last, and each character in it that isn't an ASCII letter, a
/// digit or `_` becomes `_`, so that Godot reads no command from a name.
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
/// ErrorCode::FileWriteFailed when the file would be larger than 4 GB, and
/// ErrorCode::NotEnoughMemory when there isn't enough memory.
///
/// With `surroundings` that have any, those that MakeSurroundings made of this Settlement, the
/// object `surroundings_01` with their one mesh follows `ground_01`, so that a person can delete it
/// in Blender or Godot and keep the fields, which are then the palest grey of the Surroundings and
/// reach beyond them. Without them, with a null pointer or with Surroundings that have none, the
/// bytes are the same as before they existed.
///
/// Preconditions: `settlement` was not moved from, it isn't called from inside a task of
/// `executor`, and `surroundings`, when there are any, were made of this Settlement or one equal to
/// it: passing those of another Settlement is a mistake of the host.
[[nodiscard]] Result<std::vector<std::uint8_t>>
MakeGlb(const Settlement& settlement, const GlbOptions& options, Executor* executor,
        LogSink* logSink, ProgressRef progress = {}, const std::atomic<bool>* stop = nullptr,
        const Surroundings* surroundings = nullptr) noexcept;

/// The paper a Map is printed on, always landscape.
enum class Paper : std::uint8_t {
    /// 297 × 210 mm. The option `A4`.
    A4,
    /// 420 × 297 mm. The option `A3`.
    A3,
    /// 594 × 420 mm. The option `A2`.
    A2,
    /// 841 × 594 mm. The option `A1`.
    A1,
    /// 1189 × 841 mm. The option `A0`.
    A0,
};

/// The options of MakeMap.
struct MapOptions {
    /// How the Plan on the Map is coloured, and so which legend it has.
    PlanStyle mStyle = PlanStyle::Coloured;
    /// The title, in UTF-8. When it is empty, the Map takes the kind of place as its title:
    /// `Borough` for a Borough, and else by the Rank of the last Phase `Village`, `Small town`,
    /// `Town` or `Big city`.
    std::string mTitle = {};
    /// The paper it is laid out for.
    Paper mPaper = Paper::A3;
};

/// The Settlement as the bytes of an HTML file of a Map: its Plan laid out to print on one sheet of
/// the paper, with a title, a legend, a north arrow, a scale bar and the origin values. The file
/// needs nothing from outside it, and is well-formed XML too. It writes no file.
///
/// The Plan is that of MakePlan in the style, without a scale bar, because the Map has its own,
/// at the largest scale at which it fits. The legend has a line for each colour that the style
/// gives this Settlement. The number of Main Buildings is the sum of what all Phases made, and the
/// origin values are those of OriginValuesOf. When the land of the streets can't be worked out,
/// which is our bug, it logs an error under `LogSource::Plan` to `logSink`, if there is one, and
/// leaves that land out.
///
/// Returns ErrorCode::OutOfRange for a style or a paper that isn't one of its values, for a title
/// that isn't valid UTF-8, with a sentence that says so, for a Settlement that doesn't fit on the
/// paper even at 1 : 25,000, with a sentence that names the paper, and when the column beside the
/// Plan can't hold everything even with the smallest text. Returns ErrorCode::NotEnoughMemory when
/// there isn't enough memory.
///
/// `progress` hears, on the calling thread, first the step Step::Plan, while it draws the Plan,
/// then Step::Encoding, while it writes the file, each with the share 0 when it starts and 1 when
/// it ends. When the host sets the flag `stop`, from any thread, it returns ErrorCode::Stopped and
/// nothing else. Without `stop`, or with a flag that is never set, the bytes are the same as
/// without it.
///
/// With `surroundings` that have any, those that MakeSurroundings made of this Settlement, the Plan
/// on the Map shows them as MakePlan does, and the legend has their line `Surroundings` in the
/// styles PlanStyle::Coloured and PlanStyle::ByEra. Without them, with a null pointer or with
/// Surroundings that have none, the bytes are the same as before they existed.
///
/// Preconditions: `settlement` was not moved from, and `surroundings`, when there are any, were
/// made of this Settlement or one equal to it: passing those of another Settlement is a mistake of
/// the host.
[[nodiscard]] Result<std::vector<std::uint8_t>>
MakeMap(const Settlement& settlement, const MapOptions& options, LogSink* logSink = nullptr,
        ProgressRef progress = {}, const std::atomic<bool>* stop = nullptr,
        const Surroundings* surroundings = nullptr) noexcept;

} // namespace CityGrammar
