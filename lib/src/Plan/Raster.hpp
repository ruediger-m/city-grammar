#pragma once

#include <CityGrammar/Colour.hpp>
#include <CityGrammar/Plan.hpp>

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <utility>
#include <vector>

// The rasteriser behind RasterisePlan: a Plan's shapes, moved into sample units once, then drawn
// band by band.

namespace CityGrammar::Detail {

/// The samples along each side of a pixel, so a pixel has 4 × 4 = 16 of them.
inline constexpr std::int32_t kSamplesPerSide = 4;

/// The pixel rows one task draws. The task count comes from the picture's height alone, never
/// from the number of threads.
inline constexpr std::int32_t kRowsPerBand = 16;

/// A Plan ready to rasterise on a grid. Its points are in samples: u from the grid's western
/// edge eastward and v from its northern edge southward, so sample (k, j) lies at (k + 0.5,
/// j + 0.5). Every point is moved by the same sums, so two shapes that hold the same point in
/// metres hold the same point in samples, bit for bit, and so share their edges exactly.
class Raster final {
public:
    /// Prepares `plan` for `grid`, which must be PlanGridOf(plan.mArea, sizePx) for some size.
    /// The Plan's preconditions are RasterisePlan's.
    Raster(const Plan& plan, const PlanGrid& grid);

    /// The number of bands, kRowsPerBand rows each, the last one perhaps fewer.
    [[nodiscard]] std::size_t BandCount() const noexcept;

    /// Draws the rows of one band into `image`, which is the grid's size. Bands touch only their
    /// own rows, so they can be drawn at once on different threads. When the host has set the flag
    /// `stop`, it draws no further row, and leaves the rows it hasn't drawn as they were.
    void DrawBand(std::size_t band, PlanImage& image,
                  const std::atomic<bool>* stop = nullptr) const;

private:
    // One colour of a sample, sRGB from 0 to 255 per channel, kept unrounded until the pixel.
    struct SampleColour {
        float mRed = 0.0f;
        float mGreen = 0.0f;
        float mBlue = 0.0f;
    };

    // An area's edge or a stroke's segment, in samples. An area's edges run from the lower v to
    // the higher, whichever way the ring goes, so an edge two areas share is the same edge in both,
    // and gives the same crossings; edges along a row are left out, since they cross none.
    struct Edge {
        double mU0 = 0.0;
        double mV0 = 0.0;
        double mU1 = 0.0;
        double mV1 = 0.0;
    };

    // A shape in samples: its edges, its colour and how much of it covers what lies below.
    struct RasterShape {
        ShapeKind mKind = ShapeKind::Area;
        SampleColour mColour;
        // The shape's opacity, times a stroke's width in samples when it is thinner than one.
        float mCover = 1.0f;
        // A stroke's half width in samples, at least half a sample; 0 for an area.
        double mRadius = 0.0;
        std::size_t mFirstEdge = 0;
        std::size_t mEdgeCount = 0;
        // The rows of samples it may cover: v from mTop to mBottom.
        double mTop = 0.0;
        double mBottom = 0.0;
    };

    // The working memory of one task, reused for each row of samples.
    struct Scratch {
        std::vector<SampleColour> mSamples;
        std::vector<SampleColour> mSums;
        std::vector<double> mCrossings;
        // A stroke's runs of samples on the row, first and last index, before they are merged.
        std::vector<std::pair<std::int64_t, std::int64_t>> mSpans;
    };

    void DrawSampleRow(std::int64_t sampleRow, const std::vector<std::size_t>& shapes,
                       Scratch& scratch) const;
    // Covers `sample` with `colour`: all of it at a cover of 1, else that share of the way to it.
    static void Cover(SampleColour& sample, const SampleColour& colour, float cover) noexcept;
    void FillArea(const RasterShape& shape, double v, Scratch& scratch) const;
    void DrawStroke(const RasterShape& shape, double v, Scratch& scratch) const;

    std::int32_t mWidth = 0;
    std::int32_t mHeight = 0;
    std::int64_t mSamplesAcross = 0;
    SampleColour mPaper;
    std::vector<RasterShape> mShapes;
    std::vector<Edge> mEdges;
};

} // namespace CityGrammar::Detail
