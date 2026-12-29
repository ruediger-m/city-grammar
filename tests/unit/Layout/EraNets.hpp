#pragma once

#include "Blocks/Blocks.hpp"
#include "Geometry/Grid.hpp"
#include "Layout/Layout.hpp"
#include "Layout/LotsFacts.hpp"
#include "Lots/Lots.hpp"
#include "Placement/DistrictPlacement.hpp"
#include "Placement/Placement.hpp"
#include "Rules/RuleFile.hpp"
#include "unit/Blocks/BentNet.hpp"

#include <CityGrammar/Executor.hpp>
#include <CityGrammar/Result.hpp>
#include <CityGrammar/RuleFiles.hpp>

#include <algorithm>
#include <array>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>

// The bent nets of BentNet with the Lots and buildings of one District Kind of each of the three
// Eras, as the shipped Rule Files cut and place them, for the tests of what is at a point and the
// program that times them. Without gtest, so that a program can use it too.
namespace EraNets {

/// A District Kind of an Era.
struct EraKind {
    /// The Era, as its Rule File spells it.
    std::string_view mEra;
    /// The District Kind.
    std::string_view mKind;
};

/// One District Kind of each Era, in the order of the shipped Rule Files: planned_town takes most
/// of its rules over from grown_town with `based_on`.
inline constexpr std::array<EraKind, 3> kEraKinds = {{
    {.mEra = "Pre-industrial", .mKind = "planned_town"},
    {.mEra = "Gründerzeit", .mKind = "tenements"},
    {.mEra = "Contemporary", .mKind = "apartments"},
}};

/// The seed the Lots are cut and the buildings placed with.
inline constexpr std::uint64_t kSeed = 11;

/// The text of the shipped Rule File of `era`, or empty when there is none.
inline std::string ShippedText(std::string_view era) {
    const auto found = std::ranges::find(CityGrammar::BuiltInRuleFiles(), era,
                                         &CityGrammar::BuiltInRuleFile::mEra);
    return found == CityGrammar::BuiltInRuleFiles().end() ? std::string{}
                                                          : std::string(found->mText);
}

/// `text` read as a Rule File, or std::nullopt when it has a mistake.
inline std::optional<CityGrammar::Detail::RuleFile> Read(std::string_view text) {
    CityGrammar::Result<CityGrammar::Detail::RuleFile> read =
        CityGrammar::Detail::ReadRuleFile(text);
    return read.has_value() ? std::optional(std::move(read.value())) : std::nullopt;
}

/// Bent net `net` as a District of `eraKind`, with its Blocks, the Lots that `file` cuts and the
/// buildings it places, in a big city. std::nullopt when cutting or placing fails.
inline std::optional<CityGrammar::Detail::Layout> Make(const EraKind& eraKind,
                                                       const CityGrammar::Detail::RuleFile& file,
                                                       std::uint64_t net,
                                                       CityGrammar::Executor* executor) {
    CityGrammar::Detail::Layout layout = BentNet::Make(net);
    layout.mPhases[0].mEra = std::string(eraKind.mEra);
    layout.mDistricts[0].mEra = std::string(eraKind.mEra);
    layout.mDistricts[0].mDistrictKind = std::string(eraKind.mKind);
    layout.mCentre = {.mEast = CityGrammar::Detail::MetresToGu(180.0),
                      .mNorth = CityGrammar::Detail::MetresToGu(180.0)};
    CityGrammar::Detail::AddBlocks(layout, 0);
    const CityGrammar::Detail::PhaseFacts facts{
        .mRank = "big_city", .mRegion = "north", .mMainBuildings = 2000.0};
    if (!CityGrammar::Detail::AddLots(layout, 0, file, kSeed, facts, executor).has_value()) {
        return std::nullopt;
    }
    const CityGrammar::Detail::PlacementSettings settings{
        .mSeed = kSeed, .mPhase = 0, .mPhaseFacts = facts, .mCentre = layout.mCentre};
    if (!CityGrammar::Detail::PlaceDistrict(layout, 0, std::span(&file, 1), settings, executor)
             .has_value()) {
        return std::nullopt;
    }
    return layout;
}

} // namespace EraNets
