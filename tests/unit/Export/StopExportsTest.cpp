#include "Plan/Raster.hpp"
#include "Plan/SvgShapes.hpp"
#include "fakes/FakeExecutors.hpp"
#include "fakes/RecordingLogSink.hpp"

#include <CityGrammar/Colour.hpp>
#include <CityGrammar/Executor.hpp>
#include <CityGrammar/Export.hpp>
#include <CityGrammar/Log.hpp>
#include <CityGrammar/Plan.hpp>
#include <CityGrammar/Progress.hpp>
#include <CityGrammar/Result.hpp>
#include <CityGrammar/RuleFiles.hpp>
#include <CityGrammar/Settlement.hpp>
#include <CityGrammar/SettlementSettings.hpp>

#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <format>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

#include <lodepng.h>

// Stopping the exports of the Plan: MakePlan, RasterisePlan, EncodePng, EncodeSvg and MakeMap
// tell their progress and stop when the host sets the flag, as MakeGlb does (#328).

namespace {

using CityGrammar::ErrorCode;
using CityGrammar::Executor;
using CityGrammar::MakeMap;
using CityGrammar::MakePlan;
using CityGrammar::MapOptions;
using CityGrammar::OriginValue;
using CityGrammar::Plan;
using CityGrammar::PlanImage;
using CityGrammar::PlanStyle;
using CityGrammar::Progress;
using CityGrammar::ProgressRef;
using CityGrammar::RasterisePlan;
using CityGrammar::Result;
using CityGrammar::Rgba8;
using CityGrammar::Settlement;
using CityGrammar::Step;
using CityGrammar::ThreadPool;
using CityGrammar::Testing::RecordingLogSink;
using CityGrammar::Testing::StoppingExecutor;
using Bytes = std::vector<std::uint8_t>;
using Clock = std::chrono::steady_clock;

// How soon a stopped export comes back after the flag is set: 0.1 s, as its ticket (#96) says.
constexpr std::chrono::milliseconds kStopWithin{100};
// How often a test measures that time before it counts as too long: a busy computer may hold up any
// one run, but a stop that is really slow is slow every time.
constexpr int kStopTries = 3;

// The pixels of the pictures of most tests: small, so that they are quick.
constexpr std::int32_t kSizePx = 512;

constexpr std::array<PlanStyle, 3> kStyles = {PlanStyle::Coloured, PlanStyle::BlackPlan,
                                              PlanStyle::ByEra};

const std::vector<OriginValue> kOriginValues = {{.mName = "Seed", .mValue = "3"},
                                                {.mName = "Note", .mValue = "two\nlines"}};

ThreadPool& Pool() {
    static ThreadPool sPool(4);
    return sPool;
}

// A grown town of 130 Main Buildings, made once for every test: it has more shapes of its buildings
// alone than MakePlan draws between two looks at the flag.
const Settlement& Town() {
    static const Settlement town = [] {
        std::vector<std::string_view> texts;
        for (const CityGrammar::BuiltInRuleFile& file : CityGrammar::BuiltInRuleFiles()) {
            texts.push_back(file.mText);
        }
        Result<Settlement> made =
            CityGrammar::MakeSettlement({.mSeed = 2,
                                         .mPhases = {{.mEra = "Pre-industrial",
                                                      .mMainBuildings = 130,
                                                      .mDistrictKind = "grown_town"}}},
                                        texts, &Pool(), nullptr);
        if (!made.has_value()) {
            ADD_FAILURE() << made.error().mMessage;
            std::abort();
        }
        return std::move(made).value();
    }();
    return town;
}

// What a progress function heard, and on which threads.
struct Heard {
    std::vector<Progress> mProgress;
    bool mOnlyOnThisThread = true;
};

// A progress function that writes into `heard`.
auto Hearer(Heard& heard) {
    return [&heard, thread = std::this_thread::get_id()](const Progress& progress) {
        heard.mProgress.push_back(progress);
        heard.mOnlyOnThisThread = heard.mOnlyOnThisThread && std::this_thread::get_id() == thread;
    };
}

// The step from its share 0 to its share 1.
std::vector<Progress> Whole(Step step) {
    return {{.mStep = step, .mShare = 0.0}, {.mStep = step, .mShare = 1.0}};
}

// Whether the shapes, lines and points of `part` are the first ones of `whole`: what MakePlan has
// so far, in the same order. Its last shape may have fewer lines than in `whole`, since a shape of
// many lines, such as the borders of all Lots, may stop half way.
bool IsBeginningOf(const Plan& part, const Plan& whole) {
    const auto begins = [](const auto& a, const auto& b) {
        return a.size() <= b.size() && std::equal(a.begin(), a.end(), b.begin());
    };
    if (part.mShapes.empty()) {
        return begins(part.mLines, whole.mLines) && begins(part.mPoints, whole.mPoints);
    }
    const std::size_t last = part.mShapes.size() - 1;
    CityGrammar::Shape lastShape = part.mShapes[last];
    if (last >= whole.mShapes.size() ||
        lastShape.mLines.mCount > whole.mShapes[last].mLines.mCount) {
        return false;
    }
    lastShape.mLines.mCount = whole.mShapes[last].mLines.mCount;
    return std::equal(part.mShapes.begin(),
                      part.mShapes.begin() + static_cast<std::ptrdiff_t>(last),
                      whole.mShapes.begin()) &&
           lastShape == whole.mShapes[last] && begins(part.mLines, whole.mLines) &&
           begins(part.mPoints, whole.mPoints);
}

// Expects that each band of `image` has its first rows as in `whole`, and the rest left out, with
// pixels of 0: a stopped band ends after the row it draws.
void ExpectBandsDrawnOrLeftOut(const PlanImage& image, const PlanImage& whole) {
    ASSERT_EQ(image.mPixels.size(), whole.mPixels.size());
    const auto width = static_cast<std::ptrdiff_t>(whole.mWidth);
    for (std::int32_t band = 0; band * CityGrammar::Detail::kRowsPerBand < whole.mHeight; ++band) {
        bool leftOut = false;
        for (std::int32_t row = band * CityGrammar::Detail::kRowsPerBand;
             row < std::min(whole.mHeight, (band + 1) * CityGrammar::Detail::kRowsPerBand); ++row) {
            const auto begin = image.mPixels.begin() + (row * width);
            const bool zero = std::all_of(begin, begin + width,
                                          [](const Rgba8& pixel) { return pixel == Rgba8{}; });
            leftOut = leftOut || zero;
            if (leftOut) {
                EXPECT_TRUE(zero) << "row " << row << " after a row left out";
            } else {
                EXPECT_TRUE(std::equal(begin, begin + width, whole.mPixels.begin() + (row * width)))
                    << "row " << row;
            }
        }
    }
}

// The PNG as EncodePng made it before it could stop: lodepng from the RGBA pixels, with the same
// settings.
Bytes PngAsBefore(const PlanImage& image, std::span<const OriginValue> originValues) {
    lodepng::State state;
    state.info_raw.colortype = LCT_RGBA;
    state.info_raw.bitdepth = 8;
    state.info_png.color.colortype = LCT_RGB;
    state.info_png.color.bitdepth = 8;
    state.encoder.auto_convert = 0;
    state.encoder.add_id = 0;
    state.encoder.text_compression = 0;
    for (const OriginValue& value : originValues) {
        EXPECT_EQ(
            lodepng_add_itext(&state.info_png, value.mName.c_str(), "", "", value.mValue.c_str()),
            0U);
    }
    std::vector<unsigned char> png;
    EXPECT_EQ(lodepng::encode(png, reinterpret_cast<const unsigned char*>(image.mPixels.data()),
                              static_cast<unsigned>(image.mWidth),
                              static_cast<unsigned>(image.mHeight), state),
              0U);
    return png;
}

// Sets `stop` from a thread of its own `delay` after it begins, or after `started` is set when
// there is one, and keeps when it did.
class Stopper final {
public:
    Stopper(std::atomic<bool>& stop, std::chrono::microseconds delay,
            const std::atomic<bool>* started = nullptr)
        : mThread([this, &stop, delay, started] {
              while (started != nullptr && !started->load()) {
                  std::this_thread::yield();
              }
              std::this_thread::sleep_for(delay);
              mStoppedAt = Clock::now();
              stop.store(true);
          }) {}

    Stopper(const Stopper&) = delete;
    Stopper& operator=(const Stopper&) = delete;

    ~Stopper() {
        if (mThread.joinable()) {
            mThread.join();
        }
    }

    // Waits for the flag, and gives when it was set.
    Clock::time_point StoppedAt() {
        mThread.join();
        return mStoppedAt;
    }

private:
    Clock::time_point mStoppedAt;
    std::thread mThread;
};

// --- No file changes ---

TEST(StopExports, GiveTheSameFilesWithAProgressFunctionAndAFlagThatIsNeverSet) {
    const std::atomic<bool> never = false;
    for (const PlanStyle style : kStyles) {
        SCOPED_TRACE(std::format("style {}", static_cast<int>(style)));
        Heard heard;
        const Plan plan = MakePlan(Town(), {.mStyle = style});
        EXPECT_EQ(MakePlan(Town(), {.mStyle = style}, nullptr, Hearer(heard), &never), plan);

        const PlanImage image = RasterisePlan(plan, kSizePx);
        EXPECT_EQ(RasterisePlan(plan, kSizePx, nullptr, nullptr, Hearer(heard), &never), image);
        EXPECT_EQ(RasterisePlan(plan, kSizePx, &Pool(), nullptr, Hearer(heard), &never), image);

        const Result<Bytes> png = CityGrammar::EncodePng(image, kOriginValues);
        ASSERT_TRUE(png.has_value());
        EXPECT_EQ(*png, PngAsBefore(image, kOriginValues));
        const Result<Bytes> pngHeard =
            CityGrammar::EncodePng(image, kOriginValues, Hearer(heard), &never);
        ASSERT_TRUE(pngHeard.has_value());
        EXPECT_EQ(*pngHeard, *png);

        const Result<Bytes> svg = CityGrammar::EncodeSvg(plan, kSizePx, kOriginValues);
        ASSERT_TRUE(svg.has_value());
        const Result<Bytes> svgHeard =
            CityGrammar::EncodeSvg(plan, kSizePx, kOriginValues, Hearer(heard), &never);
        ASSERT_TRUE(svgHeard.has_value());
        EXPECT_EQ(*svgHeard, *svg);

        const Result<Bytes> map = MakeMap(Town(), {.mStyle = style});
        ASSERT_TRUE(map.has_value());
        const Result<Bytes> mapHeard =
            MakeMap(Town(), {.mStyle = style}, nullptr, Hearer(heard), &never);
        ASSERT_TRUE(mapHeard.has_value());
        EXPECT_EQ(*mapHeard, *map);
        EXPECT_TRUE(heard.mOnlyOnThisThread);
    }
}

// The rows lodepng packs are those it made itself from the RGBA pixels, also for a picture with
// more rows than EncodePng prepares between two looks at the flag, and colours in every channel.
TEST(EncodePng, GivesTheBytesOfBeforeForAPictureOfManyRows) {
    PlanImage image{.mWidth = 37, .mHeight = 301, .mPixels = {}};
    for (std::int32_t i = 0; i < image.mWidth * image.mHeight; ++i) {
        image.mPixels.push_back({.mRed = static_cast<std::uint8_t>(i * 7),
                                 .mGreen = static_cast<std::uint8_t>(i / 3),
                                 .mBlue = static_cast<std::uint8_t>(255 - (i % 256)),
                                 .mAlpha = 255});
    }
    const Result<Bytes> png = CityGrammar::EncodePng(image);
    ASSERT_TRUE(png.has_value());
    EXPECT_EQ(*png, PngAsBefore(image, {}));
}

// --- Progress ---

TEST(StopExports, TellTheirStepsFromShare0To1OnTheCallingThread) {
    const Plan plan = MakePlan(Town());
    {
        Heard heard;
        (void)MakePlan(Town(), {}, nullptr, Hearer(heard));
        EXPECT_EQ(heard.mProgress, Whole(Step::Plan));
        EXPECT_TRUE(heard.mOnlyOnThisThread);
    }
    PlanImage image;
    {
        Heard heard;
        image = RasterisePlan(plan, kSizePx, &Pool(), nullptr, Hearer(heard));
        EXPECT_EQ(heard.mProgress, Whole(Step::Plan));
        EXPECT_TRUE(heard.mOnlyOnThisThread);
    }
    {
        Heard heard;
        ASSERT_TRUE(CityGrammar::EncodePng(image, {}, Hearer(heard)).has_value());
        EXPECT_EQ(heard.mProgress, Whole(Step::Encoding));
        EXPECT_TRUE(heard.mOnlyOnThisThread);
    }
    {
        Heard heard;
        ASSERT_TRUE(CityGrammar::EncodeSvg(plan, kSizePx, {}, Hearer(heard)).has_value());
        EXPECT_EQ(heard.mProgress, Whole(Step::Encoding));
        EXPECT_TRUE(heard.mOnlyOnThisThread);
    }
    {
        Heard heard;
        ASSERT_TRUE(MakeMap(Town(), {}, nullptr, Hearer(heard)).has_value());
        EXPECT_EQ(heard.mProgress,
                  (std::vector<Progress>{{.mStep = Step::Plan, .mShare = 0.0},
                                         {.mStep = Step::Plan, .mShare = 1.0},
                                         {.mStep = Step::Encoding, .mShare = 0.0},
                                         {.mStep = Step::Encoding, .mShare = 1.0}}));
        EXPECT_TRUE(heard.mOnlyOnThisThread);
    }
    EXPECT_EQ(CityGrammar::ToString(Step::Plan), "Plan");
}

// --- Stopped before the call ---

TEST(StopExports, DoNothingWhenStoppedBeforeTheCall) {
    const Plan plan = MakePlan(Town());
    const PlanImage image = RasterisePlan(plan, kSizePx);
    const std::atomic<bool> stop = true;
    Heard heard;
    RecordingLogSink sink;

    EXPECT_EQ(MakePlan(Town(), {}, &sink, Hearer(heard), &stop), Plan{});
    EXPECT_EQ(RasterisePlan(plan, kSizePx, &Pool(), &sink, Hearer(heard), &stop), PlanImage{});

    const Result<Bytes> png = CityGrammar::EncodePng(image, {}, Hearer(heard), &stop);
    ASSERT_FALSE(png.has_value());
    EXPECT_EQ(png.error().mCode, ErrorCode::Stopped);

    const Result<Bytes> svg = CityGrammar::EncodeSvg(plan, kSizePx, {}, Hearer(heard), &stop);
    ASSERT_FALSE(svg.has_value());
    EXPECT_EQ(svg.error().mCode, ErrorCode::Stopped);

    const Result<Bytes> map = MakeMap(Town(), {}, &sink, Hearer(heard), &stop);
    ASSERT_FALSE(map.has_value());
    EXPECT_EQ(map.error().mCode, ErrorCode::Stopped);

    EXPECT_TRUE(heard.mProgress.empty());
    EXPECT_TRUE(sink.Records().empty());
}

// --- Stopped from inside progress ---

// Calls `call` with a progress function that sets the flag when it hears its progress number
// `stopAt`, for each number the call tells, and hands `check` the call's result and that number.
// Then the progress function must have heard nothing more.
template <class Call, class Check>
void StopAtEachProgress(std::size_t progressCount, const Call& call, const Check& check) {
    for (std::size_t stopAt = 0; stopAt < progressCount; ++stopAt) {
        SCOPED_TRACE(std::format("stopped at progress {}", stopAt));
        std::atomic<bool> stop = false;
        std::size_t calls = 0;
        const auto stopper = [&](const Progress&) {
            if (calls++ == stopAt) {
                stop.store(true);
            }
        };
        check(call(ProgressRef(stopper), &stop), stopAt);
        EXPECT_EQ(calls, stopAt + 1);
    }
}

void ExpectStopped(const Result<Bytes>& bytes) {
    ASSERT_FALSE(bytes.has_value());
    EXPECT_EQ(bytes.error().mCode, ErrorCode::Stopped);
}

// Expects the whole file, or ErrorCode::Stopped when the flag was set before the call returned:
// the flag may come between its last look at it and its return, so a stopped call may still give
// the whole file, but never a part of one.
void ExpectStoppedOrWhole(const Result<Bytes>& bytes, const Bytes& whole, bool wasStopped) {
    if (bytes.has_value()) {
        EXPECT_EQ(*bytes, whole);
    } else {
        EXPECT_TRUE(wasStopped);
        EXPECT_EQ(bytes.error().mCode, ErrorCode::Stopped);
    }
}

TEST(MakePlan, StopsWhenTheHostHearsOfItsStep) {
    const Plan whole = MakePlan(Town());
    StopAtEachProgress(
        2,
        [](ProgressRef progress, const std::atomic<bool>* stop) {
            return MakePlan(Town(), {}, nullptr, progress, stop);
        },
        [&whole](const Plan& plan, std::size_t stopAt) {
            // Stopped as it begins it has nothing; stopped as it ends, everything.
            EXPECT_EQ(plan, stopAt == 0 ? Plan{} : whole);
        });
}

TEST(RasterisePlan, StopsWhenTheHostHearsOfItsStep) {
    const Plan plan = MakePlan(Town());
    const PlanImage whole = RasterisePlan(plan, kSizePx);
    RecordingLogSink sink;
    StopAtEachProgress(
        2,
        [&](ProgressRef progress, const std::atomic<bool>* stop) {
            return RasterisePlan(plan, kSizePx, &Pool(), &sink, progress, stop);
        },
        [&whole](const PlanImage& image, std::size_t stopAt) {
            EXPECT_EQ(image, stopAt == 0 ? PlanImage{} : whole);
        });
    // Only the picture that was done is in the log.
    EXPECT_EQ(sink.RecordsFrom(CityGrammar::LogSource::Plan).size(), 1U);
}

TEST(EncodePng, StopsWhenTheHostHearsOfItsStep) {
    const PlanImage image = RasterisePlan(MakePlan(Town()), kSizePx);
    StopAtEachProgress(
        2,
        [&](ProgressRef progress, const std::atomic<bool>* stop) {
            return CityGrammar::EncodePng(image, {}, progress, stop);
        },
        [](const Result<Bytes>& bytes, std::size_t) { ExpectStopped(bytes); });
}

TEST(EncodeSvg, StopsWhenTheHostHearsOfItsStep) {
    const Plan plan = MakePlan(Town());
    StopAtEachProgress(
        2,
        [&](ProgressRef progress, const std::atomic<bool>* stop) {
            return CityGrammar::EncodeSvg(plan, kSizePx, {}, progress, stop);
        },
        [](const Result<Bytes>& bytes, std::size_t) { ExpectStopped(bytes); });
}

TEST(MakeMap, StopsWhenTheHostHearsOfEachStep) {
    StopAtEachProgress(
        4,
        [](ProgressRef progress, const std::atomic<bool>* stop) {
            return MakeMap(Town(), {}, nullptr, progress, stop);
        },
        [](const Result<Bytes>& bytes, std::size_t) { ExpectStopped(bytes); });
}

// --- Stopped during the work ---

// A stopped RasterisePlan draws the bands that had begun, and leaves out the rest: a band begins
// after the flag only when it is drawn.
TEST(RasterisePlan, LeavesOutTheBandsThatHadNotBegunAndLogsNoPicture) {
    const Plan plan = MakePlan(Town());
    const PlanImage whole = RasterisePlan(plan, kSizePx);
    const auto width = static_cast<std::size_t>(whole.mWidth);
    const std::size_t bandPixels = width * CityGrammar::Detail::kRowsPerBand;
    std::atomic<bool> never = false;
    StoppingExecutor counting(never, static_cast<std::size_t>(-1));
    (void)RasterisePlan(plan, kSizePx, &counting);
    const std::size_t bands = counting.Tasks();
    ASSERT_GE(bands, 20U);
    std::size_t checked = 0;
    for (const std::size_t stopAt : {std::size_t{0}, std::size_t{1}, bands / 2, bands - 1}) {
        SCOPED_TRACE(std::format("stopped at band {} of {}", stopAt, bands));
        std::atomic<bool> stop = false;
        StoppingExecutor executor(stop, stopAt);
        RecordingLogSink sink;
        Heard heard;
        const PlanImage image =
            RasterisePlan(plan, kSizePx, &executor, &sink, Hearer(heard), &stop);
        ASSERT_EQ(image.mWidth, whole.mWidth);
        ASSERT_EQ(image.mHeight, whole.mHeight);
        ASSERT_EQ(image.mPixels.size(), whole.mPixels.size());
        const auto drawn = static_cast<std::ptrdiff_t>(stopAt * bandPixels);
        EXPECT_TRUE(std::equal(image.mPixels.begin(), image.mPixels.begin() + drawn,
                               whole.mPixels.begin()));
        EXPECT_TRUE(std::all_of(image.mPixels.begin() + drawn, image.mPixels.end(),
                                [](const Rgba8& pixel) { return pixel == Rgba8{}; }));
        EXPECT_TRUE(sink.Records().empty());
        EXPECT_EQ(heard.mProgress, (std::vector<Progress>{{.mStep = Step::Plan, .mShare = 0.0}}));
        ++checked;
    }
    EXPECT_EQ(checked, 4U);
}

// The time from setting the flag until a call returns, for `call(progress, stop)` with a flag that
// a thread of its own sets `delay` after the call begins; std::nullopt when the call ended before.
// `check` gets what the call returned and whether it was stopped.
template <class Call, class Check>
std::optional<Clock::duration> TimeToStop(std::chrono::microseconds delay, const Call& call,
                                          const Check& check) {
    std::atomic<bool> stop = false;
    Stopper stopper(stop, delay);
    const auto result = call(ProgressRef(), &stop);
    const Clock::time_point returned = Clock::now();
    const Clock::time_point stoppedAt = stopper.StoppedAt();
    const bool stopped = stoppedAt <= returned;
    check(result, stopped);
    if (!stopped) {
        return std::nullopt;
    }
    return returned - stoppedAt;
}

// The time from setting the flag until a call returns, for `call(progress, stop)` with a flag that
// a thread of its own sets while the call waits in its first progress, the share 0 of its first
// step, so that the flag comes while the work runs however quick the call is. `check` gets what
// the call returned.
template <class Call, class Check>
Clock::duration TimeToStopWhileItWaits(const Call& call, const Check& check) {
    std::atomic<bool> stop = false;
    std::atomic<bool> started = false;
    Stopper stopper(stop, std::chrono::microseconds{0}, &started);
    const auto waitForTheFlag = [&](const Progress&) {
        if (!started.exchange(true)) {
            while (!stop.load()) {
                std::this_thread::yield();
            }
        }
    };
    const auto result = call(ProgressRef(waitForTheFlag), &stop);
    const Clock::time_point returned = Clock::now();
    const Clock::time_point stoppedAt = stopper.StoppedAt();
    check(result, true);
    return returned - stoppedAt;
}

// Stops `call(progress, stop)` from another thread, first while it waits in its first progress,
// then at each of `delays` after it begins, and expects it back within kStopWithin each time the
// flag came before it ended, the shortest of kStopTries tries counting.
template <class Call, class Check>
void ExpectStopsSoon(std::span<const std::chrono::microseconds> delays, const Call& call,
                     const Check& check) {
    {
        SCOPED_TRACE("stopped while it waits in its first progress");
        Clock::duration shortest = Clock::duration::max();
        for (int tries = 0; tries < kStopTries && shortest >= kStopWithin; ++tries) {
            shortest = std::min(shortest, TimeToStopWhileItWaits(call, check));
        }
        EXPECT_LT(shortest, kStopWithin);
    }
    for (const std::chrono::microseconds delay : delays) {
        SCOPED_TRACE(std::format("stopped after {} µs", delay.count()));
        std::optional<Clock::duration> shortest;
        for (int tries = 0; tries < kStopTries && (!shortest || *shortest >= kStopWithin);
             ++tries) {
            const std::optional<Clock::duration> taken = TimeToStop(delay, call, check);
            if (taken) {
                shortest = std::min(shortest.value_or(Clock::duration::max()), *taken);
            }
        }
        // A quick call may end before the flag comes, and then has nothing to check.
        if (shortest) {
            EXPECT_LT(*shortest, kStopWithin);
        }
    }
}

constexpr std::array<std::chrono::microseconds, 4> kDelays = {
    std::chrono::microseconds{0}, std::chrono::microseconds{200}, std::chrono::microseconds{1000},
    std::chrono::microseconds{3000}};

TEST(MakePlan, StopsSoonFromAnotherThreadWithTheShapesItHasSoFar) {
    const Plan whole = MakePlan(Town());
    ExpectStopsSoon(
        kDelays,
        [](ProgressRef progress, const std::atomic<bool>* stop) {
            return MakePlan(Town(), {}, nullptr, progress, stop);
        },
        [&whole](const Plan& plan, bool wasStopped) {
            if (wasStopped) {
                EXPECT_TRUE(IsBeginningOf(plan, whole));
            } else {
                EXPECT_EQ(plan, whole);
            }
        });
}

TEST(EncodeSvg, StopsSoonFromAnotherThread) {
    const Plan plan = MakePlan(Town());
    const Result<Bytes> whole = CityGrammar::EncodeSvg(plan, kSizePx);
    ASSERT_TRUE(whole.has_value());
    ExpectStopsSoon(
        kDelays,
        [&plan](ProgressRef progress, const std::atomic<bool>* stop) {
            return CityGrammar::EncodeSvg(plan, kSizePx, {}, progress, stop);
        },
        [&whole](const Result<Bytes>& bytes, bool wasStopped) {
            ExpectStoppedOrWhole(bytes, *whole, wasStopped);
        });
}

TEST(MakeMap, StopsSoonFromAnotherThread) {
    const Result<Bytes> whole = MakeMap(Town(), {});
    ASSERT_TRUE(whole.has_value());
    ExpectStopsSoon(
        kDelays,
        [](ProgressRef progress, const std::atomic<bool>* stop) {
            return MakeMap(Town(), {}, nullptr, progress, stop);
        },
        [&whole](const Result<Bytes>& bytes, bool wasStopped) {
            ExpectStoppedOrWhole(bytes, *whole, wasStopped);
        });
}

// The PNG of a picture of 4,096 pixels takes long enough that a flag set a little after it begins
// always stops it. No time is checked: packing the rows is one call to lodepng, which can't stop.
TEST(EncodePng, StopsFromAnotherThreadAndGivesNoBytes) {
    const PlanImage image =
        RasterisePlan(MakePlan(Town()), CityGrammar::kDefaultPlanSidePx, &Pool());
    for (const std::chrono::microseconds delay :
         {std::chrono::microseconds{0}, std::chrono::microseconds{2000},
          std::chrono::microseconds{20000}}) {
        SCOPED_TRACE(std::format("stopped after {} µs", delay.count()));
        const std::optional<Clock::duration> taken = TimeToStop(
            delay,
            [&image](ProgressRef progress, const std::atomic<bool>* stop) {
                return CityGrammar::EncodePng(image, {}, progress, stop);
            },
            [](const Result<Bytes>& bytes, bool wasStopped) {
                EXPECT_TRUE(wasStopped);
                ExpectStopped(bytes);
            });
        EXPECT_TRUE(taken.has_value());
    }
}

// The widest picture there is, 16,384 pixels, but only a strip of it through the middle of the
// town, so that the test stays small: each band is as wide as in the whole picture, and so takes
// as long to draw.
TEST(RasterisePlan, StopsSoonInTheWidestPicture) {
    Plan plan = MakePlan(Town(), {.mStyle = PlanStyle::Coloured, .mScaleBar = false});
    const double stripM = plan.mArea.mWidthM / 64.0;
    plan.mArea.mNorth += (plan.mArea.mHeightM - stripM) / 2.0;
    plan.mArea.mHeightM = stripM;
    const CityGrammar::PlanGrid grid =
        CityGrammar::PlanGridOf(plan.mArea, CityGrammar::kMaxPlanSidePx);
    ASSERT_EQ(grid.mWidth, CityGrammar::kMaxPlanSidePx);
    ASSERT_EQ(grid.mHeight, CityGrammar::kMaxPlanSidePx / 64);

    // From inside a task, so that the flag always comes during the drawing. On the calling thread,
    // the band of that task, and every one after it, is left out. On several threads, others may be
    // in the middle of their bands: each band has its first rows as in the whole picture, and the
    // rest left out.
    std::atomic<bool> never = false;
    StoppingExecutor counting(never, static_cast<std::size_t>(-1));
    const PlanImage whole = RasterisePlan(plan, CityGrammar::kMaxPlanSidePx, &counting);
    const std::size_t bands = counting.Tasks();
    const std::array<Executor*, 2> executors = {nullptr, &Pool()};
    for (Executor* const pool : executors) {
        for (const std::size_t stopAt : {std::size_t{0}, bands / 2, bands - 1}) {
            SCOPED_TRACE(std::format("stopped at band {} of {} on {}", stopAt, bands,
                                     pool == nullptr ? "the calling thread" : "several threads"));
            Clock::duration shortest = Clock::duration::max();
            for (int tries = 0; tries < kStopTries && shortest >= kStopWithin; ++tries) {
                std::atomic<bool> stop = false;
                StoppingExecutor executor(stop, stopAt, pool);
                const PlanImage image =
                    RasterisePlan(plan, CityGrammar::kMaxPlanSidePx, &executor, nullptr, {}, &stop);
                const Clock::time_point returned = Clock::now();
                EXPECT_NE(image, whole);
                ExpectBandsDrawnOrLeftOut(image, whole);
                const std::optional<Clock::time_point> stoppedAt = executor.StoppedAt();
                ASSERT_TRUE(stoppedAt.has_value());
                shortest = std::min(shortest, returned - *stoppedAt);
            }
            EXPECT_LT(shortest, kStopWithin);
        }
    }

    // From another thread, at any moment: before the picture has room for its pixels, when there is
    // no picture yet, while its bands are drawn, or after it is done. Which of them a delay hits
    // depends on the build and the computer.
    const std::array<std::chrono::microseconds, 4> delays = {
        std::chrono::microseconds{0}, std::chrono::microseconds{5000},
        std::chrono::microseconds{20000}, std::chrono::microseconds{100000}};
    ExpectStopsSoon(
        delays,
        [&plan](ProgressRef progress, const std::atomic<bool>* stop) {
            return RasterisePlan(plan, CityGrammar::kMaxPlanSidePx, &Pool(), nullptr, progress,
                                 stop);
        },
        [&whole](const PlanImage& image, bool wasStopped) {
            if (!wasStopped) {
                EXPECT_EQ(image, whole);
            } else if (image.mPixels.empty()) {
                EXPECT_EQ(image, PlanImage{});
            } else {
                ExpectBandsDrawnOrLeftOut(image, whole);
            }
        });
}

} // namespace
