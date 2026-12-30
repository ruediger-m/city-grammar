#include "Layout/FootprintKinds.hpp"

#include "Basics/Assert.hpp"
#include "Layout/Layout.hpp"
#include "Rules/Facts.hpp"

#include <cstddef>
#include <span>
#include <string_view>

namespace CityGrammar::Detail {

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
    // The words sit in Rules, below the Layout's BuildingPart, so no static_assert can tie the two
    // together: a part without a word reads no word rather than past the end.
    const std::span<const std::string_view> words = BuildingPartWords();
    const auto index = static_cast<std::size_t>(part);
    CITY_GRAMMAR_ASSERT(words.size() == static_cast<std::size_t>(BuildingPart::Bay) + 1,
                        "a word for each BuildingPart");
    return index < words.size() ? words[index] : std::string_view{};
}

} // namespace CityGrammar::Detail
