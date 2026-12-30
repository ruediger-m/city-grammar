#include "Placement/LotPlace.hpp"

#include "Geometry/Grid.hpp"
#include "Layout/Layout.hpp"
#include "Layout/LotsFacts.hpp"
#include "Placement/LotFrame.hpp"
#include "Rules/Evaluation.hpp"
#include "Rules/Notation.hpp"
#include "Rules/RuleFile.hpp"
#include "unit/Placement/HandMadeLots.hpp"

#include <CityGrammar/Result.hpp>

#include <gtest/gtest.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <variant>

using CityGrammar::Result;
using CityGrammar::Detail::Block;
using CityGrammar::Detail::Evaluator;
using CityGrammar::Detail::FactValues;
using CityGrammar::Detail::FrameOfLot;
using CityGrammar::Detail::KeepChoicesOfLot;
using CityGrammar::Detail::KeptChoice;
using CityGrammar::Detail::Layout;
using CityGrammar::Detail::Lot;
using CityGrammar::Detail::LotFrame;
using CityGrammar::Detail::LotsFactsOfLot;
using CityGrammar::Detail::MetresToGu;
using CityGrammar::Detail::NumberInBlock;
using CityGrammar::Detail::NumberOrWord;
using CityGrammar::Detail::PhaseFacts;
using CityGrammar::Detail::Place;
using CityGrammar::Detail::PlaceOfLot;
using CityGrammar::Detail::ReadRuleFile;
using CityGrammar::Detail::RuleFile;
using CityGrammar::Detail::Street;
using HandMadeLots::AtM;
using HandMadeLots::LotsSpec;
using HandMadeLots::MakeLots;
using HandMadeLots::RectangleM;

namespace {

// Three Lots of Block 0, the first two a Pair, then a Lot of another Block, then one more of
// Block 0.
Layout TwoBlocks() {
    Layout layout = MakeLots(LotsSpec{.mCount = 3});
    layout.mBlocks.push_back(Block{.mDistrict = 0, .mArea = {RectangleM(100, 0, 120, 40)}});
    layout.mLots.push_back(Lot{.mBlock = 1, .mArea = {RectangleM(100, 0, 120, 40)}});
    layout.mLots.push_back(Lot{.mBlock = 0, .mArea = {RectangleM(54, 0, 72, 40)}});
    return layout;
}

// A Rule File with one Choice per Lot, `height`, which has a result only on a Main Street.
constexpr std::string_view kFile = R"(format = 1
era = "Test"

[town.choices]
height = { per = "lot", from = [{ when = "street.main", do = "50%: 1 | rest: 2" }] }

[town.placement]
storeys_at_most = 2
Lot = "Front"
)";

double Number(const FactValues& facts, std::string_view name) {
    return std::get<double>(facts.Get(name));
}

} // namespace

TEST(LotPlace, NumbersALotAmongTheLotsOfItsBlockInTheOrderOfTheLayout) {
    const Layout layout = TwoBlocks();
    constexpr std::array<std::size_t, 5> kNumbers = {0, 1, 2, 0, 3};
    for (std::uint32_t lot = 0; lot < kNumbers.size(); ++lot) {
        EXPECT_EQ(NumberInBlock(layout, lot), kNumbers[lot]) << lot;
    }
}

TEST(LotPlace, PlacesALotInItsPhaseDistrictAndBlockWithItsPartner) {
    const Layout layout = TwoBlocks();
    const Place paired = PlaceOfLot(layout, 1, 2);
    EXPECT_EQ(paired.mPhase, 2U);
    EXPECT_EQ(paired.mDistrict, 0U);
    EXPECT_EQ(paired.mBlock, 0U);
    EXPECT_EQ(paired.mLot, 1U);
    EXPECT_EQ(paired.mPartner, std::optional<std::size_t>(0));
    EXPECT_EQ(paired.mBuilding, 0U);
    EXPECT_EQ(paired.mPiece, 0U);
    const Place alone = PlaceOfLot(layout, 3, 0);
    EXPECT_EQ(alone.mBlock, 1U);
    EXPECT_EQ(alone.mLot, 0U);
    EXPECT_EQ(alone.mPartner, std::nullopt);
}

TEST(LotPlace, KeepsTheChoicesOfALotThatTheRuleFileStillHas) {
    const Result<RuleFile> file = ReadRuleFile(kFile);
    ASSERT_TRUE(file.has_value()) << file.error().mMessage;
    const Layout layout = TwoBlocks();
    const Place place = PlaceOfLot(layout, 0, 0);
    const auto keptBy = [&](const Lot& lot) {
        Evaluator evaluator(*file, 0, 42);
        KeepChoicesOfLot(evaluator, file->mDistrictKinds[0], lot, place);
        return evaluator.Kept(0, place);
    };
    Lot lot = layout.mLots[0];
    lot.mKeptChoices = {KeptChoice{.mChoice = "height", .mResult = 2.0}};
    EXPECT_EQ(keptBy(lot), NumberOrWord(2.0));
    // A result that `height` can't have, as after the Rule File changed, is rolled again.
    lot.mKeptChoices = {KeptChoice{.mChoice = "height", .mResult = 3.0}};
    EXPECT_EQ(keptBy(lot), std::nullopt);
    lot.mKeptChoices = {KeptChoice{.mChoice = "height", .mResult = std::string("2")}};
    EXPECT_EQ(keptBy(lot), std::nullopt);
    // And one of a Choice it no longer has is left.
    lot.mKeptChoices = {KeptChoice{.mChoice = "width", .mResult = 2.0}};
    EXPECT_EQ(keptBy(lot), std::nullopt);
}

// The Lot is 18 m wide and 40 m deep, its front on a Main Street 16 m wide, and a lane 4 m wide
// runs 2 m west of it, nearer its centroid than the front is.
TEST(LotPlace, TakesTheFactsOfALotAtTheMiddleOfItsFrontOrWithoutOneAtItsCentroid) {
    Layout layout = MakeLots(LotsSpec{.mCount = 1, .mMainStreet = true});
    layout.mStreets.push_back(Street{.mCentreLine = {AtM(-4, -20), AtM(-4, 80)},
                                     .mHalfWidthGu = MetresToGu(2.0),
                                     .mIsMainStreet = false});
    const std::optional<LotFrame> frame =
        FrameOfLot(layout.mLots[0].mArea.front(), std::array<std::size_t, 1>{0});
    ASSERT_TRUE(frame.has_value());
    const PhaseFacts phase{.mMainBuildings = 7.0};
    // 100 m south of the centroid, at (9, 20).
    const auto centre = AtM(9, -80);

    const FactValues framed = LotsFactsOfLot(layout, 0, frame, phase, centre);
    EXPECT_EQ(std::get<bool>(framed.Get("street.main")), true);
    EXPECT_DOUBLE_EQ(Number(framed, "street.width"), 16.0);
    EXPECT_DOUBLE_EQ(Number(framed, "centre.distance"), 100.0);
    EXPECT_DOUBLE_EQ(Number(framed, "phase.main_buildings"), 7.0);

    const FactValues unframed = LotsFactsOfLot(layout, 0, std::nullopt, phase, centre);
    EXPECT_EQ(std::get<bool>(unframed.Get("street.main")), false);
    EXPECT_DOUBLE_EQ(Number(unframed, "street.width"), 4.0);
    EXPECT_DOUBLE_EQ(Number(unframed, "centre.distance"), 100.0);

    // A Lot without land is measured at the Centre.
    layout.mLots[0].mArea.clear();
    const FactValues empty = LotsFactsOfLot(layout, 0, std::nullopt, phase, centre);
    EXPECT_DOUBLE_EQ(Number(empty, "centre.distance"), 0.0);
}
