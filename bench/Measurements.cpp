#include "Measurements.hpp"

#include "Counters.hpp"
#include "HeapCount.hpp"
#include "Settlements.hpp"

#include <CityGrammar/Executor.hpp>
#include <CityGrammar/Export.hpp>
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

SettlementSettings SettingsOf(const BenchSettlement& settlement, std::uint64_t seed) {
    SettlementSettings settings{.mSeed = seed};
    for (const BenchPhase& phase : settlement.mPhases) {
        settings.mPhases.push_back(PhaseSettings{
            .mEra = std::string(phase.mEra),
            .mMainBuildings = phase.mMainBuildings,
            .mDistrictKind = phase.mDistrictKind.empty()
                                 ? std::nullopt
                                 : std::optional<std::string>(std::string(phase.mDistrictKind)),
            .mRank = phase.mRank});
    }
    return settings;
}

Result<Settlement> Make(const BenchSettlement& settlement, std::uint64_t seed, Executor* executor,
                        ProgressRef progress) {
    const std::vector<std::string_view> texts = RuleFileTexts();
    return MakeSettlement(SettingsOf(settlement, seed), texts, executor, nullptr, progress);
}

// What the exports start from: the Settlement of each seed, made on all threads, and its Plan
// and origin values.
struct Made {
    std::vector<Settlement> mSettlements;
    std::vector<Plan> mPlans;
    std::vector<std::vector<OriginValue>> mOriginValues;
};

// The Settlements that the exports of one Settlement of kSettlements start from. It keeps only
// those of the last one asked for, because the measurements run Settlement after Settlement, and
// makes them only when a measurement needs them.
class MadeSettlements {
public:
    explicit MadeSettlements(Executor& executor) noexcept : mExecutor(&executor) {}

    // Those of `settlement`, or the first error in making them.
    Result<const Made*> Of(const BenchSettlement& settlement) {
        if (mName == settlement.mName) {
            return &mMade;
        }
        mName = {};
        mMade = {};
        for (const std::uint64_t seed : kSeeds) {
            Result<Settlement> made = Make(settlement, seed, mExecutor, {});
            if (!made) {
                return Unexpected(made.error());
            }
            mMade.mPlans.push_back(MakePlan(made.value()));
            mMade.mOriginValues.push_back(OriginValuesOf(made.value()));
            mMade.mSettlements.push_back(std::move(made).value());
        }
        mName = settlement.mName;
        return &mMade;
    }

private:
    Executor* mExecutor;
    std::string_view mName;
    Made mMade;
};

// The size of what was made, when it is the bytes of a file.
std::optional<std::int64_t> FileBytes(const std::vector<std::uint8_t>& bytes) noexcept {
    return static_cast<std::int64_t>(bytes.size());
}
std::optional<std::int64_t> FileBytes(const Settlement& /*settlement*/) noexcept {
    return std::nullopt;
}
std::optional<std::int64_t> FileBytes(const Plan& /*plan*/) noexcept {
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

// Runs a measurement: `make(seedIndex, progress)` makes the thing for kSeeds[seedIndex] and
// returns it as a Result. Fills in the counters that RegisterMeasurements describes. `first` keeps
// the first run's findings between the calls that Google Benchmark makes, so it happens once.
template <class MakeFunction>
void Measure(benchmark::State& state, const MakeFunction& make, std::optional<FirstRun>& first) {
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

// The measurements that start from a Settlement that is made: `make(made, seedIndex, executor,
// progress)` makes the thing.
template <class MakeFunction>
void RegisterExport(std::string_view what, const BenchSettlement& settlement,
                    std::span<const Threads> threadsOfEach,
                    const std::shared_ptr<MadeSettlements>& made, const MakeFunction& make) {
    RegisterOnEach(what, settlement, threadsOfEach,
                   [&settlement, made, make](benchmark::State& state, Executor* executor,
                                             std::optional<FirstRun>& first) {
                       const Result<const Made*> from = made->Of(settlement);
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

} // namespace

bool TakeLargeOption(int& argc, char** argv) noexcept {
    if (argc < 1) {
        return false;
    }
    bool large = false;
    int kept = 1;
    for (int index = 1; index < argc; ++index) {
        if (std::string_view(argv[index]) == kLargeOption) {
            large = true;
        } else {
            argv[kept] = argv[index];
            ++kept;
        }
    }
    argc = kept;
    argv[argc] = nullptr;
    return large;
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
        RegisterExport("plan", settlement, oneThread, made,
                       [](const Made& start, std::size_t index, Executor* /*executor*/,
                          ProgressRef /*progress*/) {
                           return Succeeded(MakePlan(start.mSettlements.at(index)));
                       });
        RegisterExport("svg", settlement, oneThread, made,
                       [](const Made& start, std::size_t index, Executor* /*executor*/,
                          ProgressRef /*progress*/) {
                           return EncodeSvg(start.mPlans.at(index), kDefaultPlanSidePx,
                                            start.mOriginValues.at(index));
                       });
        RegisterExport(
            "png", settlement, bothThreads, made,
            [](const Made& start, std::size_t index, Executor* executor, ProgressRef /*progress*/) {
                return EncodePng(
                    RasterisePlan(start.mPlans.at(index), kDefaultPlanSidePx, executor),
                    start.mOriginValues.at(index));
            });
        RegisterExport("map", settlement, oneThread, made,
                       [](const Made& start, std::size_t index, Executor* /*executor*/,
                          ProgressRef /*progress*/) {
                           return MakeMap(start.mSettlements.at(index), MapOptions{});
                       });
        const std::array glbDetails = {std::pair{"glb_simpler", GlbDetail::Simpler},
                                       std::pair{"glb_walls_and_roofs", GlbDetail::WallsAndRoofs},
                                       std::pair{"glb_full", GlbDetail::Full}};
        for (const auto& glb : glbDetails) {
            const GlbDetail detail = glb.second;
            RegisterExport(glb.first, settlement, bothThreads, made,
                           [detail](const Made& start, std::size_t index, Executor* executor,
                                    ProgressRef progress) {
                               return MakeGlb(start.mSettlements.at(index),
                                              GlbOptions{.mDetail = detail}, executor, nullptr,
                                              progress);
                           });
        }
    }
}

} // namespace CityGrammar::Bench
