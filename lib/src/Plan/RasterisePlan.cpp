#include "Basics/Assert.hpp"
#include "Basics/Logging.hpp"
#include "Basics/RunTasks.hpp"
#include "Basics/Stop.hpp"
#include "Plan/Raster.hpp"

#include <CityGrammar/Log.hpp>
#include <CityGrammar/Plan.hpp>
#include <CityGrammar/Progress.hpp>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace CityGrammar {

namespace {

// Whether every run of the Plan lies within its list, as RasterisePlan's precondition says.
bool RunsLieInLists(const Plan& plan) {
    const auto within = [](Range range, std::size_t size) {
        return std::size_t{range.mFirst} + range.mCount <= size;
    };
    return std::ranges::all_of(
               plan.mShapes,
               [&](const Shape& shape) { return within(shape.mLines, plan.mLines.size()); }) &&
           std::ranges::all_of(plan.mLines,
                               [&](Range line) { return within(line, plan.mPoints.size()); });
}

} // namespace

PlanGrid PlanGridOf(const PlanArea& area, std::int32_t sizePx) noexcept {
    CITY_GRAMMAR_ASSERT(sizePx >= 1 && sizePx <= kMaxPlanSidePx,
                        "a Plan's picture has 1 to kMaxPlanSidePx pixels along its longer side");
    CITY_GRAMMAR_ASSERT(std::isfinite(area.mWidthM) && std::isfinite(area.mHeightM) &&
                            area.mWidthM >= kMinPlanAreaSideM && area.mHeightM >= kMinPlanAreaSideM,
                        "a Plan's area has finite sides of at least kMinPlanAreaSideM");
    const double longerM = std::max(area.mWidthM, area.mHeightM);
    const double pixelM = longerM / static_cast<double>(sizePx);
    const auto pixelsAcross = [pixelM, sizePx](double sideM) {
        const double pixels = std::round(sideM / pixelM);
        return static_cast<std::int32_t>(std::clamp(pixels, 1.0, static_cast<double>(sizePx)));
    };
    const std::int32_t width = pixelsAcross(area.mWidthM);
    const std::int32_t height = pixelsAcross(area.mHeightM);
    // The pixels are centred on the area, so the shorter side's rounding splits between its ends.
    const double shownWidthM = static_cast<double>(width) * pixelM;
    const double shownHeightM = static_cast<double>(height) * pixelM;
    return PlanGrid{
        .mWidth = width,
        .mHeight = height,
        .mPixelM = pixelM,
        .mShown =
            PlanArea{
                .mEast = area.mEast + ((area.mWidthM - shownWidthM) / 2.0),
                .mNorth = area.mNorth + ((area.mHeightM - shownHeightM) / 2.0),
                .mWidthM = shownWidthM,
                .mHeightM = shownHeightM,
            },
    };
}

PlanImage RasterisePlan(const Plan& plan, std::int32_t sizePx, Executor* executor, LogSink* logSink,
                        ProgressRef progress, const std::atomic<bool>* stop) noexcept {
    CITY_GRAMMAR_ASSERT(RunsLieInLists(plan), "every run of a Plan lies within its list");
    if (Detail::IsStopped(stop)) {
        return PlanImage{};
    }
    progress({.mStep = Step::Plan, .mShare = 0.0});
    const Detail::Stopwatch time(Detail::Wants(logSink, LogLevel::Info));
    const PlanGrid grid = PlanGridOf(plan.mArea, sizePx);

    PlanImage image{.mWidth = grid.mWidth, .mHeight = grid.mHeight, .mPixels = {}};
    // The room for every pixel at once, but its pixels set to 0 a band's worth at a time, with a
    // look at the flag in between: in the largest picture that takes a few hundred milliseconds.
    const std::size_t pixelCount =
        static_cast<std::size_t>(grid.mWidth) * static_cast<std::size_t>(grid.mHeight);
    const std::size_t bandPixels =
        static_cast<std::size_t>(grid.mWidth) * static_cast<std::size_t>(Detail::kRowsPerBand);
    image.mPixels.reserve(pixelCount);
    while (image.mPixels.size() < pixelCount) {
        if (Detail::IsStopped(stop)) {
            return PlanImage{};
        }
        image.mPixels.resize(std::min(pixelCount, image.mPixels.size() + bandPixels));
    }
    if (Detail::IsStopped(stop)) {
        return PlanImage{};
    }
    const Detail::Raster raster(plan, grid);
    // One task per band, so the task count comes from the picture alone, never from the number of
    // threads. Each task draws its own rows, so nothing is combined. A band stops after the row it
    // draws when the host stops the work, and one that begins later draws none.
    Detail::RunTasks(executor, raster.BandCount(), [&raster, &image, stop](std::size_t band) {
        raster.DrawBand(band, image, stop);
    });
    // A picture that was stopped is incomplete, so neither the log nor the host hears of it.
    if (Detail::IsStopped(stop)) {
        return image;
    }

    // Logged after every task is done, on the calling thread.
    if (Detail::Wants(logSink, LogLevel::Info)) {
        Detail::Log(logSink, LogLevel::Info, LogSource::Plan,
                    "Drew a Plan of {} by {} pixels, {} m each, from {} shapes in {:.2f} ms",
                    image.mWidth, image.mHeight, grid.mPixelM, plan.mShapes.size(),
                    time.ElapsedMs());
    }
    progress({.mStep = Step::Plan, .mShare = 1.0});
    return image;
}

} // namespace CityGrammar
