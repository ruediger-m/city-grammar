#include "Layout/Bank.hpp"

#include "Geometry/Clipper.hpp"
#include "Geometry/Grid.hpp"
#include "Layout/Layout.hpp"
#include "Layout/Passages.hpp"

#include <optional>
#include <span>
#include <utility>
#include <vector>

namespace CityGrammar::Detail {

std::optional<Bank> BankOf(const Layout& layout, std::span<const Ring> streetLand, double halfLandM,
                           std::span<const Ring> within) noexcept {
    Bank result;
    if (!layout.mRiver.has_value()) {
        return result;
    }
    const River& river = *layout.mRiver;
    // Each step may fail only when Clipper2 does. The Plan has always taken these steps in this
    // order, and another one would round its points differently.
    bool failed = false;
    const auto boolean = [&](BooleanOperation operation, std::span<const Ring> a,
                             std::span<const Ring> b) {
        std::optional<Rings> rings = Boolean(operation, a, b);
        failed = failed || !rings.has_value();
        return std::move(rings).value_or(Rings{});
    };
    Rings bank = boolean(BooleanOperation::Intersection,
                         boolean(BooleanOperation::Difference,
                                 boolean(BooleanOperation::Difference, river.mLand, river.mWater),
                                 streetLand),
                         within);
    if (LookOfLines(layout).mQuay) {
        std::vector<Ring> districts;
        for (const District& district : layout.mDistricts) {
            districts.insert(districts.end(), district.mOutline.begin(), district.mOutline.end());
        }
        std::optional<Rings> reach =
            OffsetRings(boolean(BooleanOperation::Union, districts, {}),
                        MetresToGu(halfLandM + kQuayBeyondHalfLandM), OffsetJoin::Mitre);
        failed = failed || !reach.has_value();
        result.mQuayReach = std::move(reach).value_or(Rings{});
        result.mQuay = boolean(BooleanOperation::Intersection, bank, result.mQuayReach);
        result.mGreen = boolean(BooleanOperation::Difference, bank, result.mQuayReach);
    } else {
        result.mGreen = std::move(bank);
    }
    if (failed) {
        return std::nullopt;
    }
    return result;
}

} // namespace CityGrammar::Detail
