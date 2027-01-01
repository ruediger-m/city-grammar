#pragma once

#include <CityGrammar/Colour.hpp>
#include <CityGrammar/Progress.hpp>
#include <CityGrammar/Result.hpp>

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

// A Plan, the 2D drawing of a Layout, as a list of coloured shapes in metres, and how it becomes
// pixels, a PNG or an SVG. Nothing here knows what a shape stands for: the code that draws a
// Layout decides that. Only the names of its styles, PlanStyle, stand here, so that a host can ask
// for one.

namespace CityGrammar {

class Executor;
class LogSink;

/// The most pixels along the longer side of a Plan's picture.
inline constexpr std::int32_t kMaxPlanSidePx = 16384;

/// The pixels along the longer side of a Plan's picture when nobody asks for another number.
inline constexpr std::int32_t kDefaultPlanSidePx = 4096;

/// The shortest side a Plan's area may have, in metres.
inline constexpr double kMinPlanAreaSideM = 0.001;

/// How a Plan of a Settlement is coloured, by MakePlan and on a Map.
enum class PlanStyle : std::uint8_t {
    /// Every element of the Layout in a colour of its kind. The option `coloured`.
    Coloured,
    /// Only the buildings, black on white. The option `black_plan`.
    BlackPlan,
    /// The land of the streets and the buildings, each building in the colour of its Era. The
    /// option `by_era`.
    ByEra,
};

/// What a Plan of a Settlement shows. Without a change it is the coloured Plan with a scale bar.
struct PlanOptions {
    /// How it is coloured.
    PlanStyle mStyle = PlanStyle::Coloured;
    /// Whether a scale bar stands below the drawing, in the layer `scale-bar`.
    bool mScaleBar = true;
};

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

/// A name and its value that say how a Settlement was made, such as `Seed` and `4`: one of its
/// origin values. The PNG and SVG of a Plan, a Map and a GLB file can hold them.
///
/// The name is ours, never a person's. In the PNG and the SVG it has 1 to 79 characters of
/// printable ASCII, no space at either end and no two spaces in a row, as a keyword of PNG must.
/// The value is any valid UTF-8, also with line breaks, and may be empty. A caller never puts a
/// path or the name of a person into one, because the file may be passed on.
struct OriginValue {
    /// The name, such as `Seed`.
    std::string mName = {};
    /// The value as text, such as `4`.
    std::string mValue = {};

    friend bool operator==(const OriginValue&, const OriginValue&) = default;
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
/// `progress` hears, on the calling thread, the step Step::Plan with the share 0 when it starts
/// and 1 when it is done. When the host sets the flag `stop`, from any thread, each band that
/// hasn't begun is left out, and one that has stops after the row it draws, so it returns soon
/// with what it has so far, without the share 1 and without the record in the log. Such a picture
/// is incomplete, and the caller tells it from the flag: it has the grid's size, and the rows left
/// out hold pixels of 0 in every channel; stopped before it has made room for its pixels, which
/// takes a few hundred milliseconds in the largest picture, it is empty, 0 by 0 pixels. Without
/// `stop`, or with a flag that is never set, the pixels are the same as without it.
///
/// Preconditions: the Plan's area and `sizePx` hold PlanGridOf's preconditions, every run lies
/// within its list, every point and width is finite, with widths of 0 or more, and every opacity
/// is from 0 to 1.
[[nodiscard]] PlanImage RasterisePlan(const Plan& plan, std::int32_t sizePx,
                                      Executor* executor = nullptr, LogSink* logSink = nullptr,
                                      ProgressRef progress = {},
                                      const std::atomic<bool>* stop = nullptr) noexcept;

/// The picture as the bytes of a PNG file: 8-bit RGB, with no alpha channel and no physical size.
/// It writes no file.
///
/// Each of `originValues`, in the order of the list, becomes one `iTXt` chunk that isn't
/// compressed, with the name as its keyword, and no language and no translated keyword. The chunks
/// stand where lodepng puts them, after the pixels. A zero byte can't stand in such a chunk, so it
/// is left out of the value. Nothing else is added: no name of a program, no time and no physical
/// size, so without origin values the file is what it was before they existed. A caller never puts
/// a path or the name of a person into a value.
///
/// Returns `ErrorCode::FileWriteFailed` when the picture is smaller than 1 × 1 pixels or doesn't
/// hold `mWidth × mHeight` of them, and `ErrorCode::OutOfRange` when the name of an origin value
/// isn't 1 to 79 characters of printable ASCII, has a space at either end or two spaces in a row,
/// or its value isn't valid UTF-8, with a sentence that says which one. A value may hold line
/// breaks and may be empty. Returns `ErrorCode::NotEnoughMemory` when there isn't enough memory,
/// also while it checks them.
///
/// `progress` hears, on the calling thread, the step Step::Encoding with the share 0 when it
/// starts and 1 when it is done. When the host sets the flag `stop`, from any thread, it returns
/// `ErrorCode::Stopped` and no bytes. It looks at the flag every few rows while it turns the
/// pixels into the rows of the PNG, and once while lodepng works, after it has filtered the rows
/// and before it packs them. Filtering and packing can't stop, and take long in a big picture: in
/// the largest one, about one and two seconds. Without `stop`, or with a flag that is never set,
/// the bytes are the same as without it.
[[nodiscard]] Result<std::vector<std::uint8_t>>
EncodePng(const PlanImage& image, std::span<const OriginValue> originValues = {},
          ProgressRef progress = {}, const std::atomic<bool>* stop = nullptr) noexcept;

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
/// When there are `originValues`, a line stands right after the opening `<svg>`: a `metadata`
/// element around `<origin xmlns="https://github.com/ruediger-m/city-grammar">`, which holds one
/// element such as `<value name="Seed">4</value>` for each, in the order of the list. The address
/// is only a name for the format, and nothing loads it. Names and values are escaped as a Map
/// escapes the texts of a person, `&`, `<`, `>` and both quotes, and characters that XML 1.0
/// doesn't allow are left out. A line feed and a tab stay, and a carriage return is written as
/// `&#13;`, so a reader doesn't turn it into a line feed. Without origin values the SVG is what it
/// was before they existed. A caller never puts a path or the name of a person into a value.
///
/// Returns `ErrorCode::FileWriteFailed` when the Plan or `sizePx` breaks RasterisePlan's
/// preconditions, or when the shapes of a layer stand in two separate runs, since two groups can't
/// have the same `id`; `ErrorCode::OutOfRange` when the name of an origin value isn't 1 to 79
/// characters of printable ASCII, has a space at either end or two spaces in a row, as in the PNG,
/// or its value isn't valid UTF-8, with a sentence that says which one. A value may hold line
/// breaks and may be empty.
///
/// `progress` hears, on the calling thread, the step Step::Encoding with the share 0 when it
/// starts and 1 when it is done. When the host sets the flag `stop`, from any thread, it returns
/// `ErrorCode::Stopped` and no bytes; it looks at the flag every few shapes. Without `stop`, or
/// with a flag that is never set, the bytes are the same as without it.
[[nodiscard]] Result<std::vector<std::uint8_t>>
EncodeSvg(const Plan& plan, std::int32_t sizePx, std::span<const OriginValue> originValues = {},
          ProgressRef progress = {}, const std::atomic<bool>* stop = nullptr) noexcept;

} // namespace CityGrammar
