#pragma once

#include <CityGrammar/Plan.hpp>
#include <CityGrammar/Progress.hpp>
#include <CityGrammar/Result.hpp>
#include <CityGrammar/SettlementSettings.hpp>

#include <atomic>
#include <cstdint>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <vector>

// Making a Settlement from its settings and the Rule Files, and drawing its Plan.

namespace CityGrammar {

class Executor;
class LogSink;
class Settlement;
class Surroundings;

namespace Detail {
struct SettlementAccess;
} // namespace Detail

/// What a host learns of one Phase of a Settlement.
struct SettlementPhase {
    /// The name of its Era, as its Rule File spells it, such as "Pre-industrial".
    std::string mEra = {};
    /// The Rank it ends with.
    Rank mRank = Rank::Village;
    /// The District Kinds of its Districts, as its Era's Rule File names them, in the order of the
    /// Districts.
    std::vector<std::string> mDistrictKinds = {};
    /// How many Main Buildings it asked for.
    std::int64_t mMainBuildingsAsked = 0;
    /// How many Main Buildings it made.
    std::int64_t mMainBuildingsMade = 0;

    friend bool operator==(const SettlementPhase&, const SettlementPhase&) = default;
};

/// A Settlement that MakeSettlement made. It keeps its Layout, which no host sees yet, and beside
/// it what it was made from: its settings, its Rule Files as they were read, and for each Phase
/// whether its Rule File is the built-in one of its Era, byte for byte, so that it can be exported.
/// It answers what a host needs to show of it. It can be moved but not copied. A Settlement that
/// was moved from has no Phases, and must not be drawn.
class Settlement final {
public:
    ~Settlement();
    Settlement(Settlement&& other) noexcept;
    Settlement& operator=(Settlement&& other) noexcept;
    Settlement(const Settlement&) = delete;
    Settlement& operator=(const Settlement&) = delete;

    /// Its Phases, oldest first.
    [[nodiscard]] std::span<const SettlementPhase> Phases() const noexcept;

private:
    friend struct Detail::SettlementAccess;
    class Data;

    explicit Settlement(std::unique_ptr<Data> data) noexcept;

    std::unique_ptr<Data> mData;
};

/// Makes a Settlement from `settings`, with the Rule Files whose texts are `ruleFiles`, such as
/// the mText of each of BuiltInRuleFiles(), or a host's own.
///
/// It reads the Rule Files and resolves the settings, then runs the steps on each Phase, oldest
/// first. On the first Phase: Growth, which lays out its streets too and the land of the Amenities
/// at its Centre, Blocks, Lots and Placement. With a river, Growth lays it out too: the first Phase
/// gives up the land of the river and what lies behind it, and grows larger in return, and an info
/// record says so when the river had to move outwards, away from the Amenities at the Centre. Lots
/// also gives the churchyard and the town hall their Lots, and the green and the rest of the market
/// square their open land. Placement builds on every Lot, the church and the town hall too, and
/// then plants the trees: orchards on the farms, and trees in the churchyard and on the green. On
/// each later Phase: Growth, which lays out its Main Streets, its outline, its streets and its
/// Districts, and takes as much land as the Main Buildings it asks for need; Blocks, which also
/// gives its Amenities their Blocks and Lots and cuts off the corners of its Blocks; Lots; and
/// Placement, which builds on every Lot, plants the trees and furnishes the squares, parks and
/// cemeteries. No Phase changes what an older one made (ADR 0005). After each Phase it counts the
/// Main Buildings that the Phase made, those of its Amenities among them. Each step runs its tasks
/// on `executor`, or on the calling thread when it is null, and the number of threads never changes
/// the Settlement (ADR 0001). The library starts no threads of its own (ADR 0002).
///
/// `progress` hears, on the calling thread, each step of each Phase with the share 0 when it starts
/// and 1 when it ends. Today it hears no share in between, but later versions may tell it some.
/// The share never goes down while a step runs. When the host sets the flag `stop`, from any
/// thread, every step stops soon, executor tasks skip their work, and MakeSettlement returns
/// ErrorCode::Stopped and nothing else. It writes one info record for each Phase made and one for
/// the whole Settlement, and a debug record for each step with its time, under
/// `LogSource::Settlement` to `logSink`, if there is one, and a warning that names each Amenity
/// that is due but found no room, or no room for its building.
///
/// Returns ErrorCode::RuleFileInvalid for the first mistake in the language of a Rule File, with
/// its line, column and key path as ReadRuleFile gives them, and the Rule File's place in
/// `ruleFiles` as Error::mRuleFile. Once all are read, and before the settings are resolved, it
/// returns the same for the first thing that a Rule File that a Phase uses lacks, as CheckRuleFile
/// finds it: that of the earliest Phase's Rule File first. A Rule File that no Phase uses isn't
/// checked. Then no step runs and `progress` hears nothing. Its message doesn't name the Rule
/// File. Returns ErrorCode::OutOfRange for a mistake in the settings, with its key path, such as
/// "phases[0].main_buildings"; for a distance or width of the river or the railway outside its
/// limits, with the key path "river.distance", "river.width" or "railway.distance"; for settings
/// with a river and more than one Phase, or a first Phase of another Era than the Pre-industrial,
/// with the key path "river", and with a railway, with the key path "railway", which can't be made
/// yet; and for a mistake that a step finds in the values of a Rule File with certain facts, such
/// as a width of 0 at one Rank, or a first Phase of a District Kind with only
/// `main_buildings_per_hectare`, or when no size of a later Phase gives the land it asks for.
/// Returns ErrorCode::Stopped when it was stopped.
///
/// After an edit, the host may pass the Settlement it made before as `last`. The host doesn't say
/// what it edited: MakeSettlement compares, takes over from `last` every Phase, from the first,
/// that nothing it was made from has changed for, and of the next Phases the streets and Blocks
/// that nothing they were made from has changed for, and makes only the rest. Each Phase has two
/// halves: Growth, Streets and Blocks, then Lots and Placement. Phase p is taken over whole when
/// every Phase before it is, and these are the same as when `last` was made: the seed, whether it
/// is a Borough, the Region, the river and the railway; the Phase as the settings resolve it, its
/// Era by name, its District Kind, its Rank and the Main Buildings it and those before it ask for;
/// and what either half of it or of a Phase before it reads of the Rule Files. Its first half is
/// taken over, and its Lots and Placement made again, when the first half of every Phase before it
/// is taken over, these settings and the Phase are the same, and so is what its first half reads:
/// of the Rule Files of it and of the Phases before it, `streets`, how many Main Buildings fit,
/// whether the short sides of Blocks get Lots, all of `lots` where it cuts them by draws, as at the
/// village edge, whether Blocks stay whole as one Lot, the Amenities, `belongs`, and the choices
/// and values of Sliders that these name; and of the Phases before it, their Lots, the outlines of
/// their buildings, and which Blocks have open land or walls. Else the whole Phase is made again,
/// and so is every later one. Nothing counts that no step reads: comments, labels, the limits and
/// step of a Slider, where anything stands in a Rule File or where the Rule File stands in
/// `ruleFiles`, a Slider that nothing names, and what only the 3D buildings read, the colours, the
/// sizes and the rules of `[kind.buildings]` and `tower_top`. So a Phase added at the end, or the
/// last one taken away, keeps every other Phase; a change to a Phase keeps those before it; a
/// change to Placement or the Lots of an Era keeps the Phases before the first of it and the
/// streets and Blocks of that one, and of later ones while what they read stays the same; a change
/// to what Growth, Streets or Blocks read keeps only the Phases before; and a change to the seed,
/// the Borough, the Region, the river or the railway keeps none. The result is always the same as
/// without `last`: the same Phases, the same answers and the same exports. It keeps the new
/// settings, Rule Files and texts, also for a Phase taken over, so a later question about a rule
/// finds its line in the texts as they are now. It reads every Rule File, checks that those the
/// Phases use are complete and resolves every Phase first, so its mistakes come as without `last`,
/// even when every Phase would be kept. `progress` hears only the steps that it makes, and the log
/// has no record of a Phase that was taken over whole, but one info record at the end that says
/// how many were, of how many more the streets and Blocks, and how long comparing took. The
/// warnings about Amenities without room come for every Phase. It never changes `last`, not even
/// when it is stopped or returns a mistake, and the new Settlement doesn't depend on it: the host
/// may throw `last` away afterwards. Without `last`, it makes every Phase.
///
/// Preconditions: it isn't called from inside a task of `executor`, the texts of `ruleFiles` stay
/// valid until it returns, and `last`, when there is one, was not moved from and stays valid until
/// it returns.
[[nodiscard]] Result<Settlement>
MakeSettlement(const SettlementSettings& settings, std::span<const std::string_view> ruleFiles,
               Executor* executor, LogSink* logSink, ProgressRef progress = {},
               const std::atomic<bool>* stop = nullptr, const Settlement* last = nullptr) noexcept;

/// The Plan of `settlement` in the style of `options`, with a scale bar below it when they ask
/// for one. Without options it is the coloured Plan with a scale bar. When the land of the streets
/// can't be worked out, which is our bug, it logs an error under `LogSource::Plan` to `logSink`,
/// if there is one, and leaves that land out.
///
/// `progress` hears, on the calling thread, the step Step::Plan with the share 0 when it starts
/// and 1 when it is done. When the host sets the flag `stop`, from any thread, it returns soon with
/// the shapes it has so far, the first ones of the whole Plan, without the share 1, and logs
/// nothing more. Such a Plan is incomplete, and the caller tells it from the flag: it may lack its
/// area and its scale bar, so it isn't drawn. Stopped before it begins, or while the host hears
/// the share 0, it is an empty Plan. Without `stop`, or with a flag that is never set, the Plan is
/// the same as without it.
///
/// With `surroundings` that have any, those that MakeSurroundings made of this Settlement, the
/// styles PlanStyle::Coloured and PlanStyle::ByEra draw them too, in the layer `surroundings` at
/// the bottom, and the area that the Plan shows reaches as far as what is drawn of them.
/// PlanStyle::BlackPlan leaves them out. Without them, with a null pointer or with Surroundings
/// that have none, the Plan is the same as before they existed.
///
/// Preconditions: `settlement` was not moved from, the style is one of the values of PlanStyle,
/// and `surroundings`, when there are any, were made of this Settlement or one equal to it:
/// passing those of another Settlement is a mistake of the host.
[[nodiscard]] Plan MakePlan(const Settlement& settlement, const PlanOptions& options = {},
                            LogSink* logSink = nullptr, ProgressRef progress = {},
                            const std::atomic<bool>* stop = nullptr,
                            const Surroundings* surroundings = nullptr) noexcept;

} // namespace CityGrammar
