#include "Geometry/Grid.hpp"
#include "Geometry/Polygon.hpp"
#include "Geometry/Rings.hpp"
#include "Growth/Directions.hpp"
#include "Growth/PieceStreets.hpp"
#include "Layout/Layout.hpp"
#include "Layout/LayoutCheck.hpp"
#include "Lots/Lots.hpp"
#include "Placement/Amenities.hpp"
#include "Placement/DistrictPlacement.hpp"
#include "Placement/PhaseAmenities.hpp"
#include "Placement/Placement.hpp"
#include "Plan/DrawLayout.hpp"
#include "Rules/RuleFile.hpp"
#include "fakes/RecordingLogSink.hpp"
#include "unit/Growth/StreetPieces.hpp"
#include "unit/Rules/RuleFileChecks.hpp"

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
#include <utility>
#include <vector>

// The Amenities of a later Phase on pieces laid out at random with the streets of each District
// Kind that fills them, through the Lots and Placement steps, and Plans of whole Phases.

using CityGrammar::LogLevel;
using CityGrammar::LogRecord;
using CityGrammar::LogSource;
using CityGrammar::Region;
using CityGrammar::Result;
using CityGrammar::SettlementSettings;
using CityGrammar::ThreadPool;
using CityGrammar::Detail::AddPhaseAmenities;
using CityGrammar::Detail::AmenityKind;
using CityGrammar::Detail::Block;
using CityGrammar::Detail::CheckAmenities;
using CityGrammar::Detail::CheckLayout;
using CityGrammar::Detail::Describe;
using CityGrammar::Detail::GridPoint;
using CityGrammar::Detail::Layout;
using CityGrammar::Detail::LayoutMistake;
using CityGrammar::Detail::MissingAmenities;
using CityGrammar::Detail::MissingAmenity;
using CityGrammar::Detail::PhaseFacts;
using CityGrammar::Detail::PlacementSettings;
using CityGrammar::Detail::Ring;
using CityGrammar::Detail::Rings;
using CityGrammar::Detail::RuleFile;
using CityGrammar::Detail::StreetPiece;
using CityGrammar::Detail::TwiceAreaToSquareMetres;
using CityGrammar::Detail::TwiceSignedArea;
using CityGrammar::Testing::RecordingLogSink;
using StreetPieces::Kind;
using StreetPieces::kKinds;

namespace {

// How many random pieces the test lays out for each District Kind.
constexpr std::uint64_t kPieces = 100;

// The Main Buildings of the planned town that comes first.
constexpr std::uint32_t kFirstPhaseMainBuildings = 130;

double SquareMetresOf(std::span<const Ring> area) {
    return TwiceAreaToSquareMetres(TwiceSignedArea(area));
}

const std::vector<RuleFile>& Files() {
    static const std::vector<RuleFile> files = {
        RuleFileChecks::ReadBuiltInOfEra("Pre-industrial").value_or(RuleFile{}),
        RuleFileChecks::ReadBuiltInOfEra("Gründerzeit").value_or(RuleFile{}),
        RuleFileChecks::ReadBuiltInOfEra("Contemporary").value_or(RuleFile{})};
    return files;
}

const RuleFile& FileOfEra(std::string_view era) {
    return *std::ranges::find(Files(), era, &RuleFile::mEra);
}

// The Layout of `piece` with the streets of `kind`, as a second Phase of `asked` Main Buildings
// and `rank` after a planned town of kFirstPhaseMainBuildings, whose District is a strip along the
// first edge of the piece. The street of the first edge with one is a Main Street.
Layout PhaseOf(const Kind& kind, const StreetPiece& piece, std::uint64_t seed, std::uint32_t asked,
               std::string rank) {
    const CityGrammar::Detail::Direction longSide =
        CityGrammar::Detail::EdgeDirection(piece, CityGrammar::Detail::LongestEdge(piece.mRing));
    const CityGrammar::Detail::PieceStreets streets =
        StreetPieces::LayOut(kind, piece, longSide, seed);
    Layout layout = StreetPieces::LayoutOf(kind, piece, streets);
    layout.mPhases.front().mMainBuildingsAsked = asked;
    layout.mPhases.front().mRank = std::move(rank);
    layout.mPhases.insert(layout.mPhases.begin(),
                          {.mEra = "Pre-industrial",
                           .mRank = "small_town",
                           .mMainBuildingsAsked = kFirstPhaseMainBuildings});
    layout.mDistricts.front().mPhase = 1;
    // A strip 30 m deep outside the first edge of the piece, which it shares.
    const GridPoint& from = piece.mRing[0];
    const GridPoint& to = piece.mRing[1];
    const double share = 30.0 / CityGrammar::Detail::DistanceM(from, to);
    // To the right of the edge, outside the counter-clockwise piece.
    const GridPoint out{.mEast = std::llround(static_cast<double>(to.mNorth - from.mNorth) * share),
                        .mNorth = std::llround(static_cast<double>(from.mEast - to.mEast) * share)};
    Rings strip = {{from,
                    {.mEast = from.mEast + out.mEast, .mNorth = from.mNorth + out.mNorth},
                    {.mEast = to.mEast + out.mEast, .mNorth = to.mNorth + out.mNorth},
                    to}};
    CityGrammar::Detail::MakeCanonicalArea(strip);
    layout.mDistricts.push_back({.mOutline = std::move(strip),
                                 .mEra = "Pre-industrial",
                                 .mDistrictKind = "planned_town",
                                 .mPhase = 0});
    if (!layout.mStreets.empty()) {
        layout.mStreets.front().mIsMainStreet = true;
    }
    return layout;
}

double BlocksSquareM(const Layout& layout) {
    double sum = 0.0;
    for (const Block& block : layout.mBlocks) {
        sum += SquareMetresOf(block.mArea);
    }
    return sum;
}

// The records as the log hands them on, which refer to `records`, so they must not outlive it.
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

// The Settlement's settings and the facts of Phase 1 of `layout`.
SettlementSettings SettingsOf(std::uint64_t seed) {
    return {.mSeed = seed, .mRegion = Region::North};
}

PhaseFacts FactsOf(const Layout& layout) {
    const auto& phase = layout.mPhases[1];
    return {.mRank = phase.mRank,
            .mRegion = "north",
            .mMainBuildings = static_cast<double>(phase.mMainBuildingsAsked),
            .mSettlementMainBuildings =
                static_cast<double>(phase.mMainBuildingsAsked + kFirstPhaseMainBuildings)};
}

// Cuts the rest of the Blocks of `layout`'s District 0 into Lots and places them.
void LotsAndPlacement(Layout& layout, std::uint64_t seed, CityGrammar::Executor* executor) {
    const RuleFile& file = FileOfEra(layout.mDistricts.front().mEra);
    const PhaseFacts facts = FactsOf(layout);
    const Result<void> lots = CityGrammar::Detail::AddLots(layout, 0, file, seed, facts, executor);
    ASSERT_TRUE(lots.has_value()) << lots.error().mMessage;
    const PlacementSettings settings{
        .mSeed = seed, .mPhase = 1, .mPhaseFacts = facts, .mCentre = layout.mCentre};
    const Result<void> placed =
        CityGrammar::Detail::PlaceDistrict(layout, 0, Files(), settings, executor);
    ASSERT_TRUE(placed.has_value()) << placed.error().mMessage;
}

// Checks that CheckLayout finds no mistake in `layout` but Footprints that overlap, of which none
// stands on the Lot of an Amenity, and returns how many such pairs it found. The Lots and
// Placement steps make these on random pieces of `rows` and `tenements` with no Amenity at all:
// they are none of this ticket's, so they are counted, not failed.
std::size_t ExpectNoMistakeButOverlapsOfOrdinaryLots(const Layout& layout) {
    const auto onAmenityLot = [&layout](const CityGrammar::Detail::ElementIndex& element) {
        const auto& footprint = layout.mFootprints[element.mIndex];
        return layout.mLots[footprint.mLot].mAmenity.has_value();
    };
    std::size_t overlaps = 0;
    for (const LayoutMistake& mistake : CheckLayout(layout)) {
        if (mistake.mKind == LayoutMistake::Kind::BuildingsOverlap && mistake.mSecond.has_value() &&
            !onAmenityLot(mistake.mFirst) && !onAmenityLot(*mistake.mSecond)) {
            ++overlaps;
            continue;
        }
        ADD_FAILURE() << Describe(mistake);
    }
    return overlaps;
}

} // namespace

// The pieces of each District Kind are checked in parts, each a test of its own, so that CTest
// spreads them over all cores.
constexpr std::uint64_t kPartsOfAKind = 4;
static_assert(kPieces % kPartsOfAKind == 0);

class PhaseAmenitiesOnPieces : public testing::TestWithParam<std::size_t> {};

TEST_P(PhaseAmenitiesOnPieces, LaysOutTheAmenitiesOfRandomPiecesWithoutAMistake) {
    ThreadPool pool(4);
    StreetPieces::RandomPieceOptions options;
    options.mLeastSquareM = 100'000.0;
    options.mLargestSquareM = 600'000.0;
    const Kind& kind = kKinds.at(GetParam() / kPartsOfAKind);
    SCOPED_TRACE(kind.mName);
    std::map<std::string, std::size_t> due;
    std::map<std::string, std::size_t> leftOut;
    std::map<std::string, std::size_t> withoutBuilding;
    std::size_t checked = 0;
    std::size_t overlaps = 0;
    std::size_t overlapsWithout = 0;
    for (std::uint64_t index = GetParam() % kPartsOfAKind; index < kPieces;
         index += kPartsOfAKind) {
        SCOPED_TRACE(std::format("piece {}", index));
        const StreetPiece piece = StreetPieces::RandomPiece(index, options);
        const double pieceSquareM = SquareMetresOf(std::span<const Ring>(&piece.mRing, 1));
        // About 15 Main Buildings a hectare, of a middle-sized town or a big city.
        const auto asked = static_cast<std::uint32_t>(pieceSquareM / 10'000.0 * 15.0);
        Layout layout =
            PhaseOf(kind, piece, index, asked, index % 2 == 0 ? "middle_sized_town" : "big_city");
        const double blocksBeforeSquareM = BlocksSquareM(layout);
        RecordingLogSink sink;
        const SettlementSettings settings = SettingsOf(index);
        AddPhaseAmenities(layout, 1, Files(), settings, &sink);

        // The Blocks still cover the land they covered, to rounding.
        EXPECT_NEAR(BlocksSquareM(layout), blocksBeforeSquareM, blocksBeforeSquareM * 1e-5);
        // No more than a quarter of the land of the District Kind is taken.
        double takenSquareM = 0.0;
        for (const Block& block : layout.mBlocks) {
            if (block.mAmenity.has_value()) {
                takenSquareM += SquareMetresOf(block.mArea);
            }
        }
        EXPECT_LE(takenSquareM, CityGrammar::Detail::kAmenityLandShare *
                                        SquareMetresOf(layout.mDistricts.front().mOutline) +
                                    1.0);

        ASSERT_NO_FATAL_FAILURE(LotsAndPlacement(layout, index, &pool));
        overlaps += ExpectNoMistakeButOverlapsOfOrdinaryLots(layout);
        // The same piece without its Amenities, for the overlaps that the Lots and Placement
        // steps make there too.
        Layout without =
            PhaseOf(kind, piece, index, asked, index % 2 == 0 ? "middle_sized_town" : "big_city");
        ASSERT_NO_FATAL_FAILURE(LotsAndPlacement(without, index, &pool));
        overlapsWithout += ExpectNoMistakeButOverlapsOfOrdinaryLots(without);
        CityGrammar::Detail::WarnOfMissingAmenities(layout, Files(), settings, &sink);
        const std::vector<RecordingLogSink::Record> records = sink.Records();
        for (const RecordingLogSink::Record& record : records) {
            EXPECT_NE(record.mLevel, LogLevel::Error) << record.mMessage;
        }
        EXPECT_TRUE(CheckAmenities(layout, Files(), settings, AsLogRecords(records)).empty());
        for (const auto& amenity : CityGrammar::Detail::DueAmenities(layout, Files(), settings)) {
            if (amenity.mPhase == 1) {
                due[amenity.mDefinition->mName] += static_cast<std::size_t>(amenity.mCount);
            }
        }
        for (const MissingAmenity& missing : MissingAmenities(layout, Files(), settings)) {
            if (missing.mPhase == 1) {
                ++(missing.mWithoutBuilding ? withoutBuilding : leftOut)[missing.mName];
            }
        }
        ++checked;
    }
    EXPECT_EQ(checked, kPieces / kPartsOfAKind);
    std::printf("%s: %zu Footprints overlap on ordinary Lots, %zu without the Amenities\n",
                std::string(kind.mName).c_str(), overlaps, overlapsWithout);
    for (const auto& [name, count] : due) {
        std::printf("%s: %s due %zu, left out %zu, without its building %zu\n",
                    std::string(kind.mName).c_str(), name.c_str(), count, leftOut[name],
                    withoutBuilding[name]);
    }
}

INSTANTIATE_TEST_SUITE_P(Part, PhaseAmenitiesOnPieces,
                         testing::Range(std::size_t{0}, kKinds.size() * kPartsOfAKind));

// ---- Plans

namespace {

// Writes `layout` as a Plan to `name` in the tests' output folder.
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

TEST(PhaseAmenities, DrawsPlansOfAMiddleSizedTownAndABigCityWithAndWithoutTheirAmenities) {
    ThreadPool pool(4);
    struct PlanCase {
        std::uint32_t mAsked;
        std::string mRank;
        double mEastM;
        double mNorthM;
    };
    const std::array<PlanCase, 2> cases = {
        {{900, "middle_sized_town", 900.0, 800.0}, {1500, "big_city", 1200.0, 1000.0}}};
    for (const PlanCase& planCase : cases) {
        for (const std::uint64_t seed : {1ULL, 2ULL, 3ULL}) {
            SCOPED_TRACE(std::format("{} {}", planCase.mAsked, seed));
            const StreetPiece piece =
                StreetPieces::Rectangle(planCase.mEastM, planCase.mNorthM, 12.0);
            for (const bool amenities : {false, true}) {
                Layout layout = PhaseOf(kKinds[0], piece, seed, planCase.mAsked, planCase.mRank);
                const SettlementSettings settings = SettingsOf(seed);
                RecordingLogSink sink;
                if (amenities) {
                    AddPhaseAmenities(layout, 1, Files(), settings, &sink);
                }
                ASSERT_NO_FATAL_FAILURE(LotsAndPlacement(layout, seed, &pool));
                for (const LayoutMistake& mistake : CheckLayout(layout)) {
                    ADD_FAILURE() << Describe(mistake);
                }
                if (amenities) {
                    for (const MissingAmenity& missing :
                         MissingAmenities(layout, Files(), settings)) {
                        if (missing.mPhase != 1) {
                            continue;
                        }
                        std::printf("%u, seed %llu: %s\n", planCase.mAsked,
                                    static_cast<unsigned long long>(seed),
                                    CityGrammar::Detail::LeftOutMessage(missing).c_str());
                    }
                }
                WritePlan(layout, std::format("phase-amenities-{}-{}-{}.png", planCase.mAsked, seed,
                                              amenities ? "after" : "before"));
            }
        }
    }
}
