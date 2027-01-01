#include "Growth/PhasePark.hpp"

#include "Growth/FillLand.hpp"
#include "Growth/ParkAndAxis.hpp"
#include "Layout/Layout.hpp"
#include "unit/Growth/NewLands.hpp"
#include "unit/Growth/StreetPieces.hpp"

#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <optional>
#include <vector>

// The park of a Contemporary Phase chosen among the pieces of its land (#369): random lands of
// NewLands shared out for `apartments`, filled with the park and without it.

using CityGrammar::Detail::BeyondEdge;
using CityGrammar::Detail::ChoosePark;
using CityGrammar::Detail::FilledLand;
using CityGrammar::Detail::FilledPiece;
using CityGrammar::Detail::LandKey;
using CityGrammar::Detail::LandKind;
using CityGrammar::Detail::ParkKind;
using CityGrammar::Detail::ParkSideLand;
using CityGrammar::Detail::PhasePark;
using CityGrammar::Detail::SharedLand;
using CityGrammar::Detail::Street;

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

} // namespace
