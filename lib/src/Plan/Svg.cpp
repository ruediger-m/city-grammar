#include "Basics/Stop.hpp"
#include "Plan/OriginValues.hpp"
#include "Plan/SvgShapes.hpp"
#include "Rules/Utf8.hpp"

#include <CityGrammar/Colour.hpp>
#include <CityGrammar/Plan.hpp>
#include <CityGrammar/Progress.hpp>
#include <CityGrammar/Result.hpp>

#include <algorithm>
#include <array>
#include <atomic>
#include <charconv>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <format>
#include <iterator>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

namespace CityGrammar::Detail {

namespace {

// How many shapes AppendSvgShapes writes between two looks at the flag `stop`: often enough to
// stop soon, also for a Plan of 5,000 Main Buildings, and seldom enough to cost nothing.
constexpr std::size_t kShapesBetweenSvgStops = 256;

// The number of layers, and each one's place among them.
constexpr std::size_t kLayerCount = static_cast<std::size_t>(PlanLayer::ScaleBar) + 1;

std::size_t LayerIndex(PlanLayer layer) noexcept {
    return static_cast<std::size_t>(layer);
}

// SVG's y for a northing, since SVG's y runs south. 0 − north keeps a point on the axis from
// becoming "-0".
std::string YText(double north) {
    return SvgNumber(0.0 - north);
}

// Appends a point as SVG's x and y.
void AppendPoint(std::string& text, const Point& point) {
    text += SvgNumber(point.mEast);
    text += ' ';
    text += YText(point.mNorth);
}

// A shape's lines as an SVG path's data: each line from "M", rings closed with "Z", and a stroke's
// line of one point drawn as a segment of no length, so its round ends make a dot.
std::string PathData(const Plan& plan, const Shape& shape) {
    std::string data;
    for (const Range line : Span(plan.mLines, shape.mLines)) {
        const std::span<const Point> points = Span(plan.mPoints, line);
        if (points.empty()) {
            continue;
        }
        if (!data.empty()) {
            data += ' ';
        }
        data += "M ";
        AppendPoint(data, points.front());
        for (const Point& point : points.subspan(1)) {
            data += " L ";
            AppendPoint(data, point);
        }
        if (shape.mKind == ShapeKind::Area) {
            data += " Z";
        } else if (points.size() == 1) {
            data += " L ";
            AppendPoint(data, points.front());
        }
    }
    return data;
}

} // namespace

// RasterisePlan's preconditions, checked rather than asserted, since a host may build its own
// Plan.
std::optional<std::string> SvgPlanProblem(const Plan& plan) {
    const PlanArea& area = plan.mArea;
    if (!std::isfinite(area.mEast) || !std::isfinite(area.mNorth) || !std::isfinite(area.mWidthM) ||
        !std::isfinite(area.mHeightM) || area.mWidthM < kMinPlanAreaSideM ||
        area.mHeightM < kMinPlanAreaSideM) {
        return std::format("The Plan's area, {} m by {} m, needs finite sides of at least {} m",
                           area.mWidthM, area.mHeightM, kMinPlanAreaSideM);
    }
    for (const Shape& shape : plan.mShapes) {
        if (std::size_t{shape.mLines.mFirst} + shape.mLines.mCount > plan.mLines.size()) {
            return std::string("A shape of the Plan names lines it doesn't hold");
        }
        if (!std::isfinite(shape.mWidthM) || shape.mWidthM < 0.0) {
            return std::format("A stroke of the Plan is {} m wide, but needs a finite width of "
                               "0 or more",
                               shape.mWidthM);
        }
        if (shape.mLayer && LayerIndex(*shape.mLayer) >= kLayerCount) {
            return std::string("A shape of the Plan names a layer that doesn't exist");
        }
        if (!(shape.mOpacity >= 0.0 && shape.mOpacity <= 1.0)) {
            return std::format("A shape of the Plan has an opacity of {}, but needs one from 0 "
                               "to 1",
                               shape.mOpacity);
        }
    }
    for (const Range line : plan.mLines) {
        if (std::size_t{line.mFirst} + line.mCount > plan.mPoints.size()) {
            return std::string("A line of the Plan names points it doesn't hold");
        }
    }
    if (!std::ranges::all_of(plan.mPoints, [](const Point& point) {
            return std::isfinite(point.mEast) && std::isfinite(point.mNorth);
        })) {
        return std::string("A point of the Plan isn't finite");
    }
    // Each layer becomes one group with the layer's name as its id, so its shapes must stand
    // together.
    std::array<bool, kLayerCount> ended{};
    std::optional<PlanLayer> current;
    for (const Shape& shape : plan.mShapes) {
        if (shape.mLayer == current) {
            continue;
        }
        if (current) {
            ended[LayerIndex(*current)] = true;
        }
        if (shape.mLayer && ended[LayerIndex(*shape.mLayer)]) {
            return std::format("The shapes of the layer {} stand in two separate runs, but a "
                               "layer's shapes must stand next to each other",
                               LayerName(*shape.mLayer));
        }
        current = shape.mLayer;
    }
    return std::nullopt;
}

std::string SvgNumber(double value) {
    std::array<char, 32> buffer{};
    const std::to_chars_result result =
        std::to_chars(buffer.data(), buffer.data() + buffer.size(), value);
    return {buffer.data(), result.ptr};
}

std::string SvgColour(Rgb8 colour) {
    return std::format("#{:02x}{:02x}{:02x}", colour.mRed, colour.mGreen, colour.mBlue);
}

void AppendXmlEscaped(std::string& xml, std::string_view text) {
    for (const char character : text) {
        switch (character) {
        case '&':
            xml += "&amp;";
            break;
        case '<':
            xml += "&lt;";
            break;
        case '>':
            xml += "&gt;";
            break;
        case '"':
            xml += "&quot;";
            break;
        case '\'':
            xml += "&#39;";
            break;
        case '\r':
            xml += "&#13;";
            break;
        default:
            xml += character;
        }
    }
}

bool AppendSvgShapes(std::string& svg, const Plan& plan, const std::atomic<bool>* stop) {
    std::optional<PlanLayer> group;
    for (std::size_t index = 0; index < plan.mShapes.size(); ++index) {
        if (index % kShapesBetweenSvgStops == 0 && IsStopped(stop)) {
            return false;
        }
        const Shape& shape = plan.mShapes[index];
        if (shape.mLayer != group) {
            if (group) {
                svg += "</g>\n";
            }
            group = shape.mLayer;
            if (group) {
                const std::string_view name = LayerName(*group);
                std::format_to(std::back_inserter(svg),
                               "<g id=\"{}\" inkscape:groupmode=\"layer\" inkscape:label=\"{}\">\n",
                               name, name);
            }
        }
        const std::string data = PathData(plan, shape);
        if (data.empty()) {
            continue;
        }
        // A shape that covers less than all of what lies below says by how much. SVG lays a path
        // over what lies below as a whole, as the rasteriser does, so a stroke's crossings don't
        // darken.
        const std::string opacity =
            shape.mOpacity < 1.0 ? std::format(" {}-opacity=\"{}\"",
                                               shape.mKind == ShapeKind::Area ? "fill" : "stroke",
                                               SvgNumber(shape.mOpacity))
                                 : std::string{};
        switch (shape.mKind) {
        case ShapeKind::Area:
            std::format_to(std::back_inserter(svg),
                           "<path fill=\"{}\" fill-rule=\"evenodd\"{} d=\"{}\"/>\n",
                           SvgColour(shape.mColour), opacity, data);
            break;
        case ShapeKind::Stroke:
            std::format_to(std::back_inserter(svg),
                           "<path fill=\"none\" stroke=\"{}\" stroke-width=\"{}\"{} "
                           "stroke-linecap=\"round\" stroke-linejoin=\"round\" d=\"{}\"/>\n",
                           SvgColour(shape.mColour), SvgNumber(shape.mWidthM), opacity, data);
            break;
        }
    }
    if (group) {
        svg += "</g>\n";
    }
    return true;
}

} // namespace CityGrammar::Detail

namespace CityGrammar {

namespace {

Unexpected Malformed(std::string message) {
    return Unexpected(Error{.mCode = ErrorCode::FileWriteFailed, .mMessage = std::move(message)});
}

// Whether XML 1.0 allows a character: a tab, a line feed, a carriage return, and from U+0020 on but
// for the surrogates, which valid UTF-8 doesn't hold, and U+FFFE and U+FFFF.
bool XmlAllows(char32_t character) noexcept {
    return character == U'\t' || character == U'\n' || character == U'\r' ||
           (character >= 0x20 && character != 0xFFFE && character != 0xFFFF);
}

// Appends text to `svg`, escaped, without the characters XML doesn't allow. Precondition: valid
// UTF-8.
void AppendXmlText(std::string& svg, std::string_view text) {
    const Detail::CodePoints decoded = Detail::DecodeUtf8(text);
    std::string kept;
    kept.reserve(text.size());
    for (std::size_t i = 0; i < decoded.mCodePoints.size(); ++i) {
        if (XmlAllows(decoded.mCodePoints[i])) {
            kept += text.substr(decoded.mByteOffsets[i],
                                decoded.mByteOffsets[i + 1] - decoded.mByteOffsets[i]);
        }
    }
    Detail::AppendXmlEscaped(svg, kept);
}

// The origin values as one line of metadata, in their order.
void AppendOriginValues(std::string& svg, std::span<const OriginValue> originValues) {
    svg += "<metadata><origin xmlns=\"https://github.com/ruediger-m/city-grammar\">";
    for (const OriginValue& value : originValues) {
        svg += "<value name=\"";
        AppendXmlText(svg, value.mName);
        svg += "\">";
        AppendXmlText(svg, value.mValue);
        svg += "</value>";
    }
    svg += "</origin></metadata>\n";
}

} // namespace

Result<std::vector<std::uint8_t>> EncodeSvg(const Plan& plan, std::int32_t sizePx,
                                            std::span<const OriginValue> originValues,
                                            ProgressRef progress,
                                            const std::atomic<bool>* stop) noexcept {
    if (Detail::IsStopped(stop)) {
        return Unexpected(Detail::StoppedError());
    }
    if (sizePx < 1 || sizePx > kMaxPlanSidePx) {
        return Malformed(
            std::format("A Plan's picture has 1 to {} pixels along its longer side, not {}",
                        kMaxPlanSidePx, sizePx));
    }
    if (std::optional<std::string> problem = Detail::SvgPlanProblem(plan)) {
        return Malformed(std::move(*problem));
    }
    if (std::optional<std::string> problem = Detail::OriginValuesProblem(originValues)) {
        return Unexpected(Error{.mCode = ErrorCode::OutOfRange, .mMessage = std::move(*problem)});
    }
    progress({.mStep = Step::Encoding, .mShare = 0.0});
    const PlanGrid grid = PlanGridOf(plan.mArea, sizePx);
    const PlanArea& shown = grid.mShown;

    // The viewBox in metres, north up, and the picture's size in pixels, so the SVG and the PNG
    // look alike. The paper lies under everything, over the whole viewBox.
    const std::string x = Detail::SvgNumber(shown.mEast);
    const std::string y = Detail::SvgNumber(0.0 - (shown.mNorth + shown.mHeightM));
    const std::string width = Detail::SvgNumber(shown.mWidthM);
    const std::string height = Detail::SvgNumber(shown.mHeightM);
    // Inkscape's namespace only when a layer needs it, so a Plan without layers stays as it was.
    const bool hasLayers = std::ranges::any_of(
        plan.mShapes, [](const Shape& shape) { return shape.mLayer.has_value(); });
    std::string svg = "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n";
    std::format_to(std::back_inserter(svg),
                   "<svg xmlns=\"http://www.w3.org/2000/svg\"{} version=\"1.1\" width=\"{}\" "
                   "height=\"{}\" viewBox=\"{} {} {} {}\">\n",
                   hasLayers ? std::format(" xmlns:inkscape=\"{}\"", Detail::kInkscapeNamespace)
                             : std::string{},
                   grid.mWidth, grid.mHeight, x, y, width, height);
    // Without origin values, the SVG stays as it was before they existed.
    if (!originValues.empty()) {
        AppendOriginValues(svg, originValues);
    }
    std::format_to(std::back_inserter(svg),
                   "<rect x=\"{}\" y=\"{}\" width=\"{}\" height=\"{}\" fill=\"{}\"/>\n", x, y,
                   width, height, Detail::SvgColour(plan.mPaper));
    if (!Detail::AppendSvgShapes(svg, plan, stop)) {
        return Unexpected(Detail::StoppedError());
    }
    svg += "</svg>\n";
    std::vector<std::uint8_t> bytes(svg.begin(), svg.end());
    progress({.mStep = Step::Encoding, .mShare = 1.0});
    // The host may stop the work while it hears that the step has ended.
    if (Detail::IsStopped(stop)) {
        return Unexpected(Detail::StoppedError());
    }
    return bytes;
}

} // namespace CityGrammar
