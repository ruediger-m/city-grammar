#include "Layout/FootprintKinds.hpp"

#include "Layout/Layout.hpp"
#include "Rules/Facts.hpp"

#include <cstddef>
#include <string_view>

namespace CityGrammar::Detail {

// A word for each BuildingPart.
static_assert(kBuildingPartWords.size() == static_cast<std::size_t>(BuildingPart::Bay) + 1);

RoofType RoofTypeOf(RoofKind roof) noexcept {
    switch (roof) {
    case RoofKind::Flat:
        return RoofType::Flat;
    case RoofKind::Gabled:
        return RoofType::Gabled;
    case RoofKind::Hipped:
        return RoofType::Hipped;
    case RoofKind::Mansard:
        return RoofType::Mansard;
    case RoofKind::SteepToStreet:
        break;
    }
    return RoofType::SteepToStreet;
}

RoofKind RoofKindOf(RoofType roof) noexcept {
    switch (roof) {
    case RoofType::Flat:
        return RoofKind::Flat;
    case RoofType::Gabled:
        return RoofKind::Gabled;
    case RoofType::Hipped:
        return RoofKind::Hipped;
    case RoofType::Mansard:
        return RoofKind::Mansard;
    case RoofType::SteepToStreet:
        break;
    }
    return RoofKind::SteepToStreet;
}

std::string_view PartWord(BuildingPart part) noexcept {
    return kBuildingPartWords[static_cast<std::size_t>(part)];
}

} // namespace CityGrammar::Detail
