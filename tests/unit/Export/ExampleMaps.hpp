#pragma once

#include "Export/Map.hpp"
#include "Layout/Layout.hpp"
#include "Plan/DrawLayout.hpp"
#include "Plan/Legend.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <format>
#include <string>
#include <string_view>

// What the column of a Map shows, for the tests and for the program that writes a Map to look at.
namespace ExampleMaps {

/// The number of Main Buildings in a Layout.
inline std::uint64_t MainBuildingCount(const CityGrammar::Detail::Layout& layout) {
    return static_cast<std::uint64_t>(std::ranges::count_if(
        layout.mFootprints, [](const CityGrammar::Detail::Footprint& footprint) {
            return footprint.mPart == CityGrammar::Detail::BuildingPart::MainBuilding;
        }));
}

/// The column of a Map of `layout` in `style`, with a short title and two origin values.
inline CityGrammar::Detail::MapContent ShortContent(const CityGrammar::Detail::Layout& layout,
                                                    CityGrammar::Detail::PlanStyle style,
                                                    CityGrammar::Detail::Paper paper) {
    return {.mTitle = "Example Layout",
            .mMainBuildingCount = MainBuildingCount(layout),
            .mLegend = CityGrammar::Detail::LegendOf(layout, style),
            .mOriginValues = {{.mName = "Seed", .mValue = "4"},
                              {.mName = "Region", .mValue = "Saxony"}},
            .mPaper = paper};
}

/// The full column of the spec for a Map of `layout` in `style`: a title of 200 characters, the
/// legend and ten Phases among the origin values.
inline CityGrammar::Detail::MapContent FullContent(const CityGrammar::Detail::Layout& layout,
                                                   CityGrammar::Detail::PlanStyle style,
                                                   CityGrammar::Detail::Paper paper) {
    // 200 characters, not bytes: each ß takes two.
    std::string title;
    for (std::size_t characters = 0; characters < 200;) {
        for (const char byte : std::string_view("Neustadt an der Weinstraße ")) {
            const bool starts = (static_cast<unsigned char>(byte) & 0xC0U) != 0x80U;
            if (starts && characters == 200) {
                break;
            }
            characters += starts ? 1 : 0;
            title += byte;
        }
    }
    CityGrammar::Detail::MapContent content{.mTitle = title,
                                            .mMainBuildingCount = 123456,
                                            .mLegend = CityGrammar::Detail::LegendOf(layout, style),
                                            .mPaper = paper};
    content.mOriginValues.push_back({.mName = "Seed", .mValue = "4044280591"});
    content.mOriginValues.push_back({.mName = "Region", .mValue = "Saxony"});
    for (int phase = 1; phase <= 10; ++phase) {
        const int count = phase * 250;
        const std::string countText = count < 1000
                                          ? std::format("{}", count)
                                          : std::format("{},{:03}", count / 1000, count % 1000);
        content.mOriginValues.push_back(
            {.mName = std::format("Phase {}", phase),
             .mValue = std::format("Gründerzeit, {} Main Buildings", countText)});
    }
    return content;
}

} // namespace ExampleMaps
