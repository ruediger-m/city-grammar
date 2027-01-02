#include "Measurements.hpp"

#include "Counters.hpp"
#include "Edits.hpp"
#include "HeapCount.hpp"
#include "Settlements.hpp"

#include <CityGrammar/Buildings.hpp>
#include <CityGrammar/Executor.hpp>
#include <CityGrammar/Export.hpp>
#include <CityGrammar/Ground.hpp>
#include <CityGrammar/Plan.hpp>
#include <CityGrammar/Result.hpp>
#include <CityGrammar/RuleFiles.hpp>
#include <CityGrammar/Settlement.hpp>
#include <CityGrammar/SettlementSettings.hpp>

#include <benchmark/benchmark.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace CityGrammar::Bench {

namespace {

using Clock = std::chrono::steady_clock;

// The texts of the built-in Rule Files, as MakeSettlement takes them.
std::vector<std::string_view> RuleFileTexts() {
    std::vector<std::string_view> texts;
    for (const BuiltInRuleFile& file : BuiltInRuleFiles()) {
        texts.push_back(file.mText);
    }
    return texts;
}

Result<Settlement> Make(const BenchSettlement& settlement, std::uint64_t seed, Executor* executor,
                        ProgressRef progress) {
    const std::vector<std::string_view> texts = RuleFileTexts();
    return MakeSettlement(SettingsOf(settlement, seed), texts, executor, nullptr, progress);
}

// What the exports and the edits start from: the Settlement of each seed, made on all threads,
// and, when a measurement needs them, its Plan and origin values, and its 3D buildings in the level
// `simpler` and its ground, each made on all threads without a last result.
struct Made {
    std::vector<MadeFrom> mFrom;
    std::vector<Settlement> mSettlements;
    std::vector<Plan> mPlans;
    std::vector<std::vector<OriginValue>> mOriginValues;
    std::vector<BuildingsOfSettlement> mBuildings;
    std::vector<GroundOfSettlement> mGround;
};

// What of Made a measurement needs beside the Settlements.
struct Needs {
    bool mPlans = false;
    bool m3d = false;
};

// The Settlements that the exports and edits of one Settlement of kSettlements start from. It keeps
// only those of the last one asked for, because the measurements run Settlement after Settlement,
// and makes only what a measurement needs, when it needs it.
class MadeSettlements {
public:
    explicit MadeSettlements(Executor& executor) noexcept : mExecutor(&executor) {}

    // Those of `settlement`, with what `needs` asks for, or the first error in making them.
    Result<const Made*> Of(const BenchSettlement& settlement, Needs needs) {
        if (mName != settlement.mName) {
            mName = {};
            mMade = {};
            for (const std::uint64_t seed : kSeeds) {
                MadeFrom from = MadeFromOf(settlement, seed);
                const std::vector<std::string_view> texts = TextsOf(from);
                Result<Settlement> made = MakeSettlement(from.mSettings, texts, mExecutor, nullptr);
                if (!made) {
                    mMade = {};
                    return Unexpected(made.error());
                }
                mMade.mSettlements.push_back(std::move(made).value());
                mMade.mFrom.push_back(std::move(from));
            }
            mName = settlement.mName;
        }
        if (needs.mPlans && mMade.mPlans.empty()) {
            for (const Settlement& made : mMade.mSettlements) {
                mMade.mPlans.push_back(MakePlan(made));
                mMade.mOriginValues.push_back(OriginValuesOf(made));
            }
        }
        if (needs.m3d && mMade.mBuildings.empty()) {
            std::vector<BuildingsOfSettlement> buildingsOfEach;
            std::vector<GroundOfSettlement> groundOfEach;
            for (const Settlement& made : mMade.mSettlements) {
                Result<BuildingsOfSettlement> buildings =
                    MakeBuildings(made, GlbDetail::Simpler, mExecutor, nullptr);
                if (!buildings) {
                    return Unexpected(buildings.error());
                }
                Result<GroundOfSettlement> ground = MakeGround(made, mExecutor, nullptr);
                if (!ground) {
                    return Unexpected(ground.error());
                }
                buildingsOfEach.push_back(std::move(buildings).value());
                groundOfEach.push_back(std::move(ground).value());
            }
            mMade.mBuildings = std::move(buildingsOfEach);
            mMade.mGround = std::move(groundOfEach);
        }
        return &mMade;
    }

private:
    Executor* mExecutor;
    std::string_view mName;
    Made mMade;
};

// What an edit makes until the Plan can be drawn again.
struct EditedPlan {
    Settlement mSettlement;
    Plan mPlan;
};

// What an edit makes until the 3D view is complete.
struct Edited3d {
    EditedPlan mPlan;
    BuildingsOfSettlement mBuildings;
    GroundOfSettlement mGround;
};

// What an edit starts from, for one seed: what the Settlement is made from after the edit, as
// MakeSettlement takes it.
struct EditStart {
    MadeFrom mFrom;
    std::vector<std::string_view> mTexts;
};

// What each seed of `made` was made from, after `edit`, or the first error of ApplyEdit, with the
// edit's name in its message. Each start's texts point into its MadeFrom, so `starts` is reserved
// first, and never moves them.
Result<std::vector<EditStart>> EditsOf(const Made& made, const BenchEdit& edit) {
    std::vector<EditStart> starts;
    starts.reserve(made.mFrom.size());
    for (const MadeFrom& from : made.mFrom) {
        Result<MadeFrom> edited = ApplyEdit(edit.mKind, from);
        if (!edited) {
            Error error = std::move(edited).error();
            error.mMessage = "The edit " + std::string(edit.mName) + ": " + error.mMessage;
            return Unexpected(std::move(error));
        }
        EditStart& start =
            starts.emplace_back(EditStart{.mFrom = std::move(edited).value(), .mTexts = {}});
        start.mTexts = TextsOf(start.mFrom);
    }
    return starts;
}

// The size of what was made, when it is the bytes of a file.
std::optional<std::int64_t> FileBytes(const std::vector<std::uint8_t>& bytes) noexcept {
    return static_cast<std::int64_t>(bytes.size());
}
// Anything else isn't a file.
template <class T>
std::optional<std::int64_t> FileBytes(const T& /*made*/) noexcept {
    return std::nullopt;
}

// Plain values, which can't fail, as a Result, so that every measurement looks alike.
template <class T>
Result<T> Succeeded(T value) {
    return value;
}

// What the first run of a measurement learns, before the timed ones.
struct FirstRun {
    std::int64_t mPeakHeapBytes = 0;
    std::optional<std::int64_t> mFileBytes;
};

// Whether Google Benchmark's time of an iteration includes throwing away what was made. The
// time of each seed never does. An edit's doesn't, as #386 asks; the others' do, as they did
// before, so that older runs still compare.
enum class Teardown : std::uint8_t {
    Timed,
    Untimed,
};

// Runs a measurement: `make(seedIndex, progress)` makes the thing for kSeeds[seedIndex] and
// returns it as a Result. Fills in the counters that RegisterMeasurements describes. `first` keeps
// the first run's findings between the calls that Google Benchmark makes, so it happens once.
template <class MakeFunction>
void Measure(benchmark::State& state, const MakeFunction& make, std::optional<FirstRun>& first,
             Teardown teardown = Teardown::Timed) {
    if (!first.has_value()) {
        FirstRun found;
        for (std::size_t index = 0; index < kSeeds.size(); ++index) {
            StartHeapCount();
            auto made = make(index, ProgressRef());
            found.mPeakHeapBytes = std::max(found.mPeakHeapBytes, StopHeapCount());
            if (!made) {
                state.SkipWithError("seed " + std::to_string(kSeeds.at(index)) + ": " +
                                    made.error().mMessage);
                return;
            }
            if (const std::optional<std::int64_t> bytes = FileBytes(made.value())) {
                found.mFileBytes = std::max(found.mFileBytes.value_or(0), *bytes);
            }
        }
        first = found;
    }

    std::array<double, kSeeds.size()> timeSOfEachSeed{};
    std::map<std::string, double> timeSOfEachStep;
    std::optional<Clock::time_point> stepStart;
    const auto hearStep = [&](const Progress& progress) {
        const Clock::time_point now = Clock::now();
        if (progress.mShare <= 0.0) {
            stepStart = now;
        } else if (progress.mShare >= 1.0 && stepStart.has_value()) {
            timeSOfEachStep[std::string(ToString(progress.mStep))] +=
                std::chrono::duration<double>(now - *stepStart).count();
            stepStart.reset();
        }
    };
    for (auto _ : state) {
        for (std::size_t index = 0; index < kSeeds.size(); ++index) {
            const Clock::time_point start = Clock::now();
            auto made = make(index, ProgressRef(hearStep));
            const Clock::time_point end = Clock::now();
            benchmark::DoNotOptimize(made);
            if (!made) {
                state.SkipWithError(made.error().mMessage);
                return;
            }
            timeSOfEachSeed.at(index) += std::chrono::duration<double>(end - start).count();
            if (teardown == Teardown::Untimed) {
                state.PauseTiming();
                {
                    // Takes what was made, and throws it away at the end of this block.
                    const auto thrownAway = std::move(made);
                }
                state.ResumeTiming();
            }
        }
    }

    for (std::size_t index = 0; index < kSeeds.size(); ++index) {
        state.counters[std::string(kSeedCounterPrefix) + std::to_string(kSeeds.at(index))] =
            benchmark::Counter(timeSOfEachSeed.at(index), benchmark::Counter::kAvgIterations);
    }
    for (const auto& [step, seconds] : timeSOfEachStep) {
        state.counters[std::string(kStepCounterPrefix) + step] = benchmark::Counter(
            seconds / static_cast<double>(kSeeds.size()), benchmark::Counter::kAvgIterations);
    }
    state.counters[std::string(kPeakHeapCounter)] =
        benchmark::Counter(static_cast<double>(first->mPeakHeapBytes),
                           benchmark::Counter::kDefaults, benchmark::Counter::kIs1024);
    if (first->mFileBytes.has_value()) {
        state.counters[std::string(kFileCounter)] =
            benchmark::Counter(static_cast<double>(*first->mFileBytes),
                               benchmark::Counter::kDefaults, benchmark::Counter::kIs1024);
    }
}

struct Threads {
    std::string_view mName;
    Executor* mExecutor;
};

// Registers the measurement `what` of `settlement` on each of `threadsOfEach`, named as
// RegisterMeasurements says: `run(state, executor, first)` runs it with the executor of its
// threads, for Measure.
template <class RunFunction>
void RegisterOnEach(std::string_view what, const BenchSettlement& settlement,
                    std::span<const Threads> threadsOfEach, const RunFunction& run) {
    for (const Threads& threads : threadsOfEach) {
        auto first = std::make_shared<std::optional<FirstRun>>();
        const std::string name = std::string(what) + "/" + std::string(settlement.mName) + "/" +
                                 std::string(threads.mName);
        // Neither manual nor real time, whose names would end in `/manual_time` or `/real_time`.
        // Google Benchmark's real time is the wall-clock time anyway.
        benchmark::RegisterBenchmark(name, [run, executor = threads.mExecutor,
                                            first](benchmark::State& state) {
            run(state, executor, *first);
        })->Unit(benchmark::kMillisecond);
    }
}

// The measurements that start from a Settlement that is made, with what `needs` asks for:
// `make(made, seedIndex, executor, progress)` makes the thing.
template <class MakeFunction>
void RegisterExport(std::string_view what, const BenchSettlement& settlement,
                    std::span<const Threads> threadsOfEach,
                    const std::shared_ptr<MadeSettlements>& made, Needs needs,
                    const MakeFunction& make) {
    RegisterOnEach(what, settlement, threadsOfEach,
                   [&settlement, made, needs, make](benchmark::State& state, Executor* executor,
                                                    std::optional<FirstRun>& first) {
                       const Result<const Made*> from = made->Of(settlement, needs);
                       if (!from) {
                           state.SkipWithError(from.error().mMessage);
                           return;
                       }
                       const Made& start = *from.value();
                       Measure(
                           state,
                           [&](std::size_t index, ProgressRef progress) {
                               return make(start, index, executor, progress);
                           },
                           first);
                   });
}

// The two measurements of `edit` on `settlement`, `edit_plan_` and `edit_3d_` and its name, as
// RegisterMeasurements says.
void RegisterEdit(const BenchEdit& edit, const BenchSettlement& settlement,
                  std::span<const Threads> threadsOfEach,
                  const std::shared_ptr<MadeSettlements>& made) {
    for (const bool threeD : {false, true}) {
        const std::string what =
            std::string(threeD ? kEdit3dPrefix : kEditPlanPrefix) + std::string(edit.mName);
        RegisterOnEach(
            what, settlement, threadsOfEach,
            [&edit, &settlement, made, threeD](benchmark::State& state, Executor* executor,
                                               std::optional<FirstRun>& first) {
                const Result<const Made*> from = made->Of(settlement, Needs{.m3d = threeD});
                if (!from) {
                    state.SkipWithError(from.error().mMessage);
                    return;
                }
                const Made& start = *from.value();
                const Result<std::vector<EditStart>> edits = EditsOf(start, edit);
                if (!edits) {
                    state.SkipWithError(edits.error().mMessage);
                    return;
                }
                // MakeSettlement with the last Settlement, then MakePlan.
                const auto remakePlan = [&](std::size_t index,
                                            ProgressRef progress) -> Result<EditedPlan> {
                    const EditStart& edited = edits.value().at(index);
                    Result<Settlement> remade =
                        MakeSettlement(edited.mFrom.mSettings, edited.mTexts, executor, nullptr,
                                       progress, nullptr, &start.mSettlements.at(index));
                    if (!remade) {
                        return Unexpected(std::move(remade).error());
                    }
                    Plan plan = MakePlan(remade.value(), {}, nullptr, progress);
                    return EditedPlan{.mSettlement = std::move(remade).value(),
                                      .mPlan = std::move(plan)};
                };
                if (!threeD) {
                    Measure(state, remakePlan, first, Teardown::Untimed);
                    return;
                }
                Measure(
                    state,
                    [&](std::size_t index, ProgressRef progress) -> Result<Edited3d> {
                        Result<EditedPlan> remade = remakePlan(index, progress);
                        if (!remade) {
                            return Unexpected(std::move(remade).error());
                        }
                        const Settlement& edited = remade.value().mSettlement;
                        Result<BuildingsOfSettlement> buildings =
                            MakeBuildings(edited, GlbDetail::Simpler, executor, nullptr,
                                          &start.mBuildings.at(index), progress);
                        if (!buildings) {
                            return Unexpected(std::move(buildings).error());
                        }
                        Result<GroundOfSettlement> ground = MakeGround(
                            edited, executor, nullptr, &start.mGround.at(index), progress);
                        if (!ground) {
                            return Unexpected(std::move(ground).error());
                        }
                        return Edited3d{.mPlan = std::move(remade).value(),
                                        .mBuildings = std::move(buildings).value(),
                                        .mGround = std::move(ground).value()};
                    },
                    first, Teardown::Untimed);
            });
    }
}

} // namespace

bool TakeOption(int& argc, char** argv, std::string_view option) noexcept {
    if (argc < 1) {
        return false;
    }
    bool found = false;
    int kept = 1;
    for (int index = 1; index < argc; ++index) {
        if (std::string_view(argv[index]) == option) {
            found = true;
        } else {
            argv[kept] = argv[index];
            ++kept;
        }
    }
    argc = kept;
    argv[argc] = nullptr;
    return found;
}

bool TakeLargeOption(int& argc, char** argv) noexcept {
    return TakeOption(argc, argv, kLargeOption);
}

std::string LeftOutNote() {
    std::string names;
    for (const BenchSettlement& settlement : kSettlements) {
        if (settlement.mLarge) {
            names += (names.empty() ? "" : ", ") + std::string(settlement.mName);
        }
    }
    return "Leaves out the large Settlements " + names + ", which can take minutes: add " +
           std::string(kLargeOption) + " to measure them.";
}

void RegisterMeasurements(Executor& allThreads, bool large) {
    const std::array bothThreads = {Threads{.mName = "one_thread", .mExecutor = nullptr},
                                    Threads{.mName = "all_threads", .mExecutor = &allThreads}};
    const std::span<const Threads> oneThread(bothThreads.data(), 1);
    const std::span<const Threads> allThreadsOnly(bothThreads.data() + 1, 1);
    const auto made = std::make_shared<MadeSettlements>(allThreads);

    for (const BenchSettlement& settlement : kSettlements) {
        if (settlement.mLarge && !large) {
            continue;
        }
        RegisterOnEach("settlement", settlement, bothThreads,
                       [&settlement](benchmark::State& state, Executor* executor,
                                     std::optional<FirstRun>& first) {
                           Measure(
                               state,
                               [&](std::size_t index, ProgressRef progress) {
                                   return Make(settlement, kSeeds.at(index), executor, progress);
                               },
                               first);
                       });
        RegisterExport("plan", settlement, oneThread, made, Needs{},
                       [](const Made& start, std::size_t index, Executor* /*executor*/,
                          ProgressRef /*progress*/) {
                           return Succeeded(MakePlan(start.mSettlements.at(index)));
                       });
        RegisterExport("svg", settlement, oneThread, made, Needs{.mPlans = true},
                       [](const Made& start, std::size_t index, Executor* /*executor*/,
                          ProgressRef /*progress*/) {
                           return EncodeSvg(start.mPlans.at(index), kDefaultPlanSidePx,
                                            start.mOriginValues.at(index));
                       });
        RegisterExport(
            "png", settlement, bothThreads, made, Needs{.mPlans = true},
            [](const Made& start, std::size_t index, Executor* executor, ProgressRef /*progress*/) {
                return EncodePng(
                    RasterisePlan(start.mPlans.at(index), kDefaultPlanSidePx, executor),
                    start.mOriginValues.at(index));
            });
        RegisterExport("map", settlement, oneThread, made, Needs{},
                       [](const Made& start, std::size_t index, Executor* /*executor*/,
                          ProgressRef /*progress*/) {
                           return MakeMap(start.mSettlements.at(index), MapOptions{});
                       });
        const std::array glbDetails = {std::pair{"glb_simpler", GlbDetail::Simpler},
                                       std::pair{"glb_walls_and_roofs", GlbDetail::WallsAndRoofs},
                                       std::pair{"glb_full", GlbDetail::Full}};
        for (const auto& glb : glbDetails) {
            const GlbDetail detail = glb.second;
            RegisterExport(glb.first, settlement, bothThreads, made, Needs{},
                           [detail](const Made& start, std::size_t index, Executor* executor,
                                    ProgressRef progress) {
                               return MakeGlb(start.mSettlements.at(index),
                                              GlbOptions{.mDetail = detail}, executor, nullptr,
                                              progress);
                           });
        }
        RegisterExport(
            "buildings", settlement, bothThreads, made, Needs{},
            [](const Made& start, std::size_t index, Executor* executor, ProgressRef progress) {
                return MakeBuildings(start.mSettlements.at(index), GlbDetail::Simpler, executor,
                                     nullptr, nullptr, progress);
            });
        RegisterExport(
            "ground", settlement, bothThreads, made, Needs{},
            [](const Made& start, std::size_t index, Executor* executor, ProgressRef progress) {
                return MakeGround(start.mSettlements.at(index), executor, nullptr, nullptr,
                                  progress);
            });
        if (settlement.mEdited) {
            for (const BenchEdit& edit : kEdits) {
                RegisterEdit(edit, settlement, allThreadsOnly, made);
            }
        }
    }
}

} // namespace CityGrammar::Bench
