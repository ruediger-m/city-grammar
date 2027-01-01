#include "Placement/PhaseAmenities.hpp"

#include "Blocks/BlockCorners.hpp"
#include "Blocks/Blocks.hpp"
#include "Geometry/Grid.hpp"
#include "Geometry/Polygon.hpp"
#include "Geometry/Rings.hpp"
#include "HandMadeLots.hpp"
#include "Layout/Layout.hpp"
#include "Layout/LayoutHash.hpp"
#include "Placement/Amenities.hpp"
#include "Rules/RuleFile.hpp"
#include "unit/Rules/RuleFileChecks.hpp"

#include <CityGrammar/Result.hpp>
#include <CityGrammar/RuleFiles.hpp>
#include <CityGrammar/SettlementSettings.hpp>

#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <format>
#include <optional>
#include <ranges>
#include <span>
#include <string>
#include <string_view>
#include <tuple>
#include <utility>
#include <vector>

// The Amenities of a Phase after the first, on Phases and Blocks made by hand: how many are due,
// which Block each takes and why, and what it gets.

using CityGrammar::Result;
using CityGrammar::SettlementSettings;
using CityGrammar::Detail::AddBlocks;
using CityGrammar::Detail::AddPhaseAmenities;
using CityGrammar::Detail::AmenityKind;
using CityGrammar::Detail::Block;
using CityGrammar::Detail::ChancePoints;
using CityGrammar::Detail::DueAmenities;
using CityGrammar::Detail::DueAmenity;
using CityGrammar::Detail::GridPoint;
using CityGrammar::Detail::GuToMetres;
using CityGrammar::Detail::Layout;
using CityGrammar::Detail::Lot;
using CityGrammar::Detail::MissingAmenities;
using CityGrammar::Detail::MissingAmenity;
using CityGrammar::Detail::OpenLandKind;
using CityGrammar::Detail::PhaseBlock;
using CityGrammar::Detail::Ring;
using CityGrammar::Detail::Rings;
using CityGrammar::Detail::RuleFile;
using CityGrammar::Detail::Street;
using HandMadeLots::AtM;
using HandMadeLots::RectangleM;

namespace {

constexpr std::string_view kGruenderzeit = "Gründerzeit";
constexpr std::string_view kPreIndustrial = "Pre-industrial";

// The text of the built-in Rule File of `era`.
std::string TextOf(std::string_view era) {
    const CityGrammar::BuiltInRuleFile* builtIn = RuleFileChecks::BuiltInOfEra(era);
    return builtIn != nullptr ? std::string(builtIn->mText) : std::string();
}

RuleFile Read(const std::string& text) {
    Result<RuleFile> file = CityGrammar::Detail::ReadRuleFile(text);
    EXPECT_TRUE(file.has_value()) << file.error().mMessage << " " << file.error().mKeyPath;
    return file.has_value() ? std::move(file).value() : RuleFile{};
}

// The Pre-industrial Rule File and the Gründerzeit one, with the lines of `amenities` of
// `tenements` replaced by `tenements` when it isn't empty.
std::vector<RuleFile> Files(std::string_view tenements = {}) {
    std::string gruenderzeit = TextOf(kGruenderzeit);
    if (!tenements.empty()) {
        const std::size_t from = gruenderzeit.find("[tenements.amenities]\n");
        const std::size_t to = gruenderzeit.find("\n# ---------- Middle-class rows");
        EXPECT_NE(from, std::string::npos);
        EXPECT_NE(to, std::string::npos);
        if (from != std::string::npos && to != std::string::npos) {
            gruenderzeit.replace(from, to - from,
                                 "[tenements.amenities]\n" + std::string(tenements) + "\n");
        }
    }
    std::vector<RuleFile> files;
    files.push_back(Read(TextOf(kPreIndustrial)));
    files.push_back(Read(gruenderzeit));
    return files;
}

// What `due` gives, as the Phase, the name of each line and its count, in order.
std::vector<std::string> DueNames(std::span<const DueAmenity> due) {
    std::vector<std::string> names;
    for (const DueAmenity& amenity : due) {
        names.push_back(
            std::format("{} {} x{}", amenity.mPhase, amenity.mDefinition->mName, amenity.mCount));
    }
    return names;
}

// What `due` gives for Phase `phase`, by the name of each line, with its count.
std::vector<std::string> DueIn(std::span<const DueAmenity> due, std::uint32_t phase) {
    std::vector<std::string> names;
    for (const DueAmenity& amenity : due) {
        if (amenity.mPhase == phase) {
            names.push_back(std::format("{} x{}", amenity.mDefinition->mName, amenity.mCount));
        }
    }
    return names;
}

// A first Phase of a planned town of 130 Main Buildings, whose streets are `parallel_streets`.
Layout PlannedTown() {
    Layout layout;
    layout.mPhases.push_back(
        {.mEra = std::string(kPreIndustrial), .mRank = "small_town", .mMainBuildingsAsked = 130});
    layout.mDistricts.push_back(
        {.mEra = std::string(kPreIndustrial), .mDistrictKind = "planned_town", .mPhase = 0});
    return layout;
}

// Adds a Phase of the Gründerzeit with a District of each of `kinds`, asking for `asked`.
void AddPhase(Layout& layout, std::uint32_t asked, std::string rank,
              std::span<const std::string_view> kinds) {
    const auto phase = static_cast<std::uint32_t>(layout.mPhases.size());
    layout.mPhases.push_back({.mEra = std::string(kGruenderzeit),
                              .mRank = std::move(rank),
                              .mMainBuildingsAsked = asked});
    for (const std::string_view kind : kinds) {
        layout.mDistricts.push_back({.mEra = std::string(kGruenderzeit),
                                     .mDistrictKind = std::string(kind),
                                     .mPhase = phase});
    }
}

constexpr std::array<std::string_view, 1> kTenements = {"tenements"};
constexpr std::array<std::string_view, 2> kTenementsAndRows = {"tenements", "rows"};

const std::string kSchoolOnly = R"(school = { one_per = 300, where = "side_street", width = 60 })";

} // namespace

// ---- How many are due

TEST(PhaseAmenitiesDue, GivesOneFromHalfOfOnePerOn) {
    const std::vector<RuleFile> files = Files(kSchoolOnly);
    const SettlementSettings settings{.mSeed = 1};
    for (const auto& [asked, expected] : {std::pair<std::uint32_t, std::size_t>{149, 0},
                                          std::pair<std::uint32_t, std::size_t>{150, 1},
                                          std::pair<std::uint32_t, std::size_t>{449, 1},
                                          std::pair<std::uint32_t, std::size_t>{450, 2}}) {
        SCOPED_TRACE(asked);
        Layout layout = PlannedTown();
        AddPhase(layout, asked, "small_town", kTenements);
        const std::vector<DueAmenity> due = DueAmenities(layout, files, settings);
        // 149 / 300 is just below a half; 150 / 300 is a half, which rounds up.
        if (expected == 0) {
            EXPECT_TRUE(DueIn(due, 1).empty());
        } else {
            EXPECT_EQ(DueIn(due, 1),
                      (std::vector<std::string>{std::format("school x{}", expected)}));
        }
    }
}

TEST(PhaseAmenitiesDue, AddsUpThePartsOfTwoDistrictKinds) {
    // 200 Main Buildings of a small town: tenements 60 % and rows 40 % (`belongs` below 500),
    // scaled to the two kinds of the Phase. The tenements' part of a school is 200 * 0.6 / 300 =
    // 0.4 and that of the rows 200 * 0.4 / 700 = 0.114: each alone gives none, together one.
    const std::vector<RuleFile> files = Files();
    const SettlementSettings settings{.mSeed = 1};
    Layout both = PlannedTown();
    AddPhase(both, 200, "small_town", kTenementsAndRows);
    const std::vector<DueAmenity> due = DueAmenities(both, files, settings);
    const std::vector<std::string> names = DueIn(due, 1);
    EXPECT_NE(std::ranges::find(names, "school x1"), names.end())
        << ::testing::PrintToString(names);

    // The lines of each kind come with the Amenity, the tenements' first.
    const auto school = std::ranges::find_if(
        due, [](const DueAmenity& amenity) { return amenity.mDefinition->mName == "school"; });
    ASSERT_NE(school, due.end());
    ASSERT_EQ(school->mLines.size(), 2U);
    EXPECT_EQ(files[1].mDistrictKinds[school->mLines[0].mKind].mName, "tenements");
    EXPECT_EQ(files[1].mDistrictKinds[school->mLines[1].mKind].mName, "rows");

    // A Phase of the same size with tenements alone gives them all: 200 / 300 = 0.67, one school.
    // With rows alone: 200 / 700 = 0.29, none.
    constexpr std::array<std::string_view, 1> kRows = {"rows"};
    Layout rows = PlannedTown();
    AddPhase(rows, 200, "small_town", kRows);
    const std::vector<std::string> rowNames = DueIn(DueAmenities(rows, files, settings), 1);
    EXPECT_EQ(std::ranges::find(rowNames, "school x1"), rowNames.end());
}

TEST(PhaseAmenitiesDue, GivesWhatFoundNoRoomAgainInTheNextPhase) {
    const std::vector<RuleFile> files = Files(kSchoolOnly);
    const SettlementSettings settings{.mSeed = 1};
    Layout layout = PlannedTown();
    AddPhase(layout, 150, "small_town", kTenements);
    AddPhase(layout, 150, "small_town", kTenements);
    // The first later Phase is due one (0.5); the second adds another half, 1.0 in all, so it is
    // due one less what the first has: the one that found no room comes again.
    const auto later = [&](const Layout& made) {
        std::vector<std::string> names;
        for (const std::string& name : DueNames(DueAmenities(made, files, settings))) {
            if (!name.starts_with("0 ")) {
                names.push_back(name);
            }
        }
        return names;
    };
    EXPECT_EQ(later(layout), (std::vector<std::string>{"1 school x1", "2 school x1"}));
    // With a school in the first, the second is due none.
    layout.mBlocks.push_back({.mDistrict = 1, .mAmenity = AmenityKind::School});
    EXPECT_EQ(later(layout), (std::vector<std::string>{"1 school x1"}));
}

TEST(PhaseAmenitiesDue, LetsAtMostCountTheAmenityAtTheCentre) {
    // A grown town's streets are `grown_lanes`, so its Main Buildings and Amenities don't count,
    // but `at_most` does: its town hall at the Centre leaves none for the Gründerzeit.
    const std::vector<RuleFile> files = Files();
    const SettlementSettings settings{.mSeed = 1};
    Layout layout;
    layout.mPhases.push_back(
        {.mEra = std::string(kPreIndustrial), .mRank = "small_town", .mMainBuildingsAsked = 300});
    layout.mDistricts.push_back(
        {.mEra = std::string(kPreIndustrial), .mDistrictKind = "grown_town", .mPhase = 0});
    AddPhase(layout, 300, "small_town", kTenements);
    const auto hasTownHall = [&](const Layout& made) {
        const std::vector<std::string> names = DueIn(DueAmenities(made, files, settings), 1);
        return std::ranges::find(names, "town_hall x1") != names.end();
    };
    EXPECT_TRUE(hasTownHall(layout));
    layout.mBlocks.push_back({.mDistrict = 0, .mAmenity = AmenityKind::MarketSquare});
    layout.mLots.push_back({.mBlock = 0, .mAmenity = AmenityKind::TownHall});
    EXPECT_FALSE(hasTownHall(layout));
}

TEST(PhaseAmenitiesDue, LeavesOutALineWhoseWhenDoesntHold) {
    const std::vector<RuleFile> files = Files();
    const SettlementSettings settings{.mSeed = 1};
    // A village has no court, town hall or cemetery (`not rank is village`), and only a big city
    // has a market hall.
    for (const auto& [rank, court, marketHall] :
         {std::tuple<std::string, bool, bool>{"village", false, false},
          std::tuple<std::string, bool, bool>{"small_town", true, false},
          std::tuple<std::string, bool, bool>{"big_city", true, true}}) {
        SCOPED_TRACE(rank);
        Layout layout = PlannedTown();
        AddPhase(layout, 1000, rank, kTenements);
        const std::vector<std::string> names = DueIn(DueAmenities(layout, files, settings), 1);
        const auto has = [&](std::string_view name) {
            return std::ranges::any_of(names, [&](const std::string& due) {
                return due.starts_with(std::string(name) + " ");
            });
        };
        EXPECT_EQ(has("court"), court);
        EXPECT_EQ(has("town_hall"), court);
        EXPECT_EQ(has("cemetery"), court);
        EXPECT_EQ(has("market_hall"), marketHall);
        EXPECT_TRUE(has("school"));
    }
}

TEST(PhaseAmenitiesDue, GivesABoroughNoTownHall) {
    const std::vector<RuleFile> files = Files();
    Layout layout = PlannedTown();
    AddPhase(layout, 1000, "big_city", kTenements);
    for (const bool borough : {false, true}) {
        SCOPED_TRACE(borough);
        const SettlementSettings settings{.mSeed = 1, .mBorough = borough};
        const std::vector<std::string> names = DueIn(DueAmenities(layout, files, settings), 1);
        EXPECT_EQ(std::ranges::find(names, "town_hall x1") != names.end(), !borough);
        EXPECT_NE(std::ranges::find(names, "court x1"), names.end());
    }
}

// ---- Blocks made by hand

namespace {

// The half width of the streets made by hand, in metres.
constexpr double kHalfStreetM = 7.5;

// The distance between the centre lines of the streets of a grid made by hand, in metres: Blocks
// of 140 by 84 m.
constexpr double kAlongM = 155.0;
constexpr double kAcrossM = 99.0;

// A street through `points`, given in metres.
Street StreetThrough(std::span<const std::pair<double, double>> points, bool main) {
    Street street{.mHalfWidthGu = CityGrammar::Detail::MetresToGu(kHalfStreetM),
                  .mIsMainStreet = main};
    for (const auto& [east, north] : points) {
        street.mCentreLine.push_back(AtM(east, north));
    }
    return street;
}

Rings Area(Ring ring) {
    Rings area = {std::move(ring)};
    CityGrammar::Detail::MakeCanonicalArea(area);
    return area;
}

// Adds a District of `kind` to Phase `phase`, a grid of `columns` by `rows` Blocks of 140 by 84 m
// from (`westM`, `southM`), with its streets and Blocks; the south streets of the columns in
// `mainColumns` are Main Streets.
std::uint32_t AddGrid(Layout& layout, std::uint32_t phase, std::string_view kind, double westM,
                      double southM, std::size_t columns, std::size_t rows,
                      std::span<const std::size_t> mainColumns = {}) {
    const double eastM = westM + (kAlongM * static_cast<double>(columns));
    const double northM = southM + (kAcrossM * static_cast<double>(rows));
    const auto district = static_cast<std::uint32_t>(layout.mDistricts.size());
    layout.mDistricts.push_back({.mOutline = Area(RectangleM(westM, southM, eastM, northM)),
                                 .mEra = layout.mPhases[phase].mEra,
                                 .mDistrictKind = std::string(kind),
                                 .mPhase = phase});
    for (std::size_t row = 0; row <= rows; ++row) {
        const double atM = southM + (kAcrossM * static_cast<double>(row));
        if (row == 0) {
            // The south edge, one street for each column, so that some are Main Streets.
            for (std::size_t column = 0; column < columns; ++column) {
                const double fromM = westM + (kAlongM * static_cast<double>(column));
                const std::array<std::pair<double, double>, 2> points = {
                    {{fromM, atM}, {fromM + kAlongM, atM}}};
                layout.mStreets.push_back(StreetThrough(
                    points, std::ranges::find(mainColumns, column) != mainColumns.end()));
            }
            continue;
        }
        std::vector<std::pair<double, double>> points;
        for (std::size_t column = 0; column <= columns; ++column) {
            points.emplace_back(westM + (kAlongM * static_cast<double>(column)), atM);
        }
        layout.mStreets.push_back(StreetThrough(points, false));
    }
    for (std::size_t column = 0; column <= columns; ++column) {
        const double atM = westM + (kAlongM * static_cast<double>(column));
        std::vector<std::pair<double, double>> points;
        for (std::size_t row = 0; row <= rows; ++row) {
            points.emplace_back(atM, southM + (kAcrossM * static_cast<double>(row)));
        }
        layout.mStreets.push_back(StreetThrough(points, false));
    }
    AddBlocks(layout, district);
    return district;
}

// The index of the Block of District `district` whose centroid lies in column `column` of a grid
// from `westM`, the first of them; none when there is none.
std::optional<std::uint32_t> BlockInColumn(const Layout& layout, std::uint32_t district,
                                           double westM, std::size_t column) {
    for (std::size_t i = 0; i < layout.mBlocks.size(); ++i) {
        if (layout.mBlocks[i].mDistrict != district) {
            continue;
        }
        const std::optional<GridPoint> centroid =
            CityGrammar::Detail::Centroid(layout.mBlocks[i].mArea);
        if (centroid.has_value() &&
            static_cast<std::size_t>(std::floor(
                (CityGrammar::Detail::GuToMetres(centroid->mEast) - westM) / kAlongM)) == column) {
            return static_cast<std::uint32_t>(i);
        }
    }
    return std::nullopt;
}

// The columns of the Blocks of District `district` with the Amenity `kind`, a grid from 0.
std::vector<std::size_t> ColumnsWith(const Layout& layout, std::uint32_t district,
                                     AmenityKind kind) {
    std::vector<std::size_t> columns;
    for (const Block& block : layout.mBlocks) {
        if (block.mDistrict != district || block.mAmenity != kind) {
            continue;
        }
        const std::optional<GridPoint> centroid = CityGrammar::Detail::Centroid(block.mArea);
        if (centroid.has_value()) {
            columns.push_back(static_cast<std::size_t>(
                std::floor(CityGrammar::Detail::GuToMetres(centroid->mEast) / kAlongM)));
        }
    }
    return columns;
}

// What a pair of Blocks side by side is made with.
struct PairOptions {
    // Whether the south side of Block A, in column 0, or B, in column 1, lies on a Main Street.
    bool mMainA = false;
    bool mMainB = false;
    // Whether the north side of A or B lies at the outer edge.
    bool mOuterA = false;
    bool mOuterB = false;
    // An Amenity of a third Block, C, in column 2, east of B.
    std::optional<AmenityKind> mThird = std::nullopt;
};

// A planned town of 130, then a Phase of 140 tenements of a middle-sized town, its District 1 two
// Blocks side by side, A and B, or three with C, as `options` says. Districts of the first Phase
// lie round it, but beyond the north sides at the outer edge, so that no other side is. A second
// District of tenements far away gives the Phase enough land that a quarter of it holds a Block.
Layout PairLayout(const PairOptions& options) {
    Layout layout = PlannedTown();
    layout.mDistricts.clear();
    const std::size_t columns = options.mThird.has_value() ? 3 : 2;
    const double eastM = kAlongM * static_cast<double>(columns);
    const auto around = [&](double westM, double southM, double eastEdgeM, double northM) {
        layout.mDistricts.push_back({.mOutline = Area(RectangleM(westM, southM, eastEdgeM, northM)),
                                     .mEra = std::string(kPreIndustrial),
                                     .mDistrictKind = "planned_town",
                                     .mPhase = 0});
    };
    around(-300.0, -300.0, eastM + 300.0, 0.0);
    around(-300.0, 0.0, 0.0, 400.0);
    around(eastM, 0.0, eastM + 300.0, 400.0);
    const std::array<bool, 3> outer = {options.mOuterA, options.mOuterB, false};
    for (std::size_t column = 0; column < columns; ++column) {
        if (!outer[column]) {
            const double westM = kAlongM * static_cast<double>(column);
            around(westM, kAcrossM, westM + kAlongM, 400.0);
        }
    }
    layout.mPhases.push_back({.mEra = std::string(kGruenderzeit),
                              .mRank = "middle_sized_town",
                              .mMainBuildingsAsked = 140});
    std::vector<std::size_t> mains;
    if (options.mMainA) {
        mains.push_back(0);
    }
    if (options.mMainB) {
        mains.push_back(1);
    }
    const std::uint32_t district = AddGrid(layout, 1, "tenements", 0.0, 0.0, columns, 1, mains);
    layout.mDistricts.push_back({.mOutline = Area(RectangleM(5000.0, 0.0, 5600.0, 600.0)),
                                 .mEra = std::string(kGruenderzeit),
                                 .mDistrictKind = "tenements",
                                 .mPhase = 1});
    if (options.mThird.has_value()) {
        const std::optional<std::uint32_t> third = BlockInColumn(layout, district, 0.0, 2);
        EXPECT_TRUE(third.has_value());
        if (third.has_value()) {
            layout.mBlocks[*third].mAmenity = options.mThird;
        }
    }
    return layout;
}

// The index of the District of the pair in a PairLayout.
std::uint32_t PairDistrict(const Layout& layout) {
    for (std::size_t i = 0; i < layout.mDistricts.size(); ++i) {
        if (layout.mDistricts[i].mPhase == 1) {
            return static_cast<std::uint32_t>(i);
        }
    }
    return 0;
}

// The columns that the Amenity `kind`, the only line of `tenements` `line`, takes in a PairLayout
// with `options`, for each of the seeds from 0 to below `seeds`.
std::vector<std::size_t> TakenColumns(const PairOptions& options, std::string_view line,
                                      AmenityKind kind, std::uint64_t seeds = 12) {
    const std::vector<RuleFile> files = Files(line);
    std::vector<std::size_t> taken;
    for (std::uint64_t seed = 0; seed < seeds; ++seed) {
        Layout layout = PairLayout(options);
        AddPhaseAmenities(layout, 1, files, SettlementSettings{.mSeed = seed});
        const std::vector<std::size_t> columns = ColumnsWith(layout, PairDistrict(layout), kind);
        EXPECT_EQ(columns.size(), 1U) << "seed " << seed;
        if (!columns.empty()) {
            taken.push_back(columns.front());
        }
    }
    return taken;
}

bool AllAre(std::span<const std::size_t> columns, std::size_t column, std::size_t count) {
    return columns.size() == count &&
           std::ranges::all_of(columns, [column](std::size_t taken) { return taken == column; });
}

} // namespace

TEST(PhaseAmenities, PutsAMainStreetAmenityOnABlockOnAMainStreet) {
    // `main_street`: B has no side on a Main Street, 90 points, more than chance gives.
    const std::vector<std::size_t> taken = TakenColumns(
        {.mMainA = true}, R"(square = { where = "main_street" })", AmenityKind::Square);
    EXPECT_TRUE(AllAre(taken, 0, 12)) << ::testing::PrintToString(taken);

    // Both on a Main Street, A at the outer edge: 60 points, less than chance can give, so the
    // points by chance decide too. The Block with fewer points in all is taken each time, and the
    // outer edge decides against A at least once where chance alone would have taken it.
    const std::vector<RuleFile> files = Files(R"(square = { where = "main_street" })");
    std::size_t decided = 0;
    for (std::uint64_t seed = 0; seed < 40; ++seed) {
        Layout layout = PairLayout({.mMainA = true, .mMainB = true, .mOuterA = true});
        const std::uint32_t district = PairDistrict(layout);
        const std::uint32_t a = BlockInColumn(layout, district, 0.0, 0).value_or(0);
        const std::uint32_t b = BlockInColumn(layout, district, 0.0, 1).value_or(0);
        // The first Phase has no Blocks, so the index of a Block is its number in the second.
        const double chanceA =
            ChancePoints(seed, PhaseBlock{.mPhase = 1, .mNumber = a}, AmenityKind::Square, 0);
        const double chanceB =
            ChancePoints(seed, PhaseBlock{.mPhase = 1, .mNumber = b}, AmenityKind::Square, 0);
        AddPhaseAmenities(layout, 1, files, SettlementSettings{.mSeed = seed});
        const std::size_t expected = (60.0 + chanceA) < chanceB ? 0 : 1;
        EXPECT_EQ(ColumnsWith(layout, district, AmenityKind::Square),
                  (std::vector<std::size_t>{expected}))
            << "seed " << seed;
        if (chanceA < chanceB && expected == 1) {
            ++decided;
        }
    }
    EXPECT_GT(decided, 0U);
}

TEST(PhaseAmenities, PutsASideStreetAmenityOnABlockWithoutAMainStreet) {
    // `side_street`: A has a side on a Main Street, 200 points.
    const std::vector<std::size_t> taken = TakenColumns(
        {.mMainA = true}, R"(school = { where = "side_street", width = 60 })", AmenityKind::School);
    EXPECT_TRUE(AllAre(taken, 1, 12)) << ::testing::PrintToString(taken);
}

TEST(PhaseAmenities, PutsACornerAmenityOnlyOnABlockOnAMainStreet) {
    // `corner`: B has no side on a Main Street, so it can't take it at all; A can, though it is at
    // the outer edge, which counts for nothing here.
    const std::vector<std::size_t> taken = TakenColumns(
        {.mMainA = true, .mOuterA = true},
        R"(court = { where = "corner", width = 40, length = 35 })", AmenityKind::Court);
    EXPECT_TRUE(AllAre(taken, 0, 12)) << ::testing::PrintToString(taken);
}

TEST(PhaseAmenities, PutsASquareAmenityNearTheSquareOfThePhase) {
    // `square`: B lies 155 m nearer to the square C than A does.
    const std::vector<std::size_t> taken = TakenColumns(
        {.mThird = AmenityKind::Square},
        R"(town_hall = { where = "square", width = 40, length = 30 })", AmenityKind::TownHall);
    EXPECT_TRUE(AllAre(taken, 1, 12)) << ::testing::PrintToString(taken);
}

TEST(PhaseAmenities, PutsAParkAmenityNearThePark) {
    // `park`: B lies 155 m nearer to the park C than A does.
    const std::vector<std::size_t> taken = TakenColumns(
        {.mThird = AmenityKind::Park}, R"(school = { where = "park" })", AmenityKind::School);
    EXPECT_TRUE(AllAre(taken, 1, 12)) << ::testing::PrintToString(taken);
}

TEST(PhaseAmenities, PutsAnOuterEdgeAmenityOnlyOnABlockAtTheOuterEdge) {
    // `outer_edge`: B has no side at the outer edge, so it can't take it at all.
    const std::vector<std::size_t> taken =
        TakenColumns({.mOuterA = true}, R"(park = { where = "outer_edge" })", AmenityKind::Park);
    EXPECT_TRUE(AllAre(taken, 0, 12)) << ::testing::PrintToString(taken);
}

TEST(PhaseAmenities, TakesABlockForALotWithALengthOnlyWhenItsFullSizeFits) {
    // A town hall 100 m wide fits only along a long side of a Block of 140 by 84 m. As deep as
    // the Block, but for a strip that lacks less than kLotRoundingSquareM, it fits; a strip that
    // lacks more, and the Block doesn't work, though the Lot would have almost all of its size.
    constexpr double kWidthM = 100.0;
    const Layout made = PairLayout({.mMainA = true});
    const std::uint32_t a = BlockInColumn(made, PairDistrict(made), 0.0, 0).value_or(0);
    const double depthM = CityGrammar::Detail::TwiceAreaToSquareMetres(
                              CityGrammar::Detail::TwiceSignedArea(made.mBlocks[a].mArea)) /
                          (kAlongM - (2.0 * kHalfStreetM));
    for (const auto& [lacksSquareM, fits] :
         {std::pair{CityGrammar::Detail::kLotRoundingSquareM - 0.25, true},
          std::pair{CityGrammar::Detail::kLotRoundingSquareM + 0.25, false}}) {
        SCOPED_TRACE(lacksSquareM);
        const std::vector<RuleFile> files =
            Files(std::format(R"(town_hall = {{ where = "main_street", width = {}, length = {} }})",
                              kWidthM, depthM + (lacksSquareM / kWidthM)));
        Layout layout = PairLayout({.mMainA = true});
        AddPhaseAmenities(layout, 1, files, SettlementSettings{.mSeed = 1});
        EXPECT_EQ(ColumnsWith(layout, PairDistrict(layout), AmenityKind::TownHall),
                  fits ? std::vector<std::size_t>{0} : std::vector<std::size_t>{});
    }
}

TEST(PhaseAmenities, CutsNoPieceThatLeavesTheRestAStubOfASide) {
    // A Block 140 m long whose north side bends down to the west a little east of where a piece 60
    // m wide would end. The rest would keep the side from the cut to the bend, 2.8 or 3.1 m long:
    // the shorter one is a stub, so every seed cuts the east end; with the longer one, some cut the
    // west.
    const std::vector<RuleFile> files = Files(R"(school = { where = "main_street", width = 60 })");
    for (const auto& [bendM, westWorks] : {std::pair{62.3, false}, std::pair{62.5, true}}) {
        SCOPED_TRACE(bendM);
        std::size_t west = 0;
        for (std::uint64_t seed = 0; seed < 12; ++seed) {
            Layout layout = PairLayout({});
            const std::uint32_t district = PairDistrict(layout);
            const std::uint32_t a = BlockInColumn(layout, district, 0.0, 0).value_or(0);
            const std::uint32_t b = BlockInColumn(layout, district, 0.0, 1).value_or(0);
            const auto at = [](double east, double north) {
                return AtM(kHalfStreetM + east, kHalfStreetM + north);
            };
            layout.mBlocks[a].mArea = Area(
                {at(0.0, 0.0), at(140.0, 0.0), at(140.0, 84.0), at(bendM, 84.0), at(0.0, 40.0)});
            layout.mBlocks[b].mAmenity = AmenityKind::Green;
            AddPhaseAmenities(layout, 1, files, SettlementSettings{.mSeed = seed});
            const auto school = std::ranges::find(
                layout.mBlocks, std::optional<AmenityKind>(AmenityKind::School), &Block::mAmenity);
            ASSERT_NE(school, layout.mBlocks.end());
            const std::optional<GridPoint> centroid = CityGrammar::Detail::Centroid(school->mArea);
            ASSERT_TRUE(centroid.has_value());
            west += centroid->mEast < at(70.0, 0.0).mEast ? 1U : 0U;
        }
        EXPECT_EQ(west > 0, westWorks);
    }
}

TEST(PhaseAmenities, CutsThePieceForACourtWideEnoughForItsLotBesideACutOffCorner) {
    // Block A, 140 by 84 m on a Main Street at its south side, has its right-angled corners cut
    // off kCutCornerM along the line that halves them. A piece 40 m wide at either end has only
    // about 35.8 m of the Main Street, so before #383 the court's Lot of 40 by 35 m never fit
    // there, and no seed had a court. The slanted corners of the Blocks that Growth makes took the
    // Lot's land the same way. Now the piece is as much wider as the corner takes, and the Lot has
    // its full size at the Main Street.
    constexpr double kWidthM = 40.0;
    constexpr double kLengthM = 35.0;
    const double legM = CityGrammar::Detail::kCutCornerM * std::sqrt(2.0);
    const std::vector<RuleFile> files = Files(std::format(
        R"(court = {{ where = "corner", width = {}, length = {} }})", kWidthM, kLengthM));
    const auto at = [](double east, double north) {
        return AtM(kHalfStreetM + east, kHalfStreetM + north);
    };
    std::size_t west = 0;
    for (std::uint64_t seed = 0; seed < 12; ++seed) {
        SCOPED_TRACE(seed);
        Layout layout = PairLayout({.mMainA = true});
        const std::uint32_t district = PairDistrict(layout);
        const std::uint32_t a = BlockInColumn(layout, district, 0.0, 0).value_or(0);
        layout.mBlocks[a].mArea =
            Area({at(legM, 0.0), at(140.0 - legM, 0.0), at(140.0, legM), at(140.0, 84.0 - legM),
                  at(140.0 - legM, 84.0), at(legM, 84.0), at(0.0, 84.0 - legM), at(0.0, legM)});
        AddPhaseAmenities(layout, 1, files, SettlementSettings{.mSeed = seed});
        const auto court = std::ranges::find(
            layout.mLots, std::optional<AmenityKind>(AmenityKind::Court), &Lot::mAmenity);
        ASSERT_NE(court, layout.mLots.end());
        EXPECT_GE(CityGrammar::Detail::TwiceAreaToSquareMetres(
                      CityGrammar::Detail::TwiceSignedArea(court->mArea)),
                  (kWidthM * kLengthM) - CityGrammar::Detail::kLotRoundingSquareM);
        // Its piece is a Block of its own, cut from A, and the Lot stands at the Main Street.
        const Rings& piece = layout.mBlocks[court->mBlock].mArea;
        EXPECT_NE(court->mBlock, a);
        const auto [south, north] =
            std::ranges::minmax(court->mArea.front() | std::views::transform(&GridPoint::mNorth));
        EXPECT_LE(south, at(0.0, 0.0).mNorth + 1);
        EXPECT_LE(GuToMetres(north - south), kLengthM + 0.01);
        // The piece is no wider than the corner asks for, with a little for rounding.
        const auto [pieceWest, pieceEast] =
            std::ranges::minmax(piece.front() | std::views::transform(&GridPoint::mEast));
        EXPECT_LE(GuToMetres(pieceEast - pieceWest), kWidthM + legM + 0.01);
        const std::optional<GridPoint> centroid = CityGrammar::Detail::Centroid(piece);
        ASSERT_TRUE(centroid.has_value());
        west += centroid->mEast < at(70.0, 0.0).mEast ? 1U : 0U;
    }
    // Both ends work.
    EXPECT_GT(west, 0U);
    EXPECT_LT(west, 12U);
}

TEST(PhaseAmenities, GivesFivePhasesOfTenementsAndRowsTwoSchoolsAndTwoSquares) {
    // A planned town of 130, then five Phases of 140 tenements and rows of a small town, with the
    // values that ship: a school is 140 * (0.6 / 300 + 0.4 / 700) = 0.36 a Phase, 1.8 in all, and
    // a square 140 * (0.6 / 250 + 0.4 / 600) = 0.43, 2.15 in all. Each Phase has a grid of each
    // kind, far enough from the others that every square has room.
    const std::vector<RuleFile> files = Files();
    const SettlementSettings settings{.mSeed = 3};
    Layout layout = PlannedTown();
    for (std::uint32_t phase = 1; phase <= 5; ++phase) {
        layout.mPhases.push_back({.mEra = std::string(kGruenderzeit),
                                  .mRank = "small_town",
                                  .mMainBuildingsAsked = 140});
        const double westM = 2000.0 * static_cast<double>(phase);
        const std::array<std::size_t, 1> main = {0};
        AddGrid(layout, phase, "tenements", westM, 0.0, 4, 2, main);
        AddGrid(layout, phase, "rows", westM, 1000.0, 4, 2, main);
        AddPhaseAmenities(layout, phase, files, settings);
    }
    const auto count = [&](AmenityKind kind) {
        return std::ranges::count(layout.mBlocks, std::optional<AmenityKind>(kind),
                                  &Block::mAmenity);
    };
    EXPECT_EQ(count(AmenityKind::School), 2);
    EXPECT_EQ(count(AmenityKind::Square), 2);
    // Every school has its Lot, all of its Block.
    for (std::size_t i = 0; i < layout.mBlocks.size(); ++i) {
        if (layout.mBlocks[i].mAmenity != AmenityKind::School) {
            continue;
        }
        const auto lot =
            std::ranges::find(layout.mLots, static_cast<std::uint32_t>(i), &Lot::mBlock);
        ASSERT_NE(lot, layout.mLots.end());
        EXPECT_EQ(lot->mAmenity, AmenityKind::School);
        EXPECT_EQ(lot->mArea, layout.mBlocks[i].mArea);
    }
}

namespace {

// The lines of `amenities` of `tenements` that ship, with `{}` for the `one_per` of the school.
constexpr std::string_view kTenementLines =
    R"(square      = {{ one_per = 250, where = "main_street" }}
church      = {{ one_per = 600, where = "square", width = 26, length = 50, tower_height = 37, tower_top = "spire" }}
school      = {{ one_per = {}, where = "side_street", width = 60 }}
park        = {{ one_per = 1000, where = "outer_edge" }}
market_hall = {{ one_per = 1000, when = "rank is big_city", where = "main_street", width = 60 }}
court       = {{ at_most = 1, when = "not rank is village", where = "corner", width = [ {{ when = "rank is big_city", do = 70 }}, {{ do = 40 }} ], length = [ {{ when = "rank is big_city", do = 55 }}, {{ do = 35 }} ] }}
town_hall   = {{ at_most = 1, when = "not rank is village", where = "square", width = 40, length = 30 }}
cemetery    = {{ at_most = 1, when = "not rank is village", where = "outer_edge", area = "20 * settlement.main_buildings" }})";

// A Phase of 1,200 tenements of a big city after a planned town, a grid of 7 by 5 Blocks with
// Main Streets on two columns, its Amenities laid out with the school due one for each
// `schoolOnePer` Main Buildings.
Layout BigGrid(double schoolOnePer, std::uint64_t seed) {
    const std::vector<RuleFile> files =
        Files(std::vformat(kTenementLines, std::make_format_args(schoolOnePer)));
    Layout layout = PlannedTown();
    layout.mPhases.push_back(
        {.mEra = std::string(kGruenderzeit), .mRank = "big_city", .mMainBuildingsAsked = 1200});
    const std::array<std::size_t, 2> mains = {1, 4};
    AddGrid(layout, 1, "tenements", 0.0, 0.0, 7, 5, mains);
    AddPhaseAmenities(layout, 1, files, SettlementSettings{.mSeed = seed});
    return layout;
}

// The areas of the Blocks and Lots of `kind`, in Layout order.
std::vector<Rings> AreasOf(const Layout& layout, AmenityKind kind) {
    std::vector<Rings> areas;
    for (const Block& block : layout.mBlocks) {
        if (block.mAmenity == kind) {
            areas.push_back(block.mArea);
        }
    }
    for (const Lot& lot : layout.mLots) {
        if (lot.mAmenity == kind) {
            areas.push_back(lot.mArea);
        }
    }
    return areas;
}

} // namespace

TEST(PhaseAmenities, MovesNoSquareAndNoChurchWhenTheSchoolsOnePerChanges) {
    for (std::uint64_t seed = 0; seed < 6; ++seed) {
        SCOPED_TRACE(seed);
        const Layout fewer = BigGrid(300.0, seed);
        const Layout more = BigGrid(120.0, seed);
        EXPECT_LT(AreasOf(fewer, AmenityKind::School).size(),
                  AreasOf(more, AmenityKind::School).size());
        EXPECT_FALSE(AreasOf(fewer, AmenityKind::Square).empty());
        EXPECT_EQ(AreasOf(fewer, AmenityKind::Square), AreasOf(more, AmenityKind::Square));
        EXPECT_EQ(AreasOf(fewer, AmenityKind::Church), AreasOf(more, AmenityKind::Church));
    }
}

TEST(PhaseAmenities, MovesNoSquareAndNoChurchOfTheNextPhaseWhenAnOlderOneHasMoreSchools) {
    // Each piece that a school takes adds a Block to the Layout, so the Blocks of the second Phase
    // come later in the list, but keep their places in their own Phase.
    const auto twoPhases = [](double schoolOnePer, std::uint64_t seed) {
        const std::vector<RuleFile> files =
            Files(std::vformat(kTenementLines, std::make_format_args(schoolOnePer)));
        Layout layout = BigGrid(schoolOnePer, seed);
        layout.mPhases.push_back(
            {.mEra = std::string(kGruenderzeit), .mRank = "big_city", .mMainBuildingsAsked = 1200});
        const std::array<std::size_t, 2> mains = {1, 4};
        AddGrid(layout, 2, "tenements", 5000.0, 0.0, 7, 5, mains);
        AddPhaseAmenities(layout, 2, files, SettlementSettings{.mSeed = seed});
        return layout;
    };
    for (std::uint64_t seed = 0; seed < 6; ++seed) {
        SCOPED_TRACE(seed);
        const Layout fewer = twoPhases(300.0, seed);
        const Layout more = twoPhases(120.0, seed);
        EXPECT_LT(fewer.mBlocks.size(), more.mBlocks.size());
        // More squares than the first Phase has alone, so the second has some.
        EXPECT_GT(AreasOf(fewer, AmenityKind::Square).size(),
                  AreasOf(BigGrid(300.0, seed), AmenityKind::Square).size());
        EXPECT_EQ(AreasOf(fewer, AmenityKind::Square), AreasOf(more, AmenityKind::Square));
        EXPECT_EQ(AreasOf(fewer, AmenityKind::Church), AreasOf(more, AmenityKind::Church));
    }
}

namespace {

// A Phase of `asked` tenements after a planned town, a row of `columns` Blocks of 140 by 84 m and
// land enough elsewhere that all of them can be cemeteries, laid out with `files`.
Layout CemeteryRow(std::size_t columns, std::uint32_t asked, std::span<const RuleFile> files,
                   std::uint64_t seed) {
    Layout layout = PlannedTown();
    AddPhase(layout, asked, "big_city", {});
    AddGrid(layout, 1, "tenements", 0.0, 0.0, columns, 1);
    layout.mDistricts.push_back({.mOutline = Area(RectangleM(5000.0, 0.0, 5900.0, 900.0)),
                                 .mEra = std::string(kGruenderzeit),
                                 .mDistrictKind = "tenements",
                                 .mPhase = 1});
    AddPhaseAmenities(layout, 1, files, SettlementSettings{.mSeed = seed});
    return layout;
}

// How many Amenities `layout` lacks in Phase 1.
std::ptrdiff_t MissingInPhaseOne(const Layout& layout, std::span<const RuleFile> files,
                                 std::uint64_t seed) {
    return std::ranges::count(MissingAmenities(layout, files, SettlementSettings{.mSeed = seed}),
                              1U, &MissingAmenity::mPhase);
}

} // namespace

TEST(PhaseAmenities, CountsTheBlocksThatOneCemeteryTakesAsOne) {
    // 30,000 m² need three Blocks of 11,760 m². They lie 155 m apart, and the outer two 310 m, so
    // all three are taken only when the middle one comes first.
    const std::vector<RuleFile> files =
        Files(R"(cemetery = { one_per = 1000, where = "main_street", area = 30000 })");
    std::size_t ofThree = 0;
    for (std::uint64_t seed = 0; seed < 30; ++seed) {
        SCOPED_TRACE(seed);
        Layout layout = CemeteryRow(3, 1000, files, seed);
        const auto isCemetery = [](const Block& block) {
            return block.mAmenity == AmenityKind::Cemetery;
        };
        const auto taken = std::ranges::count_if(layout.mBlocks, isCemetery);
        ofThree += taken == 3 ? 1U : 0U;
        // All but the first name it.
        std::ptrdiff_t firsts = 0;
        for (const Block& block : layout.mBlocks) {
            if (!isCemetery(block)) {
                EXPECT_FALSE(block.mPartOf.has_value());
            } else if (block.mPartOf.has_value()) {
                ASSERT_LT(*block.mPartOf, layout.mBlocks.size());
                EXPECT_TRUE(isCemetery(layout.mBlocks[*block.mPartOf]));
                EXPECT_FALSE(layout.mBlocks[*block.mPartOf].mPartOf.has_value());
            } else {
                ++firsts;
            }
        }
        EXPECT_EQ(firsts, 1);
        EXPECT_EQ(MissingInPhaseOne(layout, files, seed), 0);
        // Two are due in all once as many Main Buildings come again, so one more.
        AddPhase(layout, 1000, "big_city", kTenements);
        EXPECT_EQ(DueIn(DueAmenities(layout, files, SettlementSettings{.mSeed = seed}), 2),
                  (std::vector<std::string>{"cemetery x1"}));
    }
    EXPECT_GT(ofThree, 0U);
}

TEST(PhaseAmenities, CountsTwoCemeteriesSideBySideAsTwo) {
    // Each needs one Block of 11,760 m², and there are only two, 155 m apart.
    const std::vector<RuleFile> files =
        Files(R"(cemetery = { one_per = 1000, where = "main_street", area = 11000 })");
    const Layout layout = CemeteryRow(2, 2000, files, 1);
    EXPECT_EQ(std::ranges::count(layout.mBlocks, std::optional<AmenityKind>(AmenityKind::Cemetery),
                                 &Block::mAmenity),
              2);
    EXPECT_EQ(MissingInPhaseOne(layout, files, 1), 0);
}

TEST(PhaseAmenities, GivesTheSameLayoutOnEverySystem) {
    // Pinned: a change here means the Amenities of a later Phase moved, in every build alike.
    EXPECT_EQ(CityGrammar::Detail::HashLayout(BigGrid(300.0, 11)), 2581334347610877958ULL);
}
