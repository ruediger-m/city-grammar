#pragma once

#include <CityGrammar/Plan.hpp>
#include <CityGrammar/Result.hpp>
#include <CityGrammar/SettlementSettings.hpp>

#include <atomic>
#include <concepts>
#include <cstdint>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <type_traits>
#include <vector>

// Making a Settlement from its settings and the Rule Files, and drawing its Plan.

namespace CityGrammar {

class Executor;
class LogSink;
class Settlement;

namespace Detail {
struct SettlementAccess;
} // namespace Detail

/// A step of making a Settlement, in the order they run (ADR 0004), then the steps of exporting
/// one. Later versions may add steps, so a host has to cope with one it doesn't know.
enum class Step : std::uint8_t {
    /// The Centre, the Main Streets and the District of each Phase.
    Growth,
    /// The smaller streets of each District. The first Phase gets them with its Growth.
    Streets,
    /// The Blocks between the streets.
    Blocks,
    /// The Blocks cut into Lots.
    Lots,
    /// The Footprints on the Lots.
    Placement,
    /// Exporting: the buildings in 3D.
    Buildings,
    /// Exporting: the ground, the walls on open land and the trees in 3D.
    Ground,
    /// Exporting: the objects put together and written as the bytes of a file.
    Encoding,
};

/// The step's name, such as "Growth", for progress bars and logs. A value that is not one of the
/// steps gives "Unknown".
[[nodiscard]] std::string_view ToString(Step step) noexcept;

/// How far the work of making a Settlement is. Later versions may add members, such as the Phase
/// that the step works on, without a change to the hosts that hear it.
struct Progress {
    /// The step that is running.
    Step mStep = Step::Growth;
    /// How much of the step is done, from 0 to 1.
    double mShare = 0.0;

    friend constexpr bool operator==(const Progress&, const Progress&) noexcept = default;
};

/// A reference to what hears the progress of making a Settlement: anything callable as
/// `void(const Progress& progress)`. Like TaskRef, it doesn't own what it refers to, so it must not
/// outlive the callable it was made from. One made with no callable hears nothing.
class ProgressRef final {
public:
    /// Refers to nothing: calling it does nothing.
    ProgressRef() noexcept = default;

    /// Refers to `function`, which is called on the thread that makes the Settlement. It must not
    /// throw. The conversion is implicit, so a lambda passes straight to MakeSettlement.
    template <class Function>
        requires(!std::same_as<std::remove_cvref_t<Function>, ProgressRef> &&
                 std::invocable<const Function&, const Progress&>)
    ProgressRef(const Function& function) noexcept
        : mFunction(std::addressof(function)), mCall(&CallFunction<Function>) {}

    /// Tells the callable how far the work is.
    void operator()(const Progress& progress) const noexcept {
        if (mCall != nullptr) {
            mCall(mFunction, progress);
        }
    }

private:
    template <class Function>
    static void CallFunction(const void* function, const Progress& progress) noexcept {
        (*static_cast<const Function*>(function))(progress);
    }

    const void* mFunction = nullptr;
    void (*mCall)(const void* function, const Progress& progress) noexcept = nullptr;
};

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
/// Returns ErrorCode::RuleFileInvalid for the first mistake in a Rule File, with its line, column
/// and key path as ReadRuleFile gives them, and the Rule File's place in `ruleFiles` as
/// Error::mRuleFile. Its message doesn't name the Rule File. Returns ErrorCode::OutOfRange for a
/// mistake in the settings, with its key path, such as "phases[0].main_buildings"; for a distance
/// or width of the river or the railway outside its limits, with the key path "river.distance",
/// "river.width" or "railway.distance"; for settings with a river and more than one Phase, or a
/// first Phase of another Era than the Pre-industrial, with the key path "river", and with a
/// railway, with the key path "railway", which can't be made yet; and for a mistake that a step
/// finds in the values of a Rule File, such as a District Kind without
/// `main_buildings_per_100_m`, or when no size of a later Phase gives the land it asks for.
/// Returns ErrorCode::Stopped when it was stopped. Preconditions: it isn't called from inside a
/// task of `executor`, and the texts of `ruleFiles` stay valid until it returns.
[[nodiscard]] Result<Settlement> MakeSettlement(const SettlementSettings& settings,
                                                std::span<const std::string_view> ruleFiles,
                                                Executor* executor, LogSink* logSink,
                                                ProgressRef progress = {},
                                                const std::atomic<bool>* stop = nullptr) noexcept;

/// The Plan of `settlement` in the style of `options`, with a scale bar below it when they ask
/// for one. Without options it is the coloured Plan with a scale bar. When the land of the streets
/// can't be worked out, which is our bug, it logs an error under `LogSource::Plan` to `logSink`,
/// if there is one, and leaves that land out. Preconditions: `settlement` was not moved from, and
/// the style is one of the values of PlanStyle.
[[nodiscard]] Plan MakePlan(const Settlement& settlement, const PlanOptions& options = {},
                            LogSink* logSink = nullptr) noexcept;

} // namespace CityGrammar
