#include "Growth/PhasePark.hpp"

#include "Geometry/Grid.hpp"
#include "Geometry/Polygon.hpp"
#include "Growth/FillLand.hpp"
#include "Growth/ParkAndAxis.hpp"
#include "Growth/Phases.hpp"
#include "Growth/StreetsValues.hpp"
#include "Layout/Layout.hpp"
#include "Rules/Evaluation.hpp"
#include "Rules/RuleFile.hpp"
#include "unit/Growth/NewLands.hpp"
#include "unit/Growth/StreetPieces.hpp"
#include "unit/Layout/ExampleLayout.hpp"
#include "unit/Rules/RuleFileChecks.hpp"

#include <CityGrammar/SettlementSettings.hpp>

#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <optional>
#include <string_view>
#include <utility>
#include <vector>

// The park of a Contemporary Phase chosen among the pieces of its land (#369): random lands of
// NewLands shared out for `apartments`, filled with the park and without it.

using CityGrammar::Rank;
using CityGrammar::Region;
using CityGrammar::Detail::BeyondEdge;
using CityGrammar::Detail::ChoosePark;
using CityGrammar::Detail::District;
using CityGrammar::Detail::DistrictKind;
using CityGrammar::Detail::FilledLand;
using CityGrammar::Detail::FilledPiece;
using CityGrammar::Detail::LandKey;
using CityGrammar::Detail::LandKind;
using CityGrammar::Detail::MetresToGu;
using CityGrammar::Detail::ParkBlockOf;
using CityGrammar::Detail::ParkKind;
using CityGrammar::Detail::ParkSideLand;
using CityGrammar::Detail::ParkWidthOf;
using CityGrammar::Detail::PhasePark;
using CityGrammar::Detail::Rings;
using CityGrammar::Detail::RuleFile;
using CityGrammar::Detail::SharedLand;
using CityGrammar::Detail::SignedSquareMetres;
using CityGrammar::Detail::Street;
using CityGrammar::Detail::ValueReader;
using ExampleLayout::AtM;
using ExampleLayout::RectangleM;

namespace {

// How many random lands the tests lay out.
constexpr std::uint64_t kLands = 60;

// The width of the park of `apartments`, in metres.
constexpr double kParkWidthM = 40.0;

const StreetPieces::Kind& Apartments() {
    return StreetPieces::kKinds[3];
}

// The key of random land `index`.
LandKey KeyOf(const NewLands::RandomLand& land, std::uint64_t index) {
    return {.mSeed = index, .mPhase = 1, .mCentre = land.mCentre, .mFirstPiece = 3};
}

// The streets of piece `piece` of `filled`.
std::vector<Street> StreetsOf(const FilledLand& filled, const FilledPiece& piece) {
    const auto first = filled.mStreets.begin() + static_cast<std::ptrdiff_t>(piece.mFirstStreet);
    return {first, first + static_cast<std::ptrdiff_t>(piece.mStreetCount)};
}

TEST(PhasePark, EveryPieceWithoutTheParkHasTheSameStreetsWithTheParkAndWithout) {
    const std::array<LandKind, 1> kinds = {NewLands::LandKindOf(Apartments(), 1.0)};
    const std::array<ParkKind, 1> parkKinds = {
        ParkKind{.mWidthM = kParkWidthM, .mValues = StreetPieces::CutValuesOf(Apartments())}};
    std::size_t parks = 0;
    std::size_t axes = 0;
    std::size_t compared = 0;
    for (std::uint64_t index = 0; index < kLands; ++index) {
        SCOPED_TRACE(index);
        const NewLands::RandomLand land = NewLands::MakeRandomLand(index);
        SharedLand withPark(land.mLand, kinds, KeyOf(land, index));
        SharedLand without(land.mLand, kinds, KeyOf(land, index));
        const std::array<ParkSideLand, 1> sides = {
            ParkSideLand{.mLand = &withPark, .mKindOf = {0}}};
        const std::optional<PhasePark> park = ChoosePark(sides, parkKinds, false);
        if (!park.has_value()) {
            continue;
        }
        ++parks;
        EXPECT_EQ(park->mSide, 0U);
        EXPECT_FALSE(park->mArea.empty());
        const FilledLand filledWith = withPark.Fill(park->mFill);
        const FilledLand filledWithout = without.Fill(std::nullopt);
        ASSERT_EQ(filledWith.mPieces.size(), filledWithout.mPieces.size());
        EXPECT_EQ(filledWith.mLandCuts, filledWithout.mLandCuts);
        for (std::size_t i = 0; i < filledWith.mPieces.size(); ++i) {
            if (i == park->mFill.mPiece) {
                continue;
            }
            EXPECT_EQ(StreetsOf(filledWith, filledWith.mPieces[i]),
                      StreetsOf(filledWithout, filledWithout.mPieces[i]))
                << "piece " << i;
            ++compared;
        }
        // The green axis, if there is one, ends on the street along the park, the first street
        // of the park's piece.
        const std::vector<Street> parkStreets =
            StreetsOf(filledWith, filledWith.mPieces[park->mFill.mPiece]);
        ASSERT_EQ(parkStreets.size(), park->mFill.mStreets.mStreets.size());
        if (const std::optional<std::size_t> axis = park->mFill.mStreets.mGreenAxis;
            axis.has_value()) {
            ++axes;
            const Street& green = parkStreets.at(*axis);
            const auto& along = parkStreets.front().mCentreLine;
            const bool ends = std::ranges::find(along, green.mCentreLine.front()) != along.end() ||
                              std::ranges::find(along, green.mCentreLine.back()) != along.end();
            EXPECT_TRUE(ends) << "the green axis ends on the street along the park";
        }
    }
    std::printf("%zu parks of %llu lands, %zu with a green axis, %zu other pieces compared\n",
                parks, static_cast<unsigned long long>(kLands), axes, compared);
    // Enough of each, so that the checks above ran.
    EXPECT_GE(parks * 2, kLands);
    EXPECT_GT(axes, 0U);
    EXPECT_GT(compared, parks);
}

TEST(PhasePark, AKindWithoutAWidthGetsNoParkAndTheFirstWidthCounts) {
    const std::array<LandKind, 1> kinds = {NewLands::LandKindOf(Apartments(), 1.0)};
    const NewLands::RandomLand land = NewLands::MakeRandomLand(0);
    SharedLand shared(land.mLand, kinds, KeyOf(land, 0));
    const std::array<ParkSideLand, 1> sides = {ParkSideLand{.mLand = &shared, .mKindOf = {0}}};
    const std::array<ParkKind, 1> none = {
        ParkKind{.mWidthM = std::nullopt, .mValues = StreetPieces::CutValuesOf(Apartments())}};
    EXPECT_FALSE(ChoosePark(sides, none, false).has_value());
    // A second kind with a width, whose land lies nowhere, still gives the Phase its width, but
    // only the pieces of a kind with a width can have the park.
    const std::array<ParkKind, 2> second = {
        none[0],
        ParkKind{.mWidthM = kParkWidthM, .mValues = StreetPieces::CutValuesOf(Apartments())}};
    EXPECT_FALSE(ChoosePark(sides, second, false).has_value());
}

TEST(PhasePark, LiesOnTheBorderWhereItCanButInAFirstPhaseNever) {
    const std::array<LandKind, 1> kinds = {NewLands::LandKindOf(Apartments(), 1.0)};
    const std::array<ParkKind, 1> parkKinds = {
        ParkKind{.mWidthM = kParkWidthM, .mValues = StreetPieces::CutValuesOf(Apartments())}};
    std::size_t onBorder = 0;
    std::size_t firstParks = 0;
    for (std::uint64_t index = 0; index < kLands; ++index) {
        SCOPED_TRACE(index);
        const NewLands::RandomLand land = NewLands::MakeRandomLand(index);
        SharedLand shared(land.mLand, kinds, KeyOf(land, index));
        const std::array<ParkSideLand, 1> sides = {ParkSideLand{.mLand = &shared, .mKindOf = {0}}};
        const auto beyond = [&shared](const PhasePark& park) {
            return shared.DistrictPieceOf(park.mFill.mPiece).mBeyondEachEdge.at(park.mEdge);
        };
        if (const std::optional<PhasePark> later = ChoosePark(sides, parkKinds, false);
            later.has_value()) {
            onBorder += beyond(*later) == BeyondEdge::OlderDistrict ? 1U : 0U;
            EXPECT_TRUE(beyond(*later) == BeyondEdge::OlderDistrict ||
                        beyond(*later) == BeyondEdge::OuterEdge);
        }
        // Where the border is the street round the square at the Centre, the park lies on the
        // outer edge.
        if (const std::optional<PhasePark> first = ChoosePark(sides, parkKinds, true);
            first.has_value()) {
            ++firstParks;
            EXPECT_EQ(beyond(*first), BeyondEdge::OuterEdge);
        }
    }
    std::printf("%zu parks on the border, %zu in a first Phase\n", onBorder, firstParks);
    EXPECT_GT(onBorder, 0U);
    EXPECT_GT(firstParks, 0U);
}

// The width of the park of District Kind `name` of the Contemporary Rule File that ships, in a
// Phase of `mainBuildings`.
std::optional<double> ShippedParkWidth(std::string_view name, double mainBuildings) {
    const std::optional<RuleFile> file = RuleFileChecks::ReadBuiltInOfEra("Contemporary");
    EXPECT_TRUE(file.has_value());
    if (!file.has_value()) {
        return std::nullopt;
    }
    const DistrictKind* kind = CityGrammar::Detail::DistrictKindNamed(*file, name);
    EXPECT_NE(kind, nullptr) << name;
    if (kind == nullptr) {
        return std::nullopt;
    }
    ValueReader reader(
        *file, CityGrammar::Detail::DistrictKindIndex(*file, *kind), 1,
        CityGrammar::Detail::EverywhereFacts(Rank::SmallTown, Region::North, mainBuildings, 530.0),
        {});
    return ParkWidthOf(*kind, reader);
}

TEST(ParkWidthOf, IsTheWidthOfTheParkLineWhenItsWhenHolds) {
    EXPECT_EQ(ShippedParkWidth("apartments", 100.0), std::optional<double>(40.0));
    EXPECT_EQ(ShippedParkWidth("inner_city", 100.0), std::optional<double>(40.0));
    EXPECT_EQ(ShippedParkWidth("apartments", 99.0), std::nullopt);
    // The village edge has no park of that kind.
    EXPECT_EQ(ShippedParkWidth("village_edge", 100.0), std::nullopt);
}

// A District from 0 to 200 m east and 0 to 200 m north, with a street along north 40 m, 12 m
// wide: the park's area from ParkAndAxis, south of it, is a Block of its own.
TEST(ParkBlockOf, IsThePieceOfItsDistrictThatSharesMostLandWithTheArea) {
    const std::vector<District> districts = {{.mOutline = {RectangleM(0, 0, 200, 200)}},
                                             {.mOutline = {RectangleM(200, 0, 400, 200)}}};
    const std::vector<Street> streets = {
        {.mCentreLine = {AtM(-50, 40), AtM(450, 40)}, .mHalfWidthGu = MetresToGu(6.0)}};
    const Rings area = {RectangleM(0, 0, 200, 34)};
    const auto park = ParkBlockOf(area, streets, districts, {});
    ASSERT_TRUE(park.has_value());
    ASSERT_TRUE(park->has_value());
    EXPECT_EQ((*park)->first, 0U);
    EXPECT_EQ(SignedSquareMetres((*park)->second), 200.0 * 34.0);
    // The Blocks of the green of its District are no part of it.
    const std::vector<std::pair<std::size_t, Rings>> green = {{0, {RectangleM(0, 0, 50, 34)}},
                                                              {1, {RectangleM(200, 0, 400, 34)}}};
    const auto withGreen = ParkBlockOf(area, streets, districts, green);
    ASSERT_TRUE(withGreen.has_value());
    ASSERT_TRUE(withGreen->has_value());
    EXPECT_EQ((*withGreen)->first, 0U);
    EXPECT_EQ(SignedSquareMetres((*withGreen)->second), 150.0 * 34.0);
    // Most of an area that lies across two Districts goes to the second.
    const Rings across = {RectangleM(150, 0, 400, 34)};
    const auto second = ParkBlockOf(across, streets, districts, {});
    ASSERT_TRUE(second.has_value());
    ASSERT_TRUE(second->has_value());
    EXPECT_EQ((*second)->first, 1U);
    EXPECT_EQ(SignedSquareMetres((*second)->second), 200.0 * 34.0);
}

TEST(ParkBlockOf, IsNoneWithoutAnAreaOrWhereItSharesNoLandWithADistrict) {
    const std::vector<District> districts = {{.mOutline = {RectangleM(0, 0, 200, 200)}}};
    const auto empty = ParkBlockOf({}, {}, districts, {});
    ASSERT_TRUE(empty.has_value());
    EXPECT_FALSE(empty->has_value());
    const auto outside = ParkBlockOf({RectangleM(300, 0, 400, 40)}, {}, districts, {});
    ASSERT_TRUE(outside.has_value());
    EXPECT_FALSE(outside->has_value());
}

} // namespace
