#pragma once

#include "Blocks/Blocks.hpp"
#include "Layout/Layout.hpp"
#include "Layout/LotsFacts.hpp"
#include "Lots/Lots.hpp"
#include "Placement/DistrictPlacement.hpp"
#include "Placement/Placement.hpp"
#include "Rules/RuleFile.hpp"
#include "Settlement/SettlementAccess.hpp"
#include "unit/Blocks/BentNet.hpp"

#include <CityGrammar/Executor.hpp>
#include <CityGrammar/Result.hpp>
#include <CityGrammar/RuleFiles.hpp>
#include <CityGrammar/Settlement.hpp>
#include <CityGrammar/SettlementSettings.hpp>

#include <algorithm>
#include <array>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

// The finished Layouts whose ground the tests and the GLB tool of the ground look at: the four
// Settlements of one Pre-industrial Phase that MakeSettlement makes, and bent nets of BentNet as a
// District of a District Kind of the other two Eras, cut into Lots and placed. Nothing here needs
// gtest.
namespace GroundLayouts {

using CityGrammar::Detail::Layout;
using CityGrammar::Detail::RuleFile;

/// One of the four Settlements: its name, the Main Buildings it asks for, and its District Kind,
/// or none for the one that `belongs` picks.
struct SettlementCase {
    std::string_view mName;
    std::int64_t mMainBuildings = 0;
    std::optional<std::string_view> mDistrictKind;
};

/// The four Settlements: a village of 150, with lanes, one of 20 round a green, and a grown and a
/// planned old town centre of 130.
inline constexpr std::array<SettlementCase, 4> kSettlements = {
    SettlementCase{.mName = "village", .mMainBuildings = 150, .mDistrictKind = std::nullopt},
    SettlementCase{
        .mName = "green_village", .mMainBuildings = 20, .mDistrictKind = "green_village"},
    SettlementCase{.mName = "grown_town", .mMainBuildings = 130, .mDistrictKind = "grown_town"},
    SettlementCase{.mName = "planned_town", .mMainBuildings = 130, .mDistrictKind = "planned_town"},
};

/// The Settlement called `name` of kSettlements, or none.
inline std::optional<SettlementCase> FindSettlement(std::string_view name) {
    const auto found = std::ranges::find(kSettlements, name, &SettlementCase::mName);
    if (found == kSettlements.end()) {
        return std::nullopt;
    }
    return *found;
}

/// The texts of the Rule Files that ship.
inline std::vector<std::string_view> ShippedTexts() {
    std::vector<std::string_view> texts;
    for (const CityGrammar::BuiltInRuleFile& file : CityGrammar::BuiltInRuleFiles()) {
        texts.push_back(file.mText);
    }
    return texts;
}

/// The Settlement `settlement` with the seed `seed`, made by MakeSettlement with the Rule Files
/// that ship, or its mistake.
inline CityGrammar::Result<CityGrammar::Settlement>
MakeOne(const SettlementCase& settlement, std::uint64_t seed, CityGrammar::Executor* executor) {
    std::optional<std::string> kind;
    if (settlement.mDistrictKind.has_value()) {
        kind = std::string(*settlement.mDistrictKind);
    }
    const CityGrammar::SettlementSettings settings{
        .mSeed = seed,
        .mBorough = false,
        .mRegion = CityGrammar::Region::CentreAndSouth,
        .mPhases = {CityGrammar::PhaseSettings{.mEra = "Pre-industrial",
                                               .mMainBuildings = settlement.mMainBuildings,
                                               .mDistrictKind = std::move(kind)}}};
    const std::vector<std::string_view> texts = ShippedTexts();
    return CityGrammar::MakeSettlement(settings, texts, executor, nullptr);
}

/// The District Kinds whose nets the tests check.
inline constexpr std::array<std::string_view, 2> kNetKinds = {"tenements", "apartments"};

/// The nets the tests check, by their seeds of BentNet.
inline constexpr std::uint64_t kFirstNet = 1;
inline constexpr std::uint64_t kLastNet = 5;

/// The seed of a net's Settlement.
inline constexpr std::uint64_t kNetSeed = 11;
/// The Main Buildings the one Phase of a net asks for, and its Rank.
inline constexpr std::uint32_t kNetMainBuildings = 400;
inline constexpr std::string_view kNetRank = "small_town";

/// The Rule File that ships with a District Kind called `kind`, of an Era other than the
/// Pre-industrial one, read; none when there is none or it has a mistake.
inline std::optional<RuleFile> FileOfKind(std::string_view kind) {
    for (const CityGrammar::BuiltInRuleFile& file : CityGrammar::BuiltInRuleFiles()) {
        if (file.mEra == "Pre-industrial") {
            continue;
        }
        CityGrammar::Result<RuleFile> read = CityGrammar::Detail::ReadRuleFile(file.mText);
        if (read.has_value() &&
            std::ranges::any_of(read->mDistrictKinds, [&](const auto& districtKind) {
                return districtKind.mName == kind;
            })) {
            return std::move(read).value();
        }
    }
    return std::nullopt;
}

/// Bent net `net` as a District of `kind` with the Rule File `file`, its Centre in the middle,
/// with its Blocks, Lots and buildings; or the first mistake.
inline CityGrammar::Result<Layout> MakeNet(std::string_view kind, std::uint64_t net,
                                           const RuleFile& file, CityGrammar::Executor* executor) {
    Layout layout = BentNet::Make(net);
    const CityGrammar::Detail::GridPoint centre{.mEast = CityGrammar::Detail::MetresToGu(180.0),
                                                .mNorth = CityGrammar::Detail::MetresToGu(180.0)};
    layout.mPhases[0].mEra = file.mEra;
    layout.mPhases[0].mRank = std::string(kNetRank);
    layout.mPhases[0].mMainBuildingsAsked = kNetMainBuildings;
    layout.mDistricts[0].mEra = file.mEra;
    layout.mDistricts[0].mDistrictKind = std::string(kind);
    layout.mCentre = centre;
    CityGrammar::Detail::AddBlocks(layout, 0);
    const CityGrammar::Detail::PhaseFacts facts{
        .mRank = std::string(kNetRank),
        .mRegion = "north",
        .mMainBuildings = static_cast<double>(kNetMainBuildings),
        .mSettlementMainBuildings = static_cast<double>(kNetMainBuildings)};
    if (CityGrammar::Result<void> lots =
            CityGrammar::Detail::AddLots(layout, 0, file, kNetSeed, facts, executor);
        !lots.has_value()) {
        return CityGrammar::Unexpected(lots.error());
    }
    const CityGrammar::Detail::PlacementSettings settings{
        .mSeed = kNetSeed, .mPhase = 0, .mPhaseFacts = facts, .mCentre = centre};
    if (CityGrammar::Result<void> placed =
            CityGrammar::Detail::PlaceDistrict(layout, 0, std::span(&file, 1), settings, executor);
        !placed.has_value()) {
        return CityGrammar::Unexpected(placed.error());
    }
    return layout;
}

} // namespace GroundLayouts
