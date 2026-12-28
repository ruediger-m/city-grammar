#include "Rules/BuildingLook.hpp"

#include "Basics/Assert.hpp"
#include "Rules/CaseValues.hpp"
#include "Rules/Colours.hpp"
#include "Rules/Evaluation.hpp"
#include "Rules/Facts.hpp"
#include "Rules/RuleFile.hpp"

#include <cstddef>
#include <optional>
#include <string>
#include <string_view>
#include <variant>

namespace CityGrammar::Detail {

namespace {

// The index of the colour called `name`, which exists.
std::size_t ColourIndex(std::string_view name) noexcept {
    const std::optional<std::size_t> index = FindColour(name);
    CITY_GRAMMAR_ASSERT(index.has_value(), "the colour exists");
    return index.value_or(0);
}

// The index in Facts() of the fact called `name`, which exists.
std::size_t FactIndex(std::string_view name) noexcept {
    const Fact* fact = FindFact(name);
    CITY_GRAMMAR_ASSERT(fact != nullptr, "the fact exists");
    return fact != nullptr ? static_cast<std::size_t>(fact - Facts().data()) : 0;
}

// The colour from `cases`, or `fallback` when none applies.
std::size_t Colour(Evaluator& evaluator, const Cases<WordOrShares<std::size_t>>& cases,
                   std::string_view key, const FactValues& facts, const Place& place,
                   std::size_t fallback) {
    const std::optional<std::size_t> colour =
        FirstWord(evaluator, cases, key, facts, place,
                  [](const std::string& name) { return FindColour(name); });
    return colour.value_or(fallback);
}

} // namespace

BuildingLook WorkOutBuildingLook(Evaluator& evaluator, const DistrictKind& kind,
                                 const FactValues& facts, const Place& place) noexcept {
    const auto* roof = std::get_if<std::string>(&facts.Get(FactIndex("building.roof")));
    CITY_GRAMMAR_ASSERT(roof != nullptr, "`building.roof` is a word");
    const bool flat =
        roof != nullptr && *roof == RoofNames()[static_cast<std::size_t>(RoofKind::Flat)];
    const auto* baseHeightM = std::get_if<double>(&facts.Get(FactIndex("building.base_height")));
    CITY_GRAMMAR_ASSERT(baseHeightM != nullptr, "`building.base_height` is a number");

    BuildingLook look;
    look.mWallColour =
        Colour(evaluator, kind.mWallColour, "wall_colour", facts, place, ColourIndex("cream"));
    look.mGroundFloorColour = Colour(evaluator, kind.mGroundFloorColour, "ground_floor_colour",
                                     facts, place, look.mWallColour);
    look.mRoofColour =
        Colour(evaluator, kind.mRoofColour, "roof_colour", facts, place, ColourIndex("red"));
    look.mUpperRoofColour = Colour(evaluator, kind.mUpperRoofColour, "upper_roof_colour", facts,
                                   place, look.mRoofColour);
    look.mFrameColour = Colour(evaluator, kind.mFrameColour, "frame_colour", facts, place,
                               ColourIndex("white_frame"));

    look.mEavesOverhangM = FirstSize(evaluator, kind.mEavesOverhangM, "eaves_overhang", facts,
                                     place, flat ? 0.0 : kDefaultEavesOverhangM);
    look.mPlinthHeightM = FirstSize(evaluator, kind.mPlinthHeightM, "plinth_height", facts, place,
                                    baseHeightM != nullptr ? *baseHeightM : 0.0);
    look.mWindowWidthM = FirstSize(evaluator, kind.mWindowWidthM, "window_width", facts, place,
                                   kDefaultWindowWidthM, true);
    look.mWindowHeightM = FirstSize(evaluator, kind.mWindowHeightM, "window_height", facts, place,
                                    kDefaultWindowHeightM, true);
    look.mWindowSillM =
        FirstSize(evaluator, kind.mWindowSillM, "window_sill", facts, place, kDefaultWindowSillM);
    // On another roof there is no flat top to set a floor back on, so nothing is rolled for it.
    if (flat) {
        look.mSetBackFloorM =
            FirstSize(evaluator, kind.mSetBackFloorM, "set_back_floor", facts, place, 0.0);
    }
    return look;
}

} // namespace CityGrammar::Detail
