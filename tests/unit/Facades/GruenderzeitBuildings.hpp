#pragma once

#include "Facades/Church.hpp"
#include "Roofs/RoofProfiles.hpp"
#include "Rules/RuleFile.hpp"
#include "unit/Facades/EraBuildings.hpp"
#include "unit/Facades/ExampleChurches.hpp"

#include <CityGrammar/Result.hpp>

#include <array>
#include <cstddef>
#include <cstdint>
#include <format>
#include <string>
#include <string_view>
#include <tuple>
#include <vector>

// The buildings of the Gründerzeit as the Rule File that ships says they look, with the heights,
// storeys and roofs of its `placement`, which the tests of that look check and the GLB tool writes
// side by side.
namespace GruenderzeitBuildings {

using CityGrammar::Result;
using CityGrammar::Detail::EdgeSide;
using CityGrammar::Detail::RoofKind;
using CityGrammar::Detail::RuleFile;
using CityGrammar::Detail::TowerTop;
using EraBuildings::Asked;
using EraBuildings::Behind;
using EraBuildings::Shown;

/// The rows of buildings to show, which name their pictures.
inline constexpr std::string_view kTenements = "tenements";
inline constexpr std::string_view kRows = "rows";
inline constexpr std::string_view kVillas = "villas";
/// The school, the town hall, the court, the market hall and the church.
inline constexpr std::string_view kPublic = "public";

/// The edges of a rectangle of SkeletonOutlines: south, at the street, east, north and west.
using Sides = std::vector<EdgeSide>;
inline constexpr EdgeSide kStreet = EdgeSide::Street;
inline constexpr EdgeSide kShared = EdgeSide::SharedWall;
inline constexpr EdgeSide kFree = EdgeSide::Other;

/// The Rule File of the Gründerzeit that ships, read, or its mistake.
inline Result<RuleFile> ReadShipped() {
    return EraBuildings::ReadShipped("Gründerzeit");
}

/// The Rank whose `floors` give a tenement of `storeys` half the time: 2 and 3 in a small town, 4
/// in a middle-sized town and 5 in a big city.
inline std::string TenementRank(std::int32_t storeys) {
    return storeys <= 3 ? "small_town" : (storeys == 4 ? "middle_sized_town" : "big_city");
}

/// The Rank whose `floors` give rows and villas `storeys`: 2 in a small town, and 3 in a big city,
/// to every row house and half the villas.
inline std::string RowAndVillaRank(std::int32_t storeys) {
    return storeys == 2 ? "small_town" : "big_city";
}

/// The building of `asked`, numbered `index`, as EraBuildings::Make makes it on a Lot of its own
/// for each attempt, so that the storeys of a Lot are rolled again.
inline Shown MakeOnLot(const RuleFile& file, const Asked& asked, std::size_t index) {
    return EraBuildings::Make(file, asked, index, EraBuildings::CaseLotPlace);
}

/// The buildings of the GLB tool, with the sizes that Placement gives them:
///
/// - 12 tenements of 18 x 12.5 m, one with each of two to five storeys and each of the three
///   roofs, in one row between neighbours but for the two at its corners, three of them with a side
///   wing of 5.5 x 19 m and a rear building of 18 x 10.5 m behind them;
/// - 12 houses of `rows` of 8 x 12.5 m, six with two storeys and six with three, each six in a row
///   between neighbours, half of them with a mansard but not at the ends, three with a side wing
///   of 3.8 m by 9, 11 or 14 m, one storey lower;
/// - 6 villas, free on all sides, half with a hipped roof and half with a mansard;
/// - a school of 60 x 18 m, a town hall of 40 x 30 m, a court of 40 x 35 m with its two wings and
///   its rear building, a market hall of 52 x 34 m and a church of 50 x 26 m.
inline std::vector<Shown> All(const RuleFile& file) {
    std::vector<Asked> asked;

    // Tenements: the storeys go up along the row, and the roofs take turns.
    constexpr std::array kRoofs{RoofKind::Mansard, RoofKind::SteepToStreet, RoofKind::Gabled};
    constexpr std::size_t kTenementCount = 12;
    for (std::size_t i = 0; i < kTenementCount; ++i) {
        const auto storeys = static_cast<std::int32_t>(2 + (i / 3));
        const RoofKind roof = kRoofs.at(i % 3);
        const bool first = i == 0;
        const bool last = i + 1 == kTenementCount;
        const bool withCourtyardBuildings = i == 2 || i == 5 || i == 9;
        const Sides sides = first  ? Sides{kStreet, kShared, kFree, kStreet}
                            : last ? Sides{kStreet, kStreet, kFree, kShared}
                                   : Sides{kStreet, kShared, kFree, kShared};
        const std::string name = std::string("tenement ") + std::to_string(i + 1) + ", " +
                                 std::to_string(storeys) + " storeys, " +
                                 std::string(CityGrammar::Detail::RoofName(roof)) +
                                 (first || last ? ", at a corner" : "");
        asked.push_back({.mName = name,
                         .mGroup = kTenements,
                         .mKind = "tenements",
                         .mWidthM = 18.0,
                         .mDepthM = 12.5,
                         .mSides = sides,
                         .mStoreys = storeys,
                         .mRoof = roof,
                         .mRank = TenementRank(storeys),
                         .mCorner = first || last,
                         .mGapAfterM = last ? 5.0 : 0.0});
        if (withCourtyardBuildings) {
            asked.push_back({.mName = name + ", side wing",
                             .mGroup = kTenements,
                             .mKind = "tenements",
                             .mPart = "side_wing",
                             .mWidthM = 5.5,
                             .mDepthM = 19.0,
                             .mSides = {kShared, kFree, kShared, kShared},
                             .mStoreys = storeys,
                             .mRank = TenementRank(storeys),
                             .mBehind = Behind{.mEastM = 0.0, .mNorthM = 12.5}});
            asked.push_back({.mName = name + ", rear building",
                             .mGroup = kTenements,
                             .mKind = "tenements",
                             .mPart = "rear_building",
                             .mWidthM = 18.0,
                             .mDepthM = 10.5,
                             .mSides = {kFree, kShared, kFree, kShared},
                             .mStoreys = storeys,
                             .mRank = TenementRank(storeys),
                             .mBehind = Behind{.mEastM = 0.0, .mNorthM = 31.5}});
        }
    }

    // Rows: six of two storeys in a row, then six of three. A Main Building stands 3 m behind the
    // street, its side wing behind it on the west.
    for (const std::int32_t storeys : {2, 3}) {
        const std::string rank = RowAndVillaRank(storeys);
        for (std::size_t i = 0; i < 6; ++i) {
            const bool first = i == 0;
            const bool last = i == 5;
            const Sides sides = first  ? Sides{kStreet, kShared, kFree, kFree}
                                : last ? Sides{kStreet, kFree, kFree, kShared}
                                       : Sides{kStreet, kShared, kFree, kShared};
            // The ends of a row are free on one side. A mansard there gets a hipped end, which
            // leaves no room for a chimney near the middle of its other sides, so they are gabled.
            const RoofKind roof = i == 1 || i == 2 || i == 4 ? RoofKind::Mansard : RoofKind::Gabled;
            const std::string name = std::string("row house ") + std::to_string(i + 1) + ", " +
                                     std::to_string(storeys) + " storeys, " +
                                     std::string(CityGrammar::Detail::RoofName(roof));
            asked.push_back({.mName = name,
                             .mGroup = kRows,
                             .mKind = "rows",
                             .mWidthM = 8.0,
                             .mDepthM = 12.5,
                             .mSides = sides,
                             .mStoreys = storeys,
                             .mRoof = roof,
                             .mRank = rank,
                             .mGapAfterM = last ? 6.0 : 0.0});
            const double wingM =
                storeys == 2 ? (i == 1 ? 9.0 : (i == 4 ? 14.0 : 0.0)) : (i == 2 ? 11.0 : 0.0);
            if (wingM > 0.0) {
                asked.push_back({.mName = name + ", side wing",
                                 .mGroup = kRows,
                                 .mKind = "rows",
                                 .mPart = "side_wing",
                                 .mWidthM = 3.8,
                                 .mDepthM = wingM,
                                 .mSides = {kShared, kFree, kFree, kShared},
                                 .mStoreys = storeys - 1,
                                 .mRank = rank,
                                 .mBehind = Behind{.mEastM = 0.0, .mNorthM = 12.5}});
            }
        }
    }

    // Villas, of the widths and depths of their choices, two storeys in a town and three in a big
    // city.
    for (const auto& [widthM, depthM, roof, storeys] :
         {std::tuple{12.0, 11.0, RoofKind::Hipped, 2}, std::tuple{13.5, 12.5, RoofKind::Mansard, 2},
          std::tuple{15.0, 14.0, RoofKind::Hipped, 3}, std::tuple{17.0, 12.5, RoofKind::Mansard, 3},
          std::tuple{13.5, 16.0, RoofKind::Hipped, 2},
          std::tuple{15.0, 11.0, RoofKind::Mansard, 2}}) {
        asked.push_back({.mName = std::format("villa {} x {} m, {} storeys, {}", widthM, depthM,
                                              storeys, CityGrammar::Detail::RoofName(roof)),
                         .mGroup = kVillas,
                         .mKind = "villas",
                         .mWidthM = widthM,
                         .mDepthM = depthM,
                         .mSides = Sides{kStreet, kFree, kFree, kFree},
                         .mStoreys = storeys,
                         .mRoof = roof,
                         .mRank = RowAndVillaRank(storeys),
                         .mGapAfterM = 8.0});
    }

    // The public buildings, of a big city.
    const Sides street{kStreet, kFree, kFree, kFree};
    for (const auto& [name, amenity, widthM, depthM] :
         {std::tuple{"school", "school", 60.0, 18.0},
          std::tuple{"town hall", "town_hall", 40.0, 30.0}}) {
        asked.push_back({.mName = name,
                         .mGroup = kPublic,
                         .mKind = "tenements",
                         .mAmenity = amenity,
                         .mWidthM = widthM,
                         .mDepthM = depthM,
                         .mSides = street,
                         .mRank = "big_city",
                         .mGapAfterM = 10.0});
    }
    asked.push_back({.mName = "court",
                     .mGroup = kPublic,
                     .mKind = "tenements",
                     .mAmenity = "court",
                     .mWidthM = 40.0,
                     .mDepthM = 14.0,
                     .mSides = street,
                     .mRank = "big_city",
                     .mGapAfterM = 10.0});
    for (const auto& [name, eastM] :
         {std::tuple{"court, west wing", 0.0}, std::tuple{"court, east wing", 26.0}}) {
        asked.push_back({.mName = name,
                         .mGroup = kPublic,
                         .mKind = "tenements",
                         .mPart = "side_wing",
                         .mAmenity = "court",
                         .mWidthM = 14.0,
                         .mDepthM = 7.0,
                         .mSides = {kShared, kFree, kShared, kFree},
                         .mRank = "big_city",
                         .mBehind = Behind{.mEastM = eastM, .mNorthM = 14.0}});
    }
    asked.push_back({.mName = "court, rear building",
                     .mGroup = kPublic,
                     .mKind = "tenements",
                     .mPart = "rear_building",
                     .mAmenity = "court",
                     .mWidthM = 40.0,
                     .mDepthM = 14.0,
                     .mSides = {kFree, kFree, kFree, kFree},
                     .mRank = "big_city",
                     .mBehind = Behind{.mEastM = 0.0, .mNorthM = 21.0}});
    asked.push_back({.mName = "market hall",
                     .mGroup = kPublic,
                     .mKind = "tenements",
                     .mAmenity = "market_hall",
                     .mWidthM = 52.0,
                     .mDepthM = 34.0,
                     .mSides = street,
                     .mRank = "big_city",
                     .mGapAfterM = 10.0});

    std::vector<Shown> shown;
    for (const Asked& one : asked) {
        shown.push_back(MakeOnLot(file, one, shown.size()));
    }
    shown.push_back(EraBuildings::ShownChurch("church", kPublic, "tenements",
                                              ExampleChurches::LargeChurch(TowerTop::Spire),
                                              shown.size()));
    return shown;
}

} // namespace GruenderzeitBuildings
