#pragma once

#include <CityGrammar/Colour.hpp>
#include <CityGrammar/Plan.hpp>

#include <atomic>
#include <cstddef>
#include <optional>
#include <string>
#include <string_view>

// The parts of EncodeSvg that a file with a Plan inside it shares: the check of the Plan, the
// numbers, the escaping of text, and the shapes in their groups.

namespace CityGrammar::Detail {

/// The namespace of Inkscape, which the groups of AppendSvgShapes use for their labels.
inline constexpr std::string_view kInkscapeNamespace =
    "http://www.inkscape.org/namespaces/inkscape";

/// How many shapes AppendSvgShapes writes between two looks at the flag `stop`: often enough to
/// stop soon, also for a Plan of 5,000 Main Buildings, and seldom enough to cost nothing.
inline constexpr std::size_t kShapesBetweenSvgStops = 256;

/// Why EncodeSvg can't write the Plan, whatever its size in pixels, or std::nullopt when it can:
/// an area without finite sides of at least kMinPlanAreaSideM, a run outside its list, a point or
/// width that isn't finite, a negative width, an opacity outside 0 to 1, or the shapes of one layer
/// in two separate runs. The sentence is the one EncodeSvg returns.
[[nodiscard]] std::optional<std::string> SvgPlanProblem(const Plan& plan);

/// The number as the shortest decimal that reads back to the same double, in any locale.
[[nodiscard]] std::string SvgNumber(double value);

/// The colour as SVG writes it, such as `#dfe5c3`.
[[nodiscard]] std::string SvgColour(Rgb8 colour);

/// Appends `text` to `xml`, escaped for the text and the attributes of XML and HTML alike, so it
/// can't end an element, open one or add an attribute: `&`, `<`, `>`, `"` and `'` become
/// references, and so does a carriage return, `&#13;`, which a reader would otherwise turn into a
/// line feed. Every other character stays, so a caller leaves out first what XML doesn't allow.
void AppendXmlEscaped(std::string& xml, std::string_view text);

/// Appends the Plan's shapes to `svg` as EncodeSvg writes them: each area a path filled even-odd,
/// each stroke a path with round ends and joins, in metres, with SVG's y as minus north, and the
/// shapes of each layer in a group with the layer's name as its `id` and Inkscape label. The
/// element around them must declare the prefix `inkscape` for kInkscapeNamespace when the Plan has
/// layers. Returns false, with only some of the shapes appended, when the host sets the flag
/// `stop`, at which it looks every kShapesBetweenSvgStops shapes, and else true. Precondition:
/// SvgPlanProblem finds nothing.
[[nodiscard]] bool AppendSvgShapes(std::string& svg, const Plan& plan,
                                   const std::atomic<bool>* stop = nullptr);

} // namespace CityGrammar::Detail
