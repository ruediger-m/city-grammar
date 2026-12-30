#pragma once

#include "Blocks/Blocks.hpp"
#include "Layout/Layout.hpp"
#include "Layout/LotsFacts.hpp"
#include "Lots/Lots.hpp"
#include "Objects/BuildingObjects.hpp"
#include "Placement/DistrictPlacement.hpp"
#include "Placement/Placement.hpp"
#include "Rules/RuleFile.hpp"
#include "unit/Blocks/BentNet.hpp"
#include "unit/SpaceVectors.hpp"

#include <CityGrammar/Executor.hpp>
#include <CityGrammar/Result.hpp>
#include <CityGrammar/RuleFiles.hpp>

#include <array>
#include <cmath>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>

// Whole Districts of the Rule Files that ship, from the street net to their buildings: a bent net
// of BentNet, cut into Lots by AddLots and placed by PlaceDistrict, which the tests of the 3D
// buildings and the GLB tool of a District share. Nothing here needs gtest.
namespace WholeDistricts {

using CityGrammar::Detail::Layout;
using CityGrammar::Detail::RuleFile;

/// The Settlement's seed.
inline constexpr std::uint64_t kSeed = 11;
/// The Main Buildings the one Phase asks for, and its Rank.
inline constexpr std::uint32_t kMainBuildings = 400;
inline constexpr std::string_view kRank = "small_town";

/// A District Kind of a Rule File that ships, and its Era.
struct KindOfEra {
    std::string_view mKind;
    std::string_view mEra;
};

/// The District Kinds whose Districts are shown, each with the Era of its file. `village_edge`
/// has no Lots yet, and is left out.
inline constexpr std::array<KindOfEra, 7> kKinds = {
    KindOfEra{.mKind = "village", .mEra = "Pre-industrial"},
    KindOfEra{.mKind = "grown_town", .mEra = "Pre-industrial"},
    KindOfEra{.mKind = "tenements", .mEra = "Gründerzeit"},
    KindOfEra{.mKind = "rows", .mEra = "Gründerzeit"},
    KindOfEra{.mKind = "villas", .mEra = "Gründerzeit"},
    KindOfEra{.mKind = "apartments", .mEra = "Contemporary"},
    KindOfEra{.mKind = "inner_city", .mEra = "Contemporary"},
};

/// The Era of the District Kind `kind` of kKinds, or none.
inline std::optional<std::string_view> EraOf(std::string_view kind) {
    for (const KindOfEra& one : kKinds) {
        if (one.mKind == kind) {
            return one.mEra;
        }
    }
    return std::nullopt;
}

/// The Rule File that ships for the Era `era`, read, or none when there is none or it has a
/// mistake.
inline std::optional<RuleFile> ShippedFile(std::string_view era) {
    for (const CityGrammar::BuiltInRuleFile& file : CityGrammar::BuiltInRuleFiles()) {
        if (file.mEra == era) {
            CityGrammar::Result<RuleFile> read = CityGrammar::Detail::ReadRuleFile(file.mText);
            if (read.has_value()) {
                return std::move(read).value();
            }
        }
    }
    return std::nullopt;
}

/// The facts of the one Phase.
inline CityGrammar::Detail::PhaseFacts Facts() {
    return {.mRank = std::string(kRank),
            .mRegion = "north",
            .mMainBuildings = static_cast<double>(kMainBuildings),
            .mSettlementMainBuildings = static_cast<double>(kMainBuildings)};
}

/// The Centre, in the middle of the net.
inline CityGrammar::Detail::GridPoint Centre() {
    return {.mEast = CityGrammar::Detail::MetresToGu(180.0),
            .mNorth = CityGrammar::Detail::MetresToGu(180.0)};
}

/// Gives `layout` the Era of `file` in its first Phase and in every District, kRank and
/// kMainBuildings in that Phase, and the Centre.
inline void SetEra(Layout& layout, const RuleFile& file) {
    layout.mPhases[0].mEra = file.mEra;
    layout.mPhases[0].mRank = std::string(kRank);
    layout.mPhases[0].mMainBuildingsAsked = kMainBuildings;
    for (CityGrammar::Detail::District& district : layout.mDistricts) {
        district.mEra = file.mEra;
    }
    layout.mCentre = Centre();
}

/// The Layout before Lots are cut: bent net `net` as one District of `kind` in the Era of `file`,
/// with its Blocks, and its one Phase with kRank and kMainBuildings.
inline Layout Net(std::string_view kind, std::uint64_t net, const RuleFile& file) {
    Layout layout = BentNet::Make(net);
    SetEra(layout, file);
    layout.mDistricts[0].mDistrictKind = std::string(kind);
    CityGrammar::Detail::AddBlocks(layout, 0);
    return layout;
}

/// What PlaceDistrict needs beside the Layout and the file.
inline CityGrammar::Detail::PlacementSettings Settings() {
    return {.mSeed = kSeed, .mPhase = 0, .mPhaseFacts = Facts(), .mCentre = Centre()};
}

/// Places District 0 of `layout` with `file`, after AddLots when `cut`. Returns the first
/// mistake.
inline CityGrammar::Result<void> CutAndPlace(Layout& layout, const RuleFile& file, bool cut,
                                             CityGrammar::Executor* executor) {
    if (cut) {
        CityGrammar::Result<void> lots =
            CityGrammar::Detail::AddLots(layout, 0, file, kSeed, Facts(), executor);
        if (!lots.has_value()) {
            return lots;
        }
    }
    return CityGrammar::Detail::PlaceDistrict(layout, 0, std::span(&file, 1), Settings(), executor);
}

/// Bent net `net` as a District of `kind` with the Rule File `file`, with its Blocks, Lots and
/// buildings; none after a mistake.
inline std::optional<Layout> Built(std::string_view kind, std::uint64_t net, const RuleFile& file,
                                   CityGrammar::Executor* executor) {
    Layout layout = Net(kind, net, file);
    if (!CutAndPlace(layout, file, true, executor).has_value()) {
        return std::nullopt;
    }
    return layout;
}

using SpaceVectors::Space;

/// A position of `object`'s mesh, or with `direction` a direction such as a normal, turned back
/// from the object's front and, unless it is a direction, moved to its zero point: in metres from
/// the grid's origin.
inline Space InPlace(const CityGrammar::Detail::BuildingObject& object,
                     const std::array<float, 3>& position, bool direction = false) {
    const auto east = static_cast<double>(object.mFacing.mEast);
    const auto north = static_cast<double>(object.mFacing.mNorth);
    const double length = std::sqrt((east * east) + (north * north));
    const double cos = -north / length;
    const double sin = east / length;
    const auto x = static_cast<double>(position[0]);
    const auto z = static_cast<double>(position[2]);
    const double zeroEast = direction ? 0.0 : CityGrammar::Detail::GuToMetres(object.mZero.mEast);
    const double zeroSouth =
        direction ? 0.0 : -CityGrammar::Detail::GuToMetres(object.mZero.mNorth);
    return {zeroEast + (x * cos) + (z * sin), static_cast<double>(position[1]),
            zeroSouth - (x * sin) + (z * cos)};
}

} // namespace WholeDistricts
