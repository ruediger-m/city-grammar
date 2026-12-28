#pragma once

#include <CityGrammar/Colour.hpp>
#include <CityGrammar/Result.hpp>

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string_view>
#include <vector>

// A Plan, the 2D drawing of a Layout, as a list of coloured shapes in metres, and how it becomes
// pixels, a PNG or an SVG. Nothing here knows what a shape stands for: the code that draws a
// Layout decides that.

namespace CityGrammar {

class Executor;
class LogSink;

/// The most pixels along the longer side of a Plan's picture.
inline constexpr std::int32_t kMaxPlanSidePx = 16384;

/// The pixels along the longer side of a Plan's picture when nobody asks for another number.
inline constexpr std::int32_t kDefaultPlanSidePx = 4096;

/// The shortest side a Plan's area may have, in metres.
inline constexpr double kMinPlanAreaSideM = 0.001;

/// A point in metres east and north of the Settlement's origin.
struct Point {
    /// Metres east.
    double mEast = 0.0;
    /// Metres north.
    double mNorth = 0.0;

    friend constexpr bool operator==(const Point&, const Point&) noexcept = default;
};

/// A run of elements in a list: mCount of them from index mFirst.
struct Range {
    /// The index of the first element.
    std::uint32_t mFirst = 0;
    /// How many elements the run holds.
    std::uint32_t mCount = 0;

    friend constexpr bool operator==(const Range&, const Range&) noexcept = default;
};

/// The elements of a run in a list, such as a line's points, `Span(plan.mPoints, line)`. The view
/// lives as long as the list is unchanged. Precondition: the run lies within the list.
template <class T>
[[nodiscard]] std::span<const T> Span(const std::vector<T>& list, Range range) noexcept {
    return std::span<const T>(list).subspan(range.mFirst, range.mCount);
}

/// A rectangle in metres, north up: its south-west corner, its width east and its height north.
struct PlanArea {
    /// Metres east of the origin to the rectangle's western edge.
    double mEast = 0.0;
    /// Metres north of the origin to the rectangle's southern edge.
    double mNorth = 0.0;
    /// Its width, east to west, in metres.
    double mWidthM = 0.0;
    /// Its height, south to north, in metres.
    double mHeightM = 0.0;

    friend constexpr bool operator==(const PlanArea&, const PlanArea&) noexcept = default;
};

/// What a shape of a Plan is. New kinds go at the end, and values are never reused or renumbered.
enum class ShapeKind : std::uint8_t {
    /// A filled area. Its lines are rings, each one's last point joining its first, which isn't
    /// repeated. A point is inside when a ray from it crosses the rings an odd number of times, so
    /// a hole is a ring inside the outer ring, in either winding.
    Area = 0,
    /// A stroke along its lines, each one a polyline from its first point to its last, mWidthM
    /// wide, with round ends and round joins. A closed outline repeats its first point at its end,
    /// and a line of one point is a dot.
    Stroke = 1,
};

/// A named layer of a Plan, which groups its shapes, such as a layer of Inkscape in the SVG. The
/// layers are listed in their drawing order, from the bottom up. New ones go where they are drawn,
/// so a value may change: store a layer by its name, LayerName, never by its number.
enum class PlanLayer : std::uint8_t {
    /// The Surroundings, drawn beyond the edge of a Borough.
    Surroundings,
    /// The land of the Districts.
    Districts,
    /// The land of the streets.
    Streets,
    /// The Blocks, and the open land on them.
    Blocks,
    /// The borders of the Lots, and the wall lines.
    Lots,
    /// Water, and the railway.
    WaterAndRailway,
    /// The Footprints of the buildings.
    Buildings,
    /// The trees.
    Trees,
    /// The scale bar.
    ScaleBar,
};

/// A layer's name, such as `water-and-railway`: lower case, with hyphens between its words, as the
/// SVG writes it.
[[nodiscard]] constexpr std::string_view LayerName(PlanLayer layer) noexcept {
    switch (layer) {
    case PlanLayer::Surroundings:
        return "surroundings";
    case PlanLayer::Districts:
        return "districts";
    case PlanLayer::Streets:
        return "streets";
    case PlanLayer::Blocks:
        return "blocks";
    case PlanLayer::Lots:
        return "lots";
    case PlanLayer::WaterAndRailway:
        return "water-and-railway";
    case PlanLayer::Buildings:
        return "buildings";
    case PlanLayer::Trees:
        return "trees";
    case PlanLayer::ScaleBar:
        return "scale-bar";
    }
    return "";
}

/// One shape of a Plan: an area or a stroke, in one colour.
struct Shape {
    /// What the shape is.
    ShapeKind mKind = ShapeKind::Area;
    /// Its colour.
    Rgb8 mColour = {};
    /// A stroke's width in metres on the ground, so a bigger picture is only sharper; 0 or more.
    /// An area has none, and ignores it.
    double mWidthM = 0.0;
    /// Its lines, a run in Plan::mLines.
    Range mLines = {};
    /// How much of its colour covers what lies below it, from 0 (none) to 1 (all of it). The shape
    /// is laid over what lies below it as a whole, so a stroke whose lines meet or cross doesn't
    /// darken there.
    double mOpacity = 1.0;
    /// The layer it belongs to; std::nullopt for a shape in none. All shapes of one layer stand
    /// next to each other in Plan::mShapes. RasterisePlan ignores the layers.
    std::optional<PlanLayer> mLayer = std::nullopt;

    friend constexpr bool operator==(const Shape&, const Shape&) noexcept = default;
};

/// A Plan as a list of shapes in metres, which RasterisePlan turns into pixels. It is plain data,
/// so a host may draw it in its own UI, or build one of its own. Every point and width is finite,
/// and the shapes of each layer stand next to each other.
struct Plan {
    /// The rectangle the Plan shows. Shapes may reach beyond it, and are cut off at its edges.
    PlanArea mArea = {};
    /// The colour under every shape: the paper.
    Rgb8 mPaper = {};
    /// The shapes in drawing order: each one is drawn over those before it.
    std::vector<Shape> mShapes = {};
    /// Every line of every shape, shape after shape, each a run of points in mPoints.
    std::vector<Range> mLines = {};
    /// The points of every line, line after line, in metres.
    std::vector<Point> mPoints = {};

    friend bool operator==(const Plan&, const Plan&) = default;
};

/// The pixels a picture of an area has, and the rectangle they cover.
struct PlanGrid {
    /// The number of pixels along each row, from west to east.
    std::int32_t mWidth = 0;
    /// The number of rows, from north to south.
    std::int32_t mHeight = 0;
    /// The side of one pixel, in metres on the ground: pixels are square.
    double mPixelM = 0.0;
    /// The rectangle the pixels cover, exactly mWidth × mPixelM by mHeight × mPixelM metres.
    PlanArea mShown = {};

    friend constexpr bool operator==(const PlanGrid&, const PlanGrid&) noexcept = default;
};

/// The pixels for a picture of `area` with `sizePx` of them along its longer side. The longer side
/// sets the pixels' size; the shorter side gets the whole number of them nearest its length, at
/// least 1, and the pixels are centred on the area, so they cover it to within half a pixel at
/// each end of the shorter side. Preconditions: `sizePx` is from 1 to kMaxPlanSidePx, and both of
/// the area's sides are finite and at least kMinPlanAreaSideM.
[[nodiscard]] PlanGrid PlanGridOf(const PlanArea& area, std::int32_t sizePx) noexcept;

/// The pixels of a Plan. It is a picture, so its rows run north to south: row 0 is the northern
/// row, and east runs along each row.
struct PlanImage {
    /// The number of pixels along each row, from west to east.
    std::int32_t mWidth = 0;
    /// The number of rows, from north to south.
    std::int32_t mHeight = 0;
    /// `mWidth × mHeight` opaque pixels, the pixel in column c of row r at `r × mWidth + c`.
    std::vector<Rgba8> mPixels = {};

    friend bool operator==(const PlanImage&, const PlanImage&) = default;
};

/// Draws a Plan into a picture of its area with `sizePx` pixels along the longer side, on the grid
/// PlanGridOf(plan.mArea, sizePx) gives.
///
/// Each pixel is the mean of 16 samples on a 4 × 4 grid inside it. A sample takes the colour of
/// the last area it lies in, over the paper, and the colours of the strokes over it, each shape
/// laid over what lies below it by its opacity, so two areas that share an edge leave no seam:
/// every sample lies in exactly one of them. A sample on the edge itself belongs to the area to
/// its west, or, on an edge running east to west, to the area to its south. A stroke thinner than
/// the samples' spacing, a quarter of a pixel, is drawn one sample wide and faded by its width, so
/// a thin line fades to a tint instead of breaking into dashes. Each stroke covers a sample at
/// most once, so its lines don't darken where they meet.
///
/// The rows are drawn in bands of 16, one task per band, on `executor`, or all on the calling
/// thread when it is null, so the pixels are the same bit for bit with any executor, on any number
/// of threads. When it is done, it logs the picture at info level, under `LogSource::Plan`, to
/// `logSink`, if there is one.
///
/// Preconditions: the Plan's area and `sizePx` hold PlanGridOf's preconditions, every run lies
/// within its list, every point and width is finite, with widths of 0 or more, and every opacity
/// is from 0 to 1.
[[nodiscard]] PlanImage RasterisePlan(const Plan& plan, std::int32_t sizePx,
                                      Executor* executor = nullptr,
                                      LogSink* logSink = nullptr) noexcept;

/// The picture as the bytes of a PNG file: 8-bit RGB, with no alpha channel and no physical size.
/// It writes no file. Returns `ErrorCode::FileWriteFailed` when the picture is smaller than 1 × 1
/// pixels or doesn't hold `mWidth × mHeight` of them.
[[nodiscard]] Result<std::vector<std::uint8_t>> EncodePng(const PlanImage& image) noexcept;

/// The Plan as the bytes of an SVG file that looks like the PNG of RasterisePlan(plan, sizePx). It
/// writes no file.
///
/// Its `viewBox` is the rectangle that PlanGridOf(plan.mArea, sizePx) shows, in metres, with SVG's
/// y running south, so y is minus north; its width and height are that grid's pixels. The paper is
/// a rectangle over the whole `viewBox`, each area a path filled even-odd and each stroke a path
/// with round ends and joins, its width in metres, all in the Plan's order, with its opacity when
/// that is below 1. Numbers are written exactly, as the shortest decimals that read back to the
/// same doubles.
///
/// The shapes of each layer are in one group, `<g>`, whose `id` and Inkscape label are the layer's
/// name, LayerName, so Inkscape shows it as a layer. A shape without a layer stands outside every
/// group. A Plan without layers gives the same SVG as before layers existed.
///
/// Returns `ErrorCode::FileWriteFailed` when the Plan or `sizePx` breaks RasterisePlan's
/// preconditions, or when the shapes of a layer stand in two separate runs, since two groups can't
/// have the same `id`.
[[nodiscard]] Result<std::vector<std::uint8_t>> EncodeSvg(const Plan& plan,
                                                          std::int32_t sizePx) noexcept;

} // namespace CityGrammar
