#include "Geometry/Grid.hpp"
#include "Geometry/Polygon.hpp"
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
#include "Plan/DrawLayout.hpp"
#include "Rules/RuleFile.hpp"
#include "fakes/RecordingLogSink.hpp"
#include "unit/Growth/StreetPieces.hpp"

#include <CityGrammar/Executor.hpp>
#include <CityGrammar/Log.hpp>
#include <CityGrammar/Plan.hpp>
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
#include <fstream>
#include <map>
#include <optional>
#include <span>
#include <string>
#include <vector>

// The Amenities of the village edge that take Lots, on pieces of 2 to 15 ha filled with
// `plain_rows` at random and cut into Lots, through Placement, and Plans of four of them.

using CityGrammar::LogLevel;
using CityGrammar::LogRecord;
using CityGrammar::Region;
using CityGrammar::Result;
using CityGrammar::SettlementSettings;
using CityGrammar::ThreadPool;
using CityGrammar::Detail::AddLotAmenities;
using CityGrammar::Detail::AmenityKind;
using CityGrammar::Detail::BuildingPart;
using CityGrammar::Detail::Footprint;
using CityGrammar::Detail::Layout;
using CityGrammar::Detail::LayoutMistake;
using CityGrammar::Detail::Lot;
using CityGrammar::Detail::PhaseFacts;
using CityGrammar::Detail::PlacementSettings;
using CityGrammar::Detail::Ring;
using CityGrammar::Detail::RuleFile;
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

double SquareMetresOf(std::span<const Ring> area) {
    return CityGrammar::Detail::TwiceAreaToSquareMetres(CityGrammar::Detail::TwiceSignedArea(area));
}

double LotsSquareM(const Layout& layout) {
    double sum = 0.0;
    for (const Lot& lot : layout.mLots) {
        sum += SquareMetresOf(lot.mArea);
    }
    return sum;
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

std::vector<LogRecord> AsLogRecords(const std::vector<RecordingLogSink::Record>& records) {
    std::vector<LogRecord> all;
    for (const RecordingLogSink::Record& record : records) {
        all.push_back({.mLevel = record.mLevel,
                       .mSource = record.mSource,
                       .mMessage = record.mMessage,
                       .mTime = record.mTime});
    }
    return all;
}

// The lengths of the sides of a Footprint of four corners, the shorter first, in metres.
std::array<double, 2> SidesM(const Footprint& footprint) {
    const Ring& outline = footprint.mOutline;
    if (outline.size() != 4) {
        return {0.0, 0.0};
    }
    const double a = CityGrammar::Detail::DistanceM(outline[0], outline[1]);
    const double b = CityGrammar::Detail::DistanceM(outline[1], outline[2]);
    return {std::min(a, b), std::max(a, b)};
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
    double mostLostSquareM = 0.0;
    for (std::uint64_t seed = 0; seed < kSeeds; ++seed) {
        SCOPED_TRACE(std::format("{} Main Buildings, seed {}", asked, seed));
        Layout layout = PieceOf(seed, asked, &pool);
        const double beforeSquareM = LotsSquareM(layout);
        const SettlementSettings settings{.mSeed = seed, .mRegion = Region::North};
        RecordingLogSink sink;
        AddLotAmenities(layout, 0, Files(), settings, &sink);

        // No two Lots overlap, and together they keep their land, up to the rounding that joining
        // three Lots for a kindergarten closes.
        const double lostSquareM = std::abs(LotsSquareM(layout) - beforeSquareM);
        mostLostSquareM = std::max(mostLostSquareM, lostSquareM);
        EXPECT_LT(lostSquareM, 0.5);
        for (std::size_t i = 0; i < layout.mLots.size(); ++i) {
            const std::optional<std::uint32_t> partner = layout.mLots[i].mPartner;
            if (partner.has_value()) {
                ASSERT_LT(*partner, layout.mLots.size());
                EXPECT_EQ(layout.mLots[*partner].mPartner, std::optional<std::uint32_t>(i));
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
                // Its building, 30 m wide and 13 to 18 m deep.
                EXPECT_EQ(footprint.mPart, BuildingPart::MainBuilding);
                const std::array<double, 2> sidesM = SidesM(footprint);
                EXPECT_NEAR(sidesM[1], 30.0, 0.01);
                EXPECT_GE(sidesM[0], 13.0 - 0.01);
                EXPECT_LE(sidesM[0], 18.0 + 0.01);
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
    std::printf("%u Main Buildings: %zu kindergartens with their building, at most %.4f m2 of the "
                "Lots' land lost\n",
                asked, kindergartens, mostLostSquareM);
    for (const auto& [name, count] : due) {
        std::printf("%u Main Buildings: %s due %zu, left out %zu\n", asked, name.c_str(), count,
                    leftOut[name]);
        // Most find a place: those left out are on pieces too small for a quarter to hold them.
        EXPECT_LE(leftOut[name] * 4, count) << name;
    }
    EXPECT_EQ(kindergartens, due["kindergarten"] - leftOut["kindergarten"]);
}

INSTANTIATE_TEST_SUITE_P(MainBuildings, LotAmenitiesOnPieces,
                         testing::Range<std::size_t>(0, kAsked.size()),
                         [](const testing::TestParamInfo<std::size_t>& asked) {
                             return std::to_string(kAsked.at(asked.param));
                         });

// ---- Plans

namespace {

void WritePlan(const Layout& layout, const std::string& name) {
    const CityGrammar::PlanImage image =
        CityGrammar::RasterisePlan(CityGrammar::Detail::DrawLayout(layout), 1400);
    const Result<std::vector<std::uint8_t>> png = CityGrammar::EncodePng(image);
    ASSERT_TRUE(png.has_value());
    std::ofstream out(std::string(CITY_GRAMMAR_TEST_OUTPUT "/") + name, std::ios::binary);
    out.write(reinterpret_cast<const char*>(png->data()),
              static_cast<std::streamsize>(png->size()));
    EXPECT_TRUE(out.good());
}

} // namespace

TEST(LotAmenities, DrawsPlansOfFourVillageEdgesWithAndWithoutTheirAmenities) {
    ThreadPool pool(4);
    for (std::size_t i = 0; i < kAsked.size(); ++i) {
        const std::uint32_t asked = kAsked.at(i);
        // Pieces of 8 ha and more, so that each Plan shows rows of Lots.
        std::uint64_t seed = 0;
        const auto pieceSquareM = [](std::uint64_t index) {
            const StreetPiece piece = StreetPieces::RandomPiece(
                index, {.mLeastSquareM = 20'000.0, .mLargestSquareM = 150'000.0});
            return SquareMetresOf(std::span<const Ring>(&piece.mRing, 1));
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
            WritePlan(layout, std::format("lot-amenities-{}-{}.png", asked,
                                          amenities ? "after" : "before"));
        }
    }
}
