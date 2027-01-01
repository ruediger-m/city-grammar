// Says how long each export of the Plan takes, and how long it takes at most from setting the
// flag `stop` until it returns: MakePlan, RasterisePlan, EncodePng and EncodeSvg, for pictures of
// 4,096 and 16,384 pixels, and MakeMap. It makes the largest Settlement that one Phase can be, a
// village of 350 Main Buildings, draws on a pool of 4 threads, and sets the flag from a thread of
// its own at kStopPoints moments spread over the time a call takes. Not a test: run it by hand,
// best with the preset `linux`, which builds with optimisation.
//
//     out/build/linux/tests/city-grammar-export-speed

#include <CityGrammar/Executor.hpp>
#include <CityGrammar/Export.hpp>
#include <CityGrammar/Plan.hpp>
#include <CityGrammar/Result.hpp>
#include <CityGrammar/RuleFiles.hpp>
#include <CityGrammar/Settlement.hpp>
#include <CityGrammar/SettlementSettings.hpp>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <format>
#include <iostream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

namespace {

using CityGrammar::Plan;
using CityGrammar::PlanImage;
using CityGrammar::Result;
using CityGrammar::Settlement;
using Clock = std::chrono::steady_clock;
using Milliseconds = std::chrono::duration<double, std::milli>;

// How many moments over the time of a call the flag is set at, to find the longest wait.
constexpr int kStopPoints = 16;

Settlement LargestSettlement(CityGrammar::Executor& executor) {
    std::vector<std::string_view> texts;
    for (const CityGrammar::BuiltInRuleFile& file : CityGrammar::BuiltInRuleFiles()) {
        texts.push_back(file.mText);
    }
    Result<Settlement> made = CityGrammar::MakeSettlement(
        {.mSeed = 1, .mPhases = {{.mEra = "Pre-industrial", .mMainBuildings = 350}}}, texts,
        &executor, nullptr);
    if (!made.has_value()) {
        throw std::runtime_error(made.error().mMessage);
    }
    return std::move(made).value();
}

// How long `call(stop)` takes without being stopped, the shorter of two runs, and the longest
// time from setting the flag until it returned, over kStopPoints moments spread over that time.
template <class Call>
void Time(std::string_view name, const Call& call) {
    Milliseconds whole = Milliseconds::max();
    for (int run = 0; run < 2; ++run) {
        const Clock::time_point start = Clock::now();
        (void)call(nullptr);
        whole = std::min(whole, Milliseconds(Clock::now() - start));
    }
    Milliseconds longest{0.0};
    for (int point = 0; point < kStopPoints; ++point) {
        const Milliseconds delay = whole * point / kStopPoints;
        std::atomic<bool> stop = false;
        Clock::time_point stoppedAt;
        std::thread stopper([&] {
            std::this_thread::sleep_for(delay);
            stoppedAt = Clock::now();
            stop.store(true);
        });
        // Kept until the time is taken: giving back the memory of a big picture takes long too.
        const auto result = call(&stop);
        const Clock::time_point returned = Clock::now();
        stopper.join();
        if (stoppedAt <= returned) {
            longest = std::max(longest, Milliseconds(returned - stoppedAt));
        }
    }
    std::cout << std::format("| {} | {:.0f} ms | {:.1f} ms |\n", name, whole.count(),
                             longest.count());
}

void TimeAll() {
    CityGrammar::ThreadPool pool(4);
    const Settlement settlement = LargestSettlement(pool);
    const Plan plan = CityGrammar::MakePlan(settlement);
    std::cout << std::format("A village of {} Main Buildings: {} shapes, {} points.\n\n",
                             settlement.Phases().front().mMainBuildingsMade, plan.mShapes.size(),
                             plan.mPoints.size());
    std::cout << "| Function | Whole call | Longest from the flag to the return |\n";
    std::cout << "|---|---:|---:|\n";
    Time("MakePlan", [&](const std::atomic<bool>* stop) {
        return CityGrammar::MakePlan(settlement, {}, nullptr, {}, stop);
    });
    for (const std::int32_t sizePx :
         {CityGrammar::kDefaultPlanSidePx, CityGrammar::kMaxPlanSidePx}) {
        Time(std::format("RasterisePlan, {} px, 4 threads", sizePx),
             [&](const std::atomic<bool>* stop) {
                 return CityGrammar::RasterisePlan(plan, sizePx, &pool, nullptr, {}, stop);
             });
        Time(std::format("RasterisePlan, {} px, 1 thread", sizePx),
             [&](const std::atomic<bool>* stop) {
                 return CityGrammar::RasterisePlan(plan, sizePx, nullptr, nullptr, {}, stop);
             });
        const PlanImage image = CityGrammar::RasterisePlan(plan, sizePx, &pool);
        Time(std::format("EncodePng, {} × {} px", image.mWidth, image.mHeight),
             [&](const std::atomic<bool>* stop) {
                 return CityGrammar::EncodePng(image, {}, {}, stop);
             });
        Time(std::format("EncodeSvg, {} px", sizePx), [&](const std::atomic<bool>* stop) {
            return CityGrammar::EncodeSvg(plan, sizePx, {}, {}, stop);
        });
    }
    Time("MakeMap", [&](const std::atomic<bool>* stop) {
        return CityGrammar::MakeMap(settlement, {}, nullptr, {}, stop);
    });
}

} // namespace

int main() {
    try {
        TimeAll();
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "city-grammar-export-speed: " << error.what() << '\n';
        return 1;
    }
}
