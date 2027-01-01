#include "Geometry/Grid.hpp"
#include "Geometry/Polygon.hpp"
#include "Geometry/Rings.hpp"
#include "Growth/Directions.hpp"
#include "Growth/PieceStreets.hpp"
#include "Growth/PlainRows.hpp"
#include "Layout/Layout.hpp"
#include "Layout/LayoutCheck.hpp"
#include "Lots/Lots.hpp"
#include "Placement/Amenities.hpp"
#include "Placement/DistrictPlacement.hpp"
#include "Placement/LotAmenities.hpp"
#include "Placement/Placement.hpp"
#include "Rules/RuleFile.hpp"
#include "fakes/RecordingLogSink.hpp"
#include "unit/Growth/StreetPieces.hpp"
#include "unit/Placement/HandMadeLots.hpp"
#include "unit/Placement/PlacementChecks.hpp"

#include <CityGrammar/Executor.hpp>
#include <CityGrammar/Log.hpp>
#include <CityGrammar/Result.hpp>
#include <CityGrammar/SettlementSettings.hpp>

#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <format>
#include <map>
#include <optional>
#include <span>
#include <string>
#include <vector>

// The Amenities of the village edge that take Lots, on pieces of 2 to 15 ha filled with
// `plain_rows` at random and cut into Lots, through Placement, and Plans of four of them.

using CityGrammar::LogLevel;
using CityGrammar::Region;
using CityGrammar::Result;
using CityGrammar::SettlementSettings;
using CityGrammar::ThreadPool;
using CityGrammar::Detail::AddLotAmenities;
using CityGrammar::Detail::AmenityKind;
using CityGrammar::Detail::Footprint;
using CityGrammar::Detail::Layout;
using CityGrammar::Detail::LayoutMistake;
using CityGrammar::Detail::Lot;
using CityGrammar::Detail::PhaseFacts;
using CityGrammar::Detail::PlacementSettings;
using CityGrammar::Detail::Ring;
using CityGrammar::Detail::RuleFile;
using CityGrammar::Detail::SignedSquareMetres;
using CityGrammar::Detail::StreetPiece;
using CityGrammar::Testing::RecordingLogSink;

namespace {

// How many seeds, each a piece of its own, the test lays out for each number of Main Buildings.
constexpr std::uint64_t kSeeds = 30;

constexpr std::array<std::uint32_t, 4> kAsked = {20, 90, 250, 450};

constexpr StreetPieces::Kind kVillageEdge = {
    .mEra = StreetPieces::kContemporary, .mName = "village_edge", .mIsGrid = false};

const std::vector<RuleFile>& Files() {
    static const std::vector<RuleFile> files = {StreetPieces::FileOf(StreetPieces::kContemporary)};
    return files;
}

PhaseFacts FactsOf(std::uint32_t asked) {
    return {.mRank = "village",
            .mRegion = "north",
            .mMainBuildings = static_cast<double>(asked),
            .mSettlementMainBuildings = static_cast<double>(asked)};
}

// Piece `seed` of 2 to 15 ha, filled with `plain_rows` and cut into Lots, as the first Phase of a
// village edge that asked for `asked` Main Buildings.
Layout PieceOf(std::uint64_t seed, std::uint32_t asked, CityGrammar::Executor* executor) {
    const StreetPiece piece =
        StreetPieces::RandomPiece(seed, {.mLeastSquareM = 20'000.0, .mLargestSquareM = 150'000.0});
    const CityGrammar::Detail::Direction along =
        CityGrammar::Detail::EdgeDirection(piece, CityGrammar::Detail::LongestEdge(piece.mRing));
    const CityGrammar::Detail::PieceStreets streets = CityGrammar::Detail::PlainRows(
        piece, along,
        {.mBlockLengthM = StreetPieces::StreetsNumber(kVillageEdge, "block_length"),
         .mStreetM = StreetPieces::StreetsNumber(kVillageEdge, "street")},
        {.mSeed = seed, .mPhase = 0, .mPiece = 0});
    Layout layout = StreetPieces::LayoutOf(kVillageEdge, piece, streets);
    layout.mPhases.front().mRank = "village";
    layout.mPhases.front().mMainBuildingsAsked = asked;
    // The Centre south-west of the piece, off its corner.
    layout.mCentre = {.mEast = piece.mRing.front().mEast - CityGrammar::Detail::MetresToGu(100.0),
                      .mNorth = piece.mRing.front().mNorth};
    const Result<void> lots =
        CityGrammar::Detail::AddLots(layout, 0, Files().front(), seed, FactsOf(asked), executor);
    EXPECT_TRUE(lots.has_value()) << lots.error().mMessage;
    return layout;
}

void Place(Layout& layout, std::uint64_t seed, std::uint32_t asked,
           CityGrammar::Executor* executor) {
    const PlacementSettings settings{
        .mSeed = seed, .mPhase = 0, .mPhaseFacts = FactsOf(asked), .mCentre = layout.mCentre};
    const Result<void> placed =
        CityGrammar::Detail::PlaceDistrict(layout, 0, Files(), settings, executor);
    ASSERT_TRUE(placed.has_value()) << placed.error().mMessage;
}

// How much the land of a kindergarten's Lot may differ from that of the three Lots it joins, in
// square metres: JoinLand lays slanted edges up to kRoundingGu beside those of its pieces.
double JoiningSquareM(const Lot& kindergarten) {
    const Ring& ring = kindergarten.mArea.front();
    double perimeterM = 0.0;
    for (std::size_t i = 0; i < ring.size(); ++i) {
        perimeterM += CityGrammar::Detail::DistanceM(ring[i], ring[(i + 1) % ring.size()]);
    }
    return perimeterM * CityGrammar::Detail::GuToMetres(CityGrammar::Detail::kRoundingGu);
}

// What is wrong with the land of the Lots `after` the Amenities took theirs, against those
// `before`: every Lot is one of before, unchanged to the grid unit, but a kindergarten, which joins
// three of them and has their land, up to JoiningSquareM. No other Lot is gone.
std::vector<std::string> LandMistakes(const std::vector<Lot>& before,
                                      const std::vector<Lot>& after) {
    std::vector<std::string> mistakes;
    std::vector<bool> found(before.size(), false);
    for (std::size_t i = 0; i < after.size(); ++i) {
        if (after[i].mAmenity == AmenityKind::Kindergarten) {
            continue;
        }
        std::size_t same = 0;
        while (same < before.size() && (found[same] || before[same].mArea != after[i].mArea)) {
            ++same;
        }
        if (same == before.size()) {
            mistakes.push_back(std::format("Lot {} is none of those before", i));
        } else {
            found[same] = true;
        }
    }
    for (std::size_t i = 0; i < after.size(); ++i) {
        if (after[i].mAmenity != AmenityKind::Kindergarten) {
            continue;
        }
        std::size_t joined = 0;
        double squareM = 0.0;
        for (std::size_t lot = 0; lot < before.size(); ++lot) {
            const std::optional<CityGrammar::Detail::GridPoint> middle =
                CityGrammar::Detail::Centroid(before[lot].mArea);
            if (!found[lot] && middle.has_value() &&
                CityGrammar::Detail::Locate(after[i].mArea.front(), *middle) ==
                    CityGrammar::Detail::RingSide::Inside) {
                found[lot] = true;
                squareM += SignedSquareMetres(before[lot].mArea);
                ++joined;
            }
        }
        if (joined != CityGrammar::Detail::kKindergartenLots) {
            mistakes.push_back(std::format("The kindergarten on Lot {} joins {} Lots", i, joined));
        }
        const double differenceSquareM = std::abs(SignedSquareMetres(after[i].mArea) - squareM);
        if (differenceSquareM > JoiningSquareM(after[i])) {
            mistakes.push_back(std::format("The kindergarten on Lot {} has {:.4f} m2 more or less "
                                           "than its Lots had",
                                           i, differenceSquareM));
        }
    }
    for (std::size_t lot = 0; lot < before.size(); ++lot) {
        if (!found[lot]) {
            mistakes.push_back(std::format("Lot {} of before is gone", lot));
        }
    }
    return mistakes;
}

class LotAmenitiesOnPieces : public testing::TestWithParam<std::size_t> {};

} // namespace

TEST_P(LotAmenitiesOnPieces, LaysOutEachAmenityOnLotsThatStayWhole) {
    const std::uint32_t asked = kAsked.at(GetParam());
    ThreadPool pool(4);
    std::map<std::string, std::size_t> due;
    std::map<std::string, std::size_t> leftOut;
    std::size_t kindergartens = 0;
    std::size_t checked = 0;
    for (std::uint64_t seed = 0; seed < kSeeds; ++seed) {
        SCOPED_TRACE(std::format("{} Main Buildings, seed {}", asked, seed));
        Layout layout = PieceOf(seed, asked, &pool);
        const std::vector<Lot> before = layout.mLots;
        const SettlementSettings settings{.mSeed = seed, .mRegion = Region::North};
        RecordingLogSink sink;
        AddLotAmenities(layout, 0, Files(), settings, &sink);

        // The Lots keep their land, and a kindergarten has that of its three.
        for (const std::string& mistake : LandMistakes(before, layout.mLots)) {
            ADD_FAILURE() << mistake;
        }
        for (std::size_t i = 0; i < layout.mLots.size(); ++i) {
            const std::optional<std::uint32_t> partner = layout.mLots[i].mPartner;
            if (partner.has_value()) {
                ASSERT_LT(*partner, layout.mLots.size());
                EXPECT_EQ(layout.mLots[*partner].mPartner,
                          std::optional<std::uint32_t>(static_cast<std::uint32_t>(i)));
            }
        }

        ASSERT_NO_FATAL_FAILURE(Place(layout, seed, asked, &pool));
        for (const LayoutMistake& mistake : CityGrammar::Detail::CheckLayout(layout)) {
            EXPECT_NE(mistake.mKind, LayoutMistake::Kind::LotsOverlap)
                << CityGrammar::Detail::Describe(mistake);
            EXPECT_NE(mistake.mKind, LayoutMistake::Kind::BuildingsOverlap)
                << CityGrammar::Detail::Describe(mistake);
        }
        for (const Footprint& footprint : layout.mFootprints) {
            const std::optional<AmenityKind> amenity = layout.mLots[footprint.mLot].mAmenity;
            EXPECT_NE(amenity, AmenityKind::RainBasin);
            EXPECT_NE(amenity, AmenityKind::Playground);
            if (amenity == AmenityKind::Kindergarten) {
                PlacementChecks::ExpectKindergarten(footprint);
                ++kindergartens;
            }
        }

        // Every Amenity that is due has its place, or the warning names it.
        CityGrammar::Detail::WarnOfMissingAmenities(layout, Files(), settings, &sink);
        const std::vector<RecordingLogSink::Record> records = sink.Records();
        for (const RecordingLogSink::Record& record : records) {
            EXPECT_NE(record.mLevel, LogLevel::Error) << record.mMessage;
        }
        EXPECT_TRUE(
            CityGrammar::Detail::CheckAmenities(layout, Files(), settings, AsLogRecords(records))
                .empty());
        for (const auto& amenity : CityGrammar::Detail::DueAmenities(layout, Files(), settings)) {
            due[amenity.mDefinition->mName] += static_cast<std::size_t>(amenity.mCount);
        }
        for (const auto& missing :
             CityGrammar::Detail::MissingAmenities(layout, Files(), settings)) {
            ++leftOut[missing.mName];
        }
        ++checked;
    }
    EXPECT_EQ(checked, kSeeds);
    std::printf("%u Main Buildings: %zu kindergartens with their building\n", asked, kindergartens);
    for (const auto& [name, count] : due) {
        std::printf("%u Main Buildings: %s due %zu, left out %zu\n", asked, name.c_str(), count,
                    leftOut[name]);
        // Most find a place: those left out are on pieces too small for a quarter to hold them.
        EXPECT_LE(leftOut[name] * 4, count) << name;
    }
    EXPECT_EQ(kindergartens, due["kindergarten"] - leftOut["kindergarten"]);
}

// LandMistakes, on three Lots of 18 m side by side between two others, joined into one of 54 by
// 28 m: its perimeter of 164 m lets it differ by 0.3203 m2, 6 grid units along its side of 54 m but
// not 7.
TEST(LotAmenities, TheCheckOfTheLandLetsAKindergartenDifferByNoMoreThanRounding) {
    std::vector<Lot> before;
    for (const double westM : {0.0, 18.0, 36.0, 54.0, 72.0}) {
        before.push_back({.mArea = {HandMadeLots::RectangleM(westM, 0.0, westM + 18.0, 28.0)}});
    }
    const auto joined = [&before](std::int64_t moreGu) {
        const double northM = 28.0 + CityGrammar::Detail::GuToMetres(moreGu);
        const Lot kindergarten{.mArea = {HandMadeLots::RectangleM(18.0, 0.0, 72.0, northM)},
                               .mAmenity = AmenityKind::Kindergarten};
        return std::vector<Lot>{before[0], kindergarten, before[4]};
    };
    EXPECT_TRUE(LandMistakes(before, joined(0)).empty());
    EXPECT_TRUE(LandMistakes(before, joined(6)).empty());
    EXPECT_TRUE(LandMistakes(before, joined(-6)).empty());
    EXPECT_EQ(LandMistakes(before, joined(7)).size(), 1U);
    EXPECT_EQ(LandMistakes(before, joined(-7)).size(), 1U);

    // Any other Lot keeps its land to the grid unit, and none goes.
    std::vector<Lot> moved = joined(0);
    moved[2].mArea = {
        HandMadeLots::RectangleM(72.0, 0.0, 90.0, 28.0 + CityGrammar::Detail::GuToMetres(1))};
    EXPECT_EQ(LandMistakes(before, moved).size(), 2U);
    std::vector<Lot> fewer = joined(0);
    fewer.pop_back();
    EXPECT_EQ(LandMistakes(before, fewer).size(), 1U);
}

INSTANTIATE_TEST_SUITE_P(MainBuildings, LotAmenitiesOnPieces,
                         testing::Range<std::size_t>(0, kAsked.size()),
                         [](const testing::TestParamInfo<std::size_t>& asked) {
                             return std::to_string(kAsked.at(asked.param));
                         });

// ---- Plans

TEST(LotAmenities, DrawsPlansOfFourVillageEdgesWithAndWithoutTheirAmenities) {
    ThreadPool pool(4);
    for (std::size_t i = 0; i < kAsked.size(); ++i) {
        const std::uint32_t asked = kAsked.at(i);
        // Pieces of 8 ha and more, so that each Plan shows rows of Lots.
        std::uint64_t seed = 0;
        const auto pieceSquareM = [](std::uint64_t index) {
            const StreetPiece piece = StreetPieces::RandomPiece(
                index, {.mLeastSquareM = 20'000.0, .mLargestSquareM = 150'000.0});
            return SignedSquareMetres(std::span<const Ring>(&piece.mRing, 1));
        };
        while (pieceSquareM(seed) < 80'000.0) {
            ++seed;
        }
        for (const bool amenities : {false, true}) {
            Layout layout = PieceOf(seed, asked, &pool);
            if (amenities) {
                AddLotAmenities(layout, 0, Files(), SettlementSettings{.mSeed = seed});
            }
            ASSERT_NO_FATAL_FAILURE(Place(layout, seed, asked, &pool));
            PlacementChecks::WritePlan(layout, std::format("{}/lot-amenities-{}-{}.png",
                                                           CITY_GRAMMAR_TEST_OUTPUT, asked,
                                                           amenities ? "after" : "before"));
        }
    }
}
