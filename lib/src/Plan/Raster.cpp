#include "Plan/Raster.hpp"

#include "Basics/Stop.hpp"

#include <CityGrammar/Colour.hpp>
#include <CityGrammar/Plan.hpp>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <span>
#include <utility>
#include <vector>

namespace CityGrammar::Detail {

namespace {

constexpr double kInfinity = std::numeric_limits<double>::infinity();

// A sample index worked out in doubles, clamped to -1 … samplesAcross first, so a shape that
// reaches far beyond the picture still gives an index that converts to an integer.
std::int64_t ClampedIndex(double index, std::int64_t samplesAcross) {
    return static_cast<std::int64_t>(std::clamp(index, -1.0, static_cast<double>(samplesAcross)));
}

// Narrows the run xLow … xHigh to the x with low ≤ c × x ≤ high, or empties it (xLow > xHigh).
void Narrow(double c, double low, double high, double& xLow, double& xHigh) {
    if (c == 0.0) {
        if (low > 0.0 || high < 0.0) {
            xLow = kInfinity;
            xHigh = -kInfinity;
        }
        return;
    }
    double first = low / c;
    double last = high / c;
    if (c < 0.0) {
        std::swap(first, last);
    }
    xLow = std::max(xLow, first);
    xHigh = std::min(xHigh, last);
}

} // namespace

Raster::Raster(const Plan& plan, const PlanGrid& grid)
    : mWidth(grid.mWidth), mHeight(grid.mHeight),
      mSamplesAcross(std::int64_t{grid.mWidth} * kSamplesPerSide),
      mPaper{.mRed = static_cast<float>(plan.mPaper.mRed),
             .mGreen = static_cast<float>(plan.mPaper.mGreen),
             .mBlue = static_cast<float>(plan.mPaper.mBlue)} {
    const double sampleM = grid.mPixelM / kSamplesPerSide;
    const double west = grid.mShown.mEast;
    const double north = grid.mShown.mNorth + grid.mShown.mHeightM;

    mShapes.reserve(plan.mShapes.size());
    std::vector<Point> line;
    for (const Shape& shape : plan.mShapes) {
        RasterShape raster{
            .mKind = shape.mKind,
            .mColour = {.mRed = static_cast<float>(shape.mColour.mRed),
                        .mGreen = static_cast<float>(shape.mColour.mGreen),
                        .mBlue = static_cast<float>(shape.mColour.mBlue)},
            .mCover = static_cast<float>(shape.mOpacity),
            .mFirstEdge = mEdges.size(),
            .mTop = kInfinity,
            .mBottom = -kInfinity,
        };
        for (const Range& lineRange : Span(plan.mLines, shape.mLines)) {
            // The line's points in samples, mEast as u and mNorth as v: the same point in metres
            // gives the same point in samples, so shared edges stay shared.
            line.clear();
            for (const Point& point : Span(plan.mPoints, lineRange)) {
                const Point sample{.mEast = (point.mEast - west) / sampleM,
                                   .mNorth = (north - point.mNorth) / sampleM};
                raster.mTop = std::min(raster.mTop, sample.mNorth);
                raster.mBottom = std::max(raster.mBottom, sample.mNorth);
                line.push_back(sample);
            }
            switch (shape.mKind) {
            case ShapeKind::Area:
                for (std::size_t i = 0; i < line.size(); ++i) {
                    Point from = line[i];
                    Point to = line[(i + 1) % line.size()];
                    if (from.mNorth == to.mNorth) {
                        continue;
                    }
                    if (from.mNorth > to.mNorth) {
                        std::swap(from, to);
                    }
                    mEdges.push_back(Edge{
                        .mU0 = from.mEast, .mV0 = from.mNorth, .mU1 = to.mEast, .mV1 = to.mNorth});
                }
                break;
            case ShapeKind::Stroke:
                // A line of one point is a dot: a segment of no length.
                if (line.size() == 1) {
                    mEdges.push_back(Edge{.mU0 = line[0].mEast,
                                          .mV0 = line[0].mNorth,
                                          .mU1 = line[0].mEast,
                                          .mV1 = line[0].mNorth});
                }
                for (std::size_t i = 0; i + 1 < line.size(); ++i) {
                    mEdges.push_back(Edge{.mU0 = line[i].mEast,
                                          .mV0 = line[i].mNorth,
                                          .mU1 = line[i + 1].mEast,
                                          .mV1 = line[i + 1].mNorth});
                }
                break;
            }
        }
        if (shape.mKind == ShapeKind::Stroke) {
            // A stroke thinner than a sample is drawn one sample wide and faded by its width.
            const double widthSamples = shape.mWidthM / sampleM;
            if (widthSamples < 1.0) {
                raster.mCover *= static_cast<float>(widthSamples);
            }
            raster.mRadius = std::max(widthSamples, 1.0) / 2.0;
            raster.mTop -= raster.mRadius;
            raster.mBottom += raster.mRadius;
        }
        raster.mEdgeCount = mEdges.size() - raster.mFirstEdge;
        mShapes.push_back(raster);
    }
}

std::size_t Raster::BandCount() const noexcept {
    return static_cast<std::size_t>((std::int64_t{mHeight} + kRowsPerBand - 1) / kRowsPerBand);
}

void Raster::DrawBand(std::size_t band, PlanImage& image, const std::atomic<bool>* stop) const {
    // A band that begins after the flag makes no lists either: for the 1,024 bands of the largest
    // picture, they take about a second together.
    if (IsStopped(stop)) {
        return;
    }
    const std::int32_t firstRow = static_cast<std::int32_t>(band) * kRowsPerBand;
    const std::int32_t rowCount = std::min(kRowsPerBand, mHeight - firstRow);

    // The shapes that may cover a sample of the band, in drawing order.
    const double bandTop = static_cast<double>(std::int64_t{firstRow} * kSamplesPerSide) + 0.5;
    const double bandBottom =
        static_cast<double>(std::int64_t{firstRow + rowCount} * kSamplesPerSide) - 0.5;
    std::vector<std::size_t> shapes;
    for (std::size_t index = 0; index < mShapes.size(); ++index) {
        if (mShapes[index].mBottom >= bandTop && mShapes[index].mTop <= bandBottom) {
            shapes.push_back(index);
        }
    }

    Scratch scratch;
    scratch.mSamples.resize(static_cast<std::size_t>(mSamplesAcross));
    scratch.mSums.resize(static_cast<std::size_t>(mWidth));
    for (std::int32_t row = 0; row < rowCount; ++row) {
        // A row takes less than a millisecond in the widest picture, a band of them more, and
        // many times that in a build with the sanitizers.
        if (IsStopped(stop)) {
            return;
        }
        const std::int64_t pixelRow = std::int64_t{firstRow} + row;
        std::ranges::fill(scratch.mSums, SampleColour{});
        for (std::int64_t sub = 0; sub < kSamplesPerSide; ++sub) {
            DrawSampleRow(pixelRow * kSamplesPerSide + sub, shapes, scratch);
            // Each pixel adds up its samples in the same order every time: row by row, west to
            // east.
            for (std::size_t k = 0; k < scratch.mSamples.size(); ++k) {
                SampleColour& sum = scratch.mSums[k / kSamplesPerSide];
                const SampleColour& sample = scratch.mSamples[k];
                sum.mRed += sample.mRed;
                sum.mGreen += sample.mGreen;
                sum.mBlue += sample.mBlue;
            }
        }
        constexpr float kSamples = static_cast<float>(kSamplesPerSide * kSamplesPerSide);
        const auto channel = [](float sum) {
            return static_cast<std::uint8_t>(std::clamp(std::lround(sum / kSamples), 0L, 255L));
        };
        const std::size_t rowStart =
            static_cast<std::size_t>(pixelRow) * static_cast<std::size_t>(mWidth);
        for (std::size_t column = 0; column < scratch.mSums.size(); ++column) {
            const SampleColour& sum = scratch.mSums[column];
            image.mPixels[rowStart + column] = Rgba8{.mRed = channel(sum.mRed),
                                                     .mGreen = channel(sum.mGreen),
                                                     .mBlue = channel(sum.mBlue),
                                                     .mAlpha = 255};
        }
    }
}

void Raster::DrawSampleRow(std::int64_t sampleRow, const std::vector<std::size_t>& shapes,
                           Scratch& scratch) const {
    const double v = static_cast<double>(sampleRow) + 0.5;
    std::ranges::fill(scratch.mSamples, mPaper);
    for (const std::size_t index : shapes) {
        const RasterShape& shape = mShapes[index];
        if (v < shape.mTop || v > shape.mBottom) {
            continue;
        }
        switch (shape.mKind) {
        case ShapeKind::Area:
            FillArea(shape, v, scratch);
            break;
        case ShapeKind::Stroke:
            DrawStroke(shape, v, scratch);
            break;
        }
    }
}

void Raster::Cover(SampleColour& sample, const SampleColour& colour, float cover) noexcept {
    // At a cover of 1 the colour itself, bit for bit, rather than a mix that may round.
    if (cover >= 1.0f) {
        sample = colour;
        return;
    }
    sample.mRed += (colour.mRed - sample.mRed) * cover;
    sample.mGreen += (colour.mGreen - sample.mGreen) * cover;
    sample.mBlue += (colour.mBlue - sample.mBlue) * cover;
}

void Raster::FillArea(const RasterShape& shape, double v, Scratch& scratch) const {
    // Where the row crosses the area's edges. An edge counts from its lower v up to, not
    // including, its higher one, so a row through a corner crosses each ring an even number of
    // times, and a row along an edge between two areas lies in the one to its south.
    std::vector<double>& crossings = scratch.mCrossings;
    crossings.clear();
    for (const Edge& edge : std::span(mEdges).subspan(shape.mFirstEdge, shape.mEdgeCount)) {
        if (edge.mV0 <= v && v < edge.mV1) {
            crossings.push_back(edge.mU0 +
                                ((v - edge.mV0) * (edge.mU1 - edge.mU0)) / (edge.mV1 - edge.mV0));
        }
    }
    std::ranges::sort(crossings);

    // Even-odd: a sample at u = k + 0.5 is inside when an odd number of crossings lie west of it,
    // so it is inside from the first crossing of a pair, exclusive, to the second, inclusive. Two
    // areas that share an edge share its crossing, so the samples on one side are the other's.
    for (std::size_t i = 0; i + 1 < crossings.size(); i += 2) {
        const std::int64_t first = std::max<std::int64_t>(
            ClampedIndex(std::floor(crossings[i] - 0.5), mSamplesAcross) + 1, 0);
        const std::int64_t last = std::min(
            ClampedIndex(std::floor(crossings[i + 1] - 0.5), mSamplesAcross), mSamplesAcross - 1);
        for (std::int64_t k = first; k <= last; ++k) {
            Cover(scratch.mSamples[static_cast<std::size_t>(k)], shape.mColour, shape.mCover);
        }
    }
}

void Raster::DrawStroke(const RasterShape& shape, double v, Scratch& scratch) const {
    // Each segment, with its round ends, covers one run of the row: the samples within the
    // stroke's half width of it.
    const double radius = shape.mRadius;
    std::vector<std::pair<std::int64_t, std::int64_t>>& spans = scratch.mSpans;
    spans.clear();
    for (const Edge& edge : std::span(mEdges).subspan(shape.mFirstEdge, shape.mEdgeCount)) {
        if (v < std::min(edge.mV0, edge.mV1) - radius ||
            v > std::max(edge.mV0, edge.mV1) + radius) {
            continue;
        }
        double low = kInfinity;
        double high = -kInfinity;
        // The round ends: discs about the segment's two points.
        for (const auto& [u, end] :
             {std::pair{edge.mU0, edge.mV0}, std::pair{edge.mU1, edge.mV1}}) {
            const double down = v - end;
            const double halfChord = (radius * radius) - (down * down);
            if (halfChord >= 0.0) {
                const double reach = std::sqrt(halfChord);
                low = std::min(low, u - reach);
                high = std::max(high, u + reach);
            }
        }
        // The body: the points that lie alongside the segment, within the half width of its line.
        const double du = edge.mU1 - edge.mU0;
        const double dv = edge.mV1 - edge.mV0;
        const double lengthSquared = (du * du) + (dv * dv);
        if (lengthSquared > 0.0) {
            const double y = v - edge.mV0;
            double xLow = -kInfinity;
            double xHigh = kInfinity;
            Narrow(du, -(dv * y), lengthSquared - (dv * y), xLow, xHigh);
            const double reach = radius * std::sqrt(lengthSquared);
            Narrow(dv, (du * y) - reach, (du * y) + reach, xLow, xHigh);
            if (xLow <= xHigh) {
                low = std::min(low, edge.mU0 + xLow);
                high = std::max(high, edge.mU0 + xHigh);
            }
        }
        if (low > high) {
            continue;
        }
        const std::int64_t first =
            std::max<std::int64_t>(ClampedIndex(std::ceil(low - 0.5), mSamplesAcross), 0);
        const std::int64_t last =
            std::min(ClampedIndex(std::floor(high - 0.5), mSamplesAcross), mSamplesAcross - 1);
        if (first <= last) {
            spans.emplace_back(first, last);
        }
    }

    // Each sample the stroke covers is drawn once, however many of its segments cover it.
    std::ranges::sort(spans);
    const SampleColour& colour = shape.mColour;
    const float cover = shape.mCover;
    std::int64_t next = 0;
    for (const auto& [first, last] : spans) {
        for (std::int64_t k = std::max(first, next); k <= last; ++k) {
            Cover(scratch.mSamples[static_cast<std::size_t>(k)], colour, cover);
        }
        next = std::max(next, last + 1);
    }
}

} // namespace CityGrammar::Detail
