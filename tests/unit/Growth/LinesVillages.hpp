#pragma once

#include "Geometry/Clipper.hpp"
#include "Geometry/Grid.hpp"
#include "Geometry/Polygon.hpp"
#include "Growth/Directions.hpp"
#include "Growth/Growth.hpp"
#include "Growth/Phases.hpp"
#include "Growth/RiverAndRailway.hpp"
#include "Layout/Layout.hpp"
#include "Rules/RuleFile.hpp"
#include "Settlement/SettlementAccess.hpp"
#include "unit/Objects/WholeDistricts.hpp"

#include <CityGrammar/Result.hpp>
#include <CityGrammar/RuleFiles.hpp>
#include <CityGrammar/Settlement.hpp>
#include <CityGrammar/SettlementSettings.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

// Villages and towns that take over a river and a railway, for the tests of the lines and the tool
// that draws them in 3D. Nothing here needs gtest: what can fail returns nothing then.

namespace LinesVillages {

using CityGrammar::Detail::CompassSide;
using CityGrammar::Detail::GridPoint;
using CityGrammar::Detail::Layout;
using CityGrammar::Detail::Ring;
using CityGrammar::Detail::Rings;

/// The land around the Centre of a first Phase that the lines keep out of, besides its Amenities:
/// a square of this half side, in metres.
inline constexpr double kCentreHalfSideM = 30.0;

/// The village of 150 that the pictures show, by its seed, and the side of its river: two of its
/// Main Streets cross the river, and one the railway.
inline constexpr std::uint64_t kPictureSeed = 14;
inline constexpr CompassSide kPictureSide = CompassSide::East;

/// A square of `halfSideM` around `centre`, counter-clockwise.
inline Ring SquareAround(const GridPoint& centre, double halfSideM) {
    const std::int64_t half = CityGrammar::Detail::MetresToGu(halfSideM);
    return {{.mEast = centre.mEast - half, .mNorth = centre.mNorth - half},
            {.mEast = centre.mEast + half, .mNorth = centre.mNorth - half},
            {.mEast = centre.mEast + half, .mNorth = centre.mNorth + half},
            {.mEast = centre.mEast - half, .mNorth = centre.mNorth + half}};
}

/// The outline, the Main Streets that leave and the land to keep out of of a first Phase.
struct FirstPhase {
    Layout mLayout = {};
    Rings mOutline = {};
    std::vector<CityGrammar::Detail::Direction> mMainStreets = {};
    Rings mKeepOut = {};
};

/// What LinesInput takes from `layout`: the outline of its first District; the direction of the
/// last segment of each Main Street that ends outside it; and its Amenities and a square around
/// its Centre as the land to keep out of.
inline std::optional<FirstPhase> FirstPhaseOf(Layout layout) {
    FirstPhase phase;
    phase.mOutline = layout.mDistricts.front().mOutline;
    for (const CityGrammar::Detail::Street& street : layout.mStreets) {
        const CityGrammar::Detail::Path& line = street.mCentreLine;
        if (!street.mIsMainStreet ||
            CityGrammar::Detail::Locate(phase.mOutline.front(), line.back()) !=
                CityGrammar::Detail::RingSide::Outside) {
            continue;
        }
        const GridPoint& from = line[line.size() - 2];
        phase.mMainStreets.push_back(
            CityGrammar::Detail::Normalised(static_cast<double>(line.back().mEast - from.mEast),
                                            static_cast<double>(line.back().mNorth - from.mNorth)));
    }
    std::vector<Ring> keepOut{SquareAround(layout.mCentre, kCentreHalfSideM)};
    for (const CityGrammar::Detail::Block& block : layout.mBlocks) {
        if (block.mAmenity.has_value()) {
            keepOut.insert(keepOut.end(), block.mArea.begin(), block.mArea.end());
        }
    }
    std::optional<Rings> joined =
        CityGrammar::Detail::Boolean(CityGrammar::Detail::BooleanOperation::Union, keepOut, {});
    if (!joined.has_value()) {
        return std::nullopt;
    }
    phase.mKeepOut = std::move(*joined);
    phase.mLayout = std::move(layout);
    return phase;
}

/// A first Phase of the District Kind `kind` of the Pre-industrial Era, grown by GrowFirstPhase.
inline std::optional<FirstPhase> Grow(std::string_view kind, std::int64_t mainBuildings,
                                      CityGrammar::Rank rank, std::uint64_t seed) {
    static const CityGrammar::Detail::RuleFile file =
        WholeDistricts::ShippedFile("Pre-industrial").value_or(CityGrammar::Detail::RuleFile{});
    const auto found =
        std::ranges::find(file.mDistrictKinds, kind, &CityGrammar::Detail::DistrictKind::mName);
    if (found == file.mDistrictKinds.end()) {
        return std::nullopt;
    }
    const CityGrammar::Detail::ResolvedPhase phase{
        .mEra = file.mEra,
        .mRuleFile = 0,
        .mDistrictKind = static_cast<std::size_t>(found - file.mDistrictKinds.begin()),
        .mRank = rank,
        .mMainBuildings = mainBuildings,
        .mSettlementMainBuildings = mainBuildings};
    Layout layout;
    if (!CityGrammar::Detail::GrowFirstPhase(layout, phase, file, seed).has_value()) {
        return std::nullopt;
    }
    return FirstPhaseOf(std::move(layout));
}

/// The texts of the built-in Rule Files.
inline std::vector<std::string_view> BuiltInTexts() {
    std::vector<std::string_view> texts;
    for (const CityGrammar::BuiltInRuleFile& file : CityGrammar::BuiltInRuleFiles()) {
        texts.push_back(file.mText);
    }
    return texts;
}

/// The Layout of a finished village of `mainBuildings` and `seed`.
inline std::optional<Layout> MadeVillage(std::int64_t mainBuildings, std::uint64_t seed) {
    const CityGrammar::SettlementSettings settings{
        .mSeed = seed,
        .mPhases = {CityGrammar::PhaseSettings{.mEra = "Pre-industrial",
                                               .mMainBuildings = mainBuildings,
                                               .mDistrictKind = "village"}}};
    const std::vector<std::string_view> texts = BuiltInTexts();
    const CityGrammar::Result<CityGrammar::Settlement> made =
        CityGrammar::MakeSettlement(settings, texts, nullptr, nullptr);
    if (!made.has_value()) {
        return std::nullopt;
    }
    return CityGrammar::Detail::LayoutOf(*made);
}

/// The input for a river on `side` of `widthM` and a railway, beside the first Phase `phase`, which
/// they keep out of.
inline CityGrammar::Detail::LinesInput BesideVillage(const FirstPhase& phase, std::uint64_t seed,
                                                     CompassSide side, double widthM) {
    return {.mSeed = seed,
            .mCentre = phase.mLayout.mCentre,
            .mRiver = CityGrammar::Detail::RiverWish{.mSide = side, .mWidthM = widthM},
            .mRailway = CityGrammar::Detail::RailwayWish{},
            .mFirstPhase = phase.mOutline,
            .mMainStreets = phase.mMainStreets,
            .mKeepOut = phase.mOutline};
}

/// The Layout of `phase` with the river and the railway of BesideVillage taken over, its last Phase
/// of `rank`, which says how they look.
inline std::optional<Layout> WithLines(const FirstPhase& phase, std::uint64_t seed,
                                       CompassSide side, double widthM, std::string_view rank) {
    Layout layout = phase.mLayout;
    layout.mPhases.back().mRank = std::string(rank);
    const CityGrammar::Result<CityGrammar::Detail::RiverAndRailway> lines =
        CityGrammar::Detail::LayRiverAndRailway(BesideVillage(phase, seed, side, widthM));
    if (!lines.has_value() || !CityGrammar::Detail::TakeOverLines(layout, *lines)) {
        return std::nullopt;
    }
    return layout;
}

/// The village of 150 of the pictures with its river and railway taken over, its last Phase of
/// `rank`.
inline std::optional<Layout> VillageWithLines(std::string_view rank) {
    std::optional<Layout> made = MadeVillage(150, kPictureSeed);
    if (!made.has_value()) {
        return std::nullopt;
    }
    const std::optional<FirstPhase> phase = FirstPhaseOf(std::move(*made));
    if (!phase.has_value()) {
        return std::nullopt;
    }
    return WithLines(*phase, kPictureSeed, kPictureSide, CityGrammar::Detail::kWaterWidthM, rank);
}

} // namespace LinesVillages
