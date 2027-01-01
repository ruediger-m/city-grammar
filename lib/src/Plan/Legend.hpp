#pragma once

#include "Layout/Layout.hpp"
#include "Layout/Surroundings.hpp"
#include "Plan/DrawLayout.hpp"

#include <CityGrammar/Colour.hpp>

#include <cstdint>
#include <string>
#include <vector>

// What stands in the legend of a Map: one line for each colour that DrawLayout gives a Layout.

namespace CityGrammar::Detail {

/// How a line of the legend shows its colour.
enum class LegendMark : std::uint8_t {
    /// A small box in its colour, for an area.
    Area,
    /// A short line in its colour, for a stroke.
    Line,
};

/// One line of a Map's legend.
struct LegendLine {
    /// What the colour stands for, such as `Main building`, in UTF-8.
    std::string mName = {};
    /// The colour, as DrawLayout draws it.
    Rgb8 mColour = {};
    /// Whether it shows as a box or as a line.
    LegendMark mMark = LegendMark::Area;

    friend bool operator==(const LegendLine&, const LegendLine&) = default;
};

/// The legend of a Plan that DrawLayout draws of `layout` in `style`, a line for each thing the
/// Layout has, in this order.
///
/// PlanStyle::Coloured: `Main building`; `Public building`, for a Main Building on a Lot with an
/// Amenity; `Side wing or bay`; `Rear building`; `Garage or shed`; `Street`; `Courtyard`; `Garden
/// or green`; `Playground`; `Square`; `Park`; `Cemetery or churchyard`; `Water`; `Bank`; `Quay`;
/// `Land of the railway`; `Embankment`; `Platform`, in the colour of PlatformColourOf; `Tree`;
/// `Block`, for a Block without an Amenity; `District`; `Fields`, the paper, which every Plan shows
/// around the Layout; then, as lines, `Border of a Lot`, `Wall`, `Footpath` and `Track`. Each of
/// the river and the railway, from `Bank` to `Platform` and `Track`, has its line when the Plan
/// shows it (LinesOnPlanOf), and `Water` also for the river's water. A colour of land, from
/// `Courtyard` to `Cemetery or churchyard` and `Block`, has its line when a Block or a piece of
/// open land shows in it, as ColouredColourOf gives them. PlanStyle::BlackPlan: `Building`.
/// PlanStyle::ByEra: for each Era, in the order in which the Districts first name it,
/// `<Era>: main building` and `<Era>: other building`, each only when a Footprint of that kind
/// stands in a District of that Era; then `Street`. The colours are those of DrawLayout.hpp.
///
/// With `surroundings`, which DrawLayout then draws too, PlanStyle::Coloured has a line
/// `Surroundings` in kSurroundingsColours.mBuilding where `Fields` stands without them, and no line
/// `Fields`, since the paper shows no fields then; PlanStyle::ByEra has that line after `Street`.
/// PlanStyle::BlackPlan leaves them out, as its Plan does.
///
/// Preconditions: each Footprint names a Lot of the Layout; for PlanStyle::ByEra, each Lot also
/// names a Block of the Layout, and each Block a District.
[[nodiscard]] std::vector<LegendLine> LegendOf(const Layout& layout, PlanStyle style,
                                               const Surroundings* surroundings = nullptr);

} // namespace CityGrammar::Detail
