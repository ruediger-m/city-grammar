#include "Growth/CentreForms.hpp"

#include "Geometry/Grid.hpp"
#include "Geometry/Polygon.hpp"

#include <gtest/gtest.h>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <vector>

using CityGrammar::Detail::CentreForm;
using CityGrammar::Detail::CentreSketch;
using CityGrammar::Detail::DistanceM;
using CityGrammar::Detail::FindCentreForm;
using CityGrammar::Detail::GridPoint;
using CityGrammar::Detail::kBranchOffM;
using CityGrammar::Detail::kCrossingStreets;
using CityGrammar::Detail::kFieldRoadM;
using CityGrammar::Detail::kRoadLengthM;
using CityGrammar::Detail::MeetOnlyAtSharedPoints;
using CityGrammar::Detail::MetresToGu;
using CityGrammar::Detail::Path;
using CityGrammar::Detail::SketchCentre;
using CityGrammar::Detail::SketchedStreet;
using CityGrammar::Detail::StreetFrontM;

namespace {

GridPoint AtM(double eastM, double northM) {
    return {.mEast = MetresToGu(eastM), .mNorth = MetresToGu(northM)};
}

SketchedStreet StreetThrough(Path centreLine) {
    return {.mCentreLine = std::move(centreLine), .mBuiltPoints = 2};
}

double LengthM(const Path& line, std::size_t from, std::size_t to) {
    double lengthM = 0.0;
    for (std::size_t i = from + 1; i < to; ++i) {
        lengthM += DistanceM(line[i - 1], line[i]);
    }
    return lengthM;
}

} // namespace

TEST(CentreForms, AreFoundByTheirWords) {
    EXPECT_EQ(FindCentreForm("green"), CentreForm::Green);
    EXPECT_EQ(FindCentreForm("road"), CentreForm::Road);
    EXPECT_EQ(FindCentreForm("crossing"), CentreForm::Crossing);
    EXPECT_FALSE(FindCentreForm("market").has_value());
}

TEST(CentreForms, LetStreetsMeetOnlyWhereBothHoldThePoint) {
    // A crossing where both hold the point.
    EXPECT_TRUE(MeetOnlyAtSharedPoints(
        std::vector<SketchedStreet>{StreetThrough({AtM(-10, 0), AtM(0, 0), AtM(10, 0)}),
                                    StreetThrough({AtM(0, -10), AtM(0, 0), AtM(0, 10)})}));
    // A crossing where neither does.
    EXPECT_FALSE(MeetOnlyAtSharedPoints(std::vector<SketchedStreet>{
        StreetThrough({AtM(-10, 0), AtM(10, 0)}), StreetThrough({AtM(0, -10), AtM(0, 10)})}));
    // A street that ends at the side of another one, which doesn't hold the point.
    EXPECT_FALSE(MeetOnlyAtSharedPoints(std::vector<SketchedStreet>{
        StreetThrough({AtM(-10, 0), AtM(10, 0)}), StreetThrough({AtM(0, 0), AtM(0, 10)})}));
    // One that does.
    EXPECT_TRUE(MeetOnlyAtSharedPoints(
        std::vector<SketchedStreet>{StreetThrough({AtM(-10, 0), AtM(0, 0), AtM(10, 0)}),
                                    StreetThrough({AtM(0, 0), AtM(0, 10)})}));
    // A street that crosses itself.
    EXPECT_FALSE(MeetOnlyAtSharedPoints(std::vector<SketchedStreet>{
        StreetThrough({AtM(0, 0), AtM(10, 0), AtM(10, 10), AtM(5, 10), AtM(5, -5)})}));
}

TEST(CentreForms, CountTheFrontOnBothSidesOfABuiltStreetButOnOneAlongTheGreen) {
    CentreSketch sketch;
    sketch.mStreets.push_back(
        {.mCentreLine = {AtM(0, 0), AtM(30, 0), AtM(30, 40), AtM(30, 500)}, .mBuiltPoints = 3});
    sketch.mStreets.push_back({.mCentreLine = {AtM(0, 0), AtM(-20, 0), AtM(-500, 0)},
                               .mBuiltPoints = 2,
                               .mFrontSides = 1});
    EXPECT_DOUBLE_EQ(StreetFrontM(sketch), (2.0 * 70.0) + 20.0);
}

TEST(CentreForms, LetTwoMainStreetsOfACrossingMeetAtTheCentreAndTheOthersBranchOffFurtherOut) {
    for (std::uint64_t seed = 0; seed < 50; ++seed) {
        const CentreSketch sketch =
            SketchCentre(CentreForm::Crossing, {.mSeed = seed, .mFactor = 1.0});
        ASSERT_EQ(sketch.mStreets.size(), kCrossingStreets);
        EXPECT_EQ(sketch.mStreets[0].mCentreLine.front(), sketch.mCentre);
        EXPECT_EQ(sketch.mStreets[1].mCentreLine.front(), sketch.mCentre);
        const GridPoint& branch = sketch.mStreets[2].mCentreLine.front();
        const bool heldByFirstTwo = std::ranges::find(sketch.mStreets[0].mCentreLine, branch) !=
                                        sketch.mStreets[0].mCentreLine.end() ||
                                    std::ranges::find(sketch.mStreets[1].mCentreLine, branch) !=
                                        sketch.mStreets[1].mCentreLine.end();
        EXPECT_TRUE(heldByFirstTwo) << seed;
        EXPECT_NEAR(DistanceM(sketch.mCentre, branch), kBranchOffM, 3.0) << seed;
        EXPECT_FALSE(sketch.mChurchDirections.empty());
    }
}

TEST(CentreForms, BuildTheRoadAsLongAsItsSizeAndRunEachMainStreetOnIntoTheFields) {
    const CentreSketch sketch = SketchCentre(CentreForm::Road, {.mSeed = 4, .mFactor = 1.2});
    ASSERT_EQ(sketch.mStreets.size(), 2U);
    for (const SketchedStreet& street : sketch.mStreets) {
        EXPECT_EQ(street.mCentreLine.front(), sketch.mCentre);
        EXPECT_NEAR(LengthM(street.mCentreLine, 0, street.mBuiltPoints), kRoadLengthM * 1.2 / 2.0,
                    0.05);
        EXPECT_NEAR(LengthM(street.mCentreLine, street.mBuiltPoints - 1, street.mCentreLine.size()),
                    kFieldRoadM, 0.05);
    }
    EXPECT_NEAR(StreetFrontM(sketch), 2.0 * kRoadLengthM * 1.2, 0.1);
}
