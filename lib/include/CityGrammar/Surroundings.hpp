#pragma once

#include <CityGrammar/Progress.hpp>
#include <CityGrammar/Result.hpp>
#include <CityGrammar/Settlement.hpp>

#include <atomic>
#include <memory>

// The Surroundings of a finished Borough: the pale streets, Blocks and plain buildings beyond its
// edge, which show that the city goes on. They are a step of their own after MakeSettlement, as the
// 3D buildings are, because the Layout never knows them: after an edit, a host shows the new Plan
// first and the Surroundings after it. MakePlan, MakeMap, MakeGlb and MakeGround draw them when
// they get them (#400).

namespace CityGrammar {

class Executor;
class LogSink;
class Surroundings;

namespace Detail {
struct SurroundingsAccess;
} // namespace Detail

/// The Surroundings of one Settlement, as MakeSurroundings made them. What they hold is hidden, as
/// a Settlement's Layout is. They hold no pointer into the Settlement, so a host may keep them
/// after the Settlement is gone, and pass them on with an equal Settlement made again, such as one
/// read from its Settlement File. They can be moved but not copied. Surroundings that were moved
/// from have none.
class Surroundings final {
public:
    ~Surroundings();
    Surroundings(Surroundings&& other) noexcept;
    Surroundings& operator=(Surroundings&& other) noexcept;
    Surroundings(const Surroundings&) = delete;
    Surroundings& operator=(const Surroundings&) = delete;

    /// Whether there are any: false for a Settlement that isn't a Borough, and for Surroundings
    /// that were moved from. Passing Surroundings without any on to MakePlan, MakeMap, MakeGlb or
    /// MakeGround is the same as passing none.
    [[nodiscard]] bool Any() const noexcept;

private:
    friend struct Detail::SurroundingsAccess;
    class Data;

    explicit Surroundings(std::unique_ptr<Data> data) noexcept;

    std::unique_ptr<Data> mData;
};

/// The Surroundings of `settlement`: for a Borough, one more Phase of the Gründerzeit grown beyond
/// its edge, of which only its streets, its Blocks and its plain buildings are kept, as the spec
/// for river, railway and Borough (#94) describes them; for a Settlement that isn't a Borough, none
/// (Surroundings::Any is false), which isn't a mistake.
///
/// It changes neither `settlement` nor anything that a host asks of it: its Phases, its counts and
/// measures, what is at a point, and its Settlement File. The Surroundings' buildings never count
/// as its Main Buildings.
///
/// Its tasks run on `executor`, or on the calling thread when it is null, and the same Settlement
/// gives the same Surroundings with any number of threads. `progress` hears, on the calling thread,
/// the step Step::Surroundings with the share 0 when it starts and 1 when it ends, and none of the
/// steps that grow them. When the host sets the flag `stop`, from any thread, it returns soon with
/// ErrorCode::Stopped and nothing else. It logs under LogSource::Settlement to `logSink`, if there
/// is one: one line with the number of their Blocks and buildings and the time.
///
/// Returns ErrorCode::OutOfRange when no size of the Phase gives the land it asks for, as
/// MakeSettlement does for a later Phase, or when working out their land fails, which is our bug
/// and logs an error. Returns ErrorCode::NotEnoughMemory when there isn't enough memory to keep
/// them once they are grown. Running out of memory while they grow ends the program, as it does in
/// MakeSettlement, whose steps they use. Preconditions: `settlement` was not moved from, and it
/// isn't called from inside a task of `executor`.
[[nodiscard]] Result<Surroundings>
MakeSurroundings(const Settlement& settlement, Executor* executor, LogSink* logSink,
                 ProgressRef progress = {}, const std::atomic<bool>* stop = nullptr) noexcept;

} // namespace CityGrammar
