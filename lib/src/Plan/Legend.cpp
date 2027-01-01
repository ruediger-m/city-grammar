#include "Plan/Legend.hpp"

#include "Basics/Assert.hpp"
#include "Layout/Layout.hpp"
#include "Layout/Passages.hpp"
#include "Layout/StreetLand.hpp"
#include "Plan/DrawLayout.hpp"
#include "Plan/DrawSurroundings.hpp"
#include "Plan/Platforms.hpp"

#include <CityGrammar/Colour.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace CityGrammar::Detail {

namespace {

bool HasPart(const Layout& layout, BuildingPart part) {
    return std::ranges::any_of(layout.mFootprints,
                               [&](const Footprint& footprint) { return footprint.mPart == part; });
}

// Whether a Block, a piece of open land or a small square of the Corner land shows in `colour` in
// the style PlanStyle::Coloured.
bool HasLand(const Layout& layout, Rgb8 colour) {
    return std::ranges::any_of(
               layout.mBlocks,
               [&](const Block& block) { return ColouredColourOf(block) == colour; }) ||
           std::ranges::any_of(
               layout.mOpenLand,
               [&](const OpenLand& land) { return ColouredColourOf(land.mKind) == colour; }) ||
           std::ranges::any_of(layout.mCornerLand, [&](const CornerLand& land) {
               return ColouredColourOf(land.mKind) == colour;
           });
}

// Whether a Main Building stands on a Lot with an Amenity, or, with `amenity` false, on one
// without.
bool HasMainBuilding(const Layout& layout, bool amenity) {
    return std::ranges::any_of(layout.mFootprints, [&](const Footprint& footprint) {
        if (footprint.mPart != BuildingPart::MainBuilding) {
            return false;
        }
        CITY_GRAMMAR_ASSERT(footprint.mLot < layout.mLots.size(), "A Footprint names its Lot");
        return layout.mLots[footprint.mLot].mAmenity.has_value() == amenity;
    });
}

std::vector<LegendLine> ColouredLegend(const Layout& layout, const Surroundings* surroundings) {
    // When it can't be worked out, which is our bug, the Plan leaves it out, and so does this.
    const LinesOnPlan drawn = LinesOnPlanOf(layout, surroundings).value_or(LinesOnPlan{});
    std::vector<LegendLine> lines;
    const auto add = [&](bool has, std::string_view name, Rgb8 colour,
                         LegendMark mark = LegendMark::Area) {
        if (has) {
            lines.push_back({.mName = std::string(name), .mColour = colour, .mMark = mark});
        }
    };
    add(HasMainBuilding(layout, false), "Main building", kColoured.mMainBuilding);
    add(HasMainBuilding(layout, true), "Public building", kColoured.mAmenityBuilding);
    add(HasPart(layout, BuildingPart::SideWing) || HasPart(layout, BuildingPart::Bay),
        "Side wing or bay", kColoured.mSideWing);
    add(HasPart(layout, BuildingPart::RearBuilding), "Rear building", kColoured.mRearBuilding);
    add(HasPart(layout, BuildingPart::Garage) || HasPart(layout, BuildingPart::Shed),
        "Garage or shed", kColoured.mGarageOrShed);
    add(HasStreetLand(layout), "Street", kColoured.mStreetLand);
    add(HasLand(layout, kColoured.mCourtyard), "Courtyard", kColoured.mCourtyard);
    add(HasLand(layout, kColoured.mGreen), "Garden or green", kColoured.mGreen);
    add(HasLand(layout, kColoured.mPlayground), "Playground", kColoured.mPlayground);
    add(HasLand(layout, kColoured.mSquare), "Square", kColoured.mSquare);
    add(HasLand(layout, kColoured.mPark), "Park", kColoured.mPark);
    add(HasLand(layout, kColoured.mCemetery), "Cemetery or churchyard", kColoured.mCemetery);
    add(!layout.mWater.empty() || !drawn.mWater.empty(), "Water", kColoured.mWater);
    add(!drawn.mBank.empty(), "Bank", kLineColours.mBank);
    add(!drawn.mQuay.empty(), "Quay", kLineColours.mQuay);
    add(!drawn.mRailwayLand.empty(), "Land of the railway", kLineColours.mRailwayLand);
    add(!drawn.mEmbankment.empty(), "Embankment", kLineColours.mEmbankment);
    add(!drawn.mPlatforms.empty(), "Platform", PlatformColourOf(LookOfLines(layout)));
    add(!layout.mTrees.empty(), "Tree", kColoured.mTree);
    add(HasLand(layout, kColoured.mBlock), "Block", kColoured.mBlock);
    add(!layout.mDistricts.empty(), "District", kColoured.mDistrict);
    // The paper shows in the margin around every Layout, even an empty one. Around a Borough with
    // Surroundings it shows no fields.
    add(surroundings != nullptr, "Surroundings", kSurroundingsColours.mBuilding);
    add(surroundings == nullptr, "Fields", kColoured.mPaper);
    add(!layout.mLots.empty(), "Border of a Lot", kColoured.mLotBorder, LegendMark::Line);
    add(!layout.mWalls.empty(), "Wall", kColoured.mWall, LegendMark::Line);
    add(!layout.mFootpaths.empty(), "Footpath", kColoured.mFootpath, LegendMark::Line);
    add(!drawn.mTracks.empty(), "Track", kLineColours.mTrack, LegendMark::Line);
    return lines;
}

// What one Era shows: its colours, and which kinds of building stand in its Districts.
struct EraEntry {
    std::string_view mEra;
    EraColours mColours;
    bool mHasMainBuilding = false;
    bool mHasOtherBuilding = false;
};

std::vector<LegendLine> ByEraLegend(const Layout& layout, const Surroundings* surroundings) {
    // The Eras in the order in which the Districts first name them, in the colours that DrawLayout
    // gives their buildings.
    const std::vector<EraColours> colours = EraColoursOfDistricts(layout);
    std::vector<EraEntry> eras;
    std::vector<std::size_t> eraOfDistrict;
    eraOfDistrict.reserve(layout.mDistricts.size());
    for (std::size_t i = 0; i < layout.mDistricts.size(); ++i) {
        const std::string_view era = layout.mDistricts[i].mEra;
        const auto known = std::ranges::find(eras, era, &EraEntry::mEra);
        eraOfDistrict.push_back(static_cast<std::size_t>(known - eras.begin()));
        if (known == eras.end()) {
            eras.push_back({.mEra = era, .mColours = colours[i]});
        }
    }

    for (const Footprint& footprint : layout.mFootprints) {
        CITY_GRAMMAR_ASSERT(footprint.mLot < layout.mLots.size(), "A Footprint names its Lot");
        const std::uint32_t block = layout.mLots[footprint.mLot].mBlock;
        CITY_GRAMMAR_ASSERT(block < layout.mBlocks.size(), "A Lot names its Block");
        const std::uint32_t district = layout.mBlocks[block].mDistrict;
        CITY_GRAMMAR_ASSERT(district < eraOfDistrict.size(), "A Block names its District");
        EraEntry& era = eras[eraOfDistrict[district]];
        if (footprint.mPart == BuildingPart::MainBuilding) {
            era.mHasMainBuilding = true;
        } else {
            era.mHasOtherBuilding = true;
        }
    }

    std::vector<LegendLine> lines;
    for (const EraEntry& era : eras) {
        if (era.mHasMainBuilding) {
            lines.push_back({.mName = std::string(era.mEra) + ": main building",
                             .mColour = era.mColours.mMainBuilding});
        }
        if (era.mHasOtherBuilding) {
            lines.push_back({.mName = std::string(era.mEra) + ": other building",
                             .mColour = era.mColours.mBuilding});
        }
    }
    if (HasStreetLand(layout)) {
        lines.push_back({.mName = "Street", .mColour = kByEraStreetLand});
    }
    if (surroundings != nullptr) {
        lines.push_back({.mName = "Surroundings", .mColour = kSurroundingsColours.mBuilding});
    }
    return lines;
}

} // namespace

std::vector<LegendLine> LegendOf(const Layout& layout, PlanStyle style,
                                 const Surroundings* surroundings) {
    switch (style) {
    case PlanStyle::Coloured:
        return ColouredLegend(layout, surroundings);
    case PlanStyle::BlackPlan:
        if (layout.mFootprints.empty()) {
            return {};
        }
        return {{.mName = "Building", .mColour = kBlackPlanBuilding}};
    case PlanStyle::ByEra:
        return ByEraLegend(layout, surroundings);
    }
    return {};
}

} // namespace CityGrammar::Detail
