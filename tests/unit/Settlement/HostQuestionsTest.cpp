// What a host asks the library, asked as a host asks it: this file includes public headers only.

#include "unit/Settlement/HostSettlements.hpp"

#include <CityGrammar/Plan.hpp>
#include <CityGrammar/Result.hpp>
#include <CityGrammar/RuleFiles.hpp>
#include <CityGrammar/Settlement.hpp>
#include <CityGrammar/Sliders.hpp>
#include <CityGrammar/WhatIsHere.hpp>

#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <iostream>
#include <limits>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <thread>
#include <tuple>
#include <utility>
#include <vector>

using CityGrammar::AboutBuilding;
using CityGrammar::AboutDistrict;
using CityGrammar::DescribeBuilding;
using CityGrammar::DescribeDistrict;
using CityGrammar::DescribeRuleFile;
using CityGrammar::ErrorCode;
using CityGrammar::FindWhatIsHere;
using CityGrammar::MoveSlider;
using CityGrammar::Point;
using CityGrammar::Result;
using CityGrammar::RuleFileContents;
using CityGrammar::RuleFileSlider;
using CityGrammar::RulePlace;
using CityGrammar::SetSliderBack;
using CityGrammar::Settlement;
using CityGrammar::SliderUnit;
using CityGrammar::WhatIsHere;
using HostSettlements::ShippedText;
using HostSettlements::ShippedTexts;

namespace {

constexpr std::string_view kEra = "Pre-industrial";

// Every building of `settlement` described with `texts`: a host learns how many there are by
// asking until the number names none. Each call reads every text, so a test that needs no places
// gives none, and one that needs them all gives only the text that has them.
std::vector<AboutBuilding> AllBuildings(const Settlement& settlement,
                                        std::span<const std::string_view> texts) {
    std::vector<AboutBuilding> all;
    for (std::uint32_t i = 0;; ++i) {
        Result<AboutBuilding> about = DescribeBuilding(settlement, i, texts);
        if (!about.has_value()) {
            EXPECT_EQ(about.error().mCode, ErrorCode::OutOfRange) << about.error().mMessage;
            break;
        }
        all.push_back(std::move(about).value());
    }
    return all;
}

// The lines of `text`, without their line ends.
std::vector<std::string> LinesOf(std::string_view text) {
    std::vector<std::string> lines;
    std::size_t start = 0;
    while (start <= text.size()) {
        const std::size_t end = std::min(text.find('\n', start), text.size());
        lines.emplace_back(text.substr(start, end - start));
        start = end + 1;
    }
    return lines;
}

// The rest of line `place.mLine` of `lines` from column `place.mColumn`, counted in characters of
// UTF-8, or empty when there is no such line.
std::string FromColumn(const std::vector<std::string>& lines, const RulePlace& place) {
    if (place.mLine < 1 || static_cast<std::size_t>(place.mLine) > lines.size()) {
        return {};
    }
    const std::string& line = lines[static_cast<std::size_t>(place.mLine) - 1];
    std::size_t byte = 0;
    for (std::int32_t character = 1; character < place.mColumn && byte < line.size(); ++character) {
        ++byte;
        while (byte < line.size() && (static_cast<unsigned char>(line[byte]) & 0xC0U) == 0x80U) {
            ++byte;
        }
    }
    return line.substr(byte);
}

// The value at `place`: the rest of a text in quotes, which the place may point into or at the
// quote of, or else the rest of the line.
std::string ValueAt(const std::vector<std::string>& lines, const RulePlace& place) {
    std::string rest = FromColumn(lines, place);
    if (rest.starts_with('"')) {
        rest.erase(0, 1);
    }
    return rest.substr(0, rest.find('"'));
}

// The nearest table above line `line` of `lines`, or at it, such as "[village.placement]".
std::string TableAbove(const std::vector<std::string>& lines, std::int32_t line) {
    for (auto at = static_cast<std::size_t>(line); at >= 1 && at <= lines.size(); --at) {
        if (lines[at - 1].starts_with('[')) {
            return lines[at - 1].substr(0, lines[at - 1].find(']') + 1);
        }
    }
    return {};
}

// The key at the start of the nearest line above line `line` of `lines`, or at it, that starts
// with one, such as "storeys" for a case of `storeys = [`.
std::string KeyAbove(const std::vector<std::string>& lines, std::int32_t line) {
    for (auto at = static_cast<std::size_t>(line); at >= 1 && at <= lines.size(); --at) {
        const std::string& text = lines[at - 1];
        const std::size_t end = text.find_first_not_of(
            "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_");
        if (end != 0 && end != std::string::npos && !text.starts_with('[')) {
            return text.substr(0, end);
        }
    }
    return {};
}

// The Shape that places a building of `about`'s part and Amenity in the Pre-industrial Rule File.
std::string_view ShapeOf(const AboutBuilding& about) {
    if (about.mAmenity == "church") {
        return "Church";
    }
    if (about.mPart == "side_wing") {
        return "SideWing";
    }
    if (about.mPart == "rear_building") {
        return "RearBuilding";
    }
    if (about.mPart == "shed") {
        return "Shed";
    }
    return "Front";
}

// Ten buildings of `buildings`: the first church, barn, side wing and shed, and then others spread
// over the list.
std::vector<std::uint32_t> TenBuildings(const std::vector<AboutBuilding>& buildings) {
    std::vector<std::uint32_t> picked;
    const auto pick = [&](auto isWanted) {
        for (std::uint32_t i = 0; i < buildings.size(); ++i) {
            if (isWanted(buildings[i]) && std::ranges::find(picked, i) == picked.end()) {
                picked.push_back(i);
                return;
            }
        }
    };
    pick([](const AboutBuilding& about) { return about.mAmenity == "church"; });
    pick([](const AboutBuilding& about) { return about.mPart == "rear_building"; });
    pick([](const AboutBuilding& about) { return about.mPart == "side_wing"; });
    pick([](const AboutBuilding& about) { return about.mPart == "shed"; });
    for (std::size_t step = 0; picked.size() < 10 && step < buildings.size(); ++step) {
        const auto i = static_cast<std::uint32_t>((step * 37) % buildings.size());
        if (std::ranges::find(picked, i) == picked.end()) {
            picked.push_back(i);
        }
    }
    return picked;
}

// Whether a ray to the east from `point` crosses the sides of `ring` an odd number of times, or
// `point` is one of its corners.
bool RingHolds(const std::vector<Point>& ring, const Point& point) {
    bool inside = false;
    for (std::size_t i = 0, j = ring.size() - 1; i < ring.size(); j = i++) {
        const Point& a = ring[i];
        const Point& b = ring[j];
        if (a == point) {
            return true;
        }
        if ((a.mNorth > point.mNorth) != (b.mNorth > point.mNorth) &&
            point.mEast < a.mEast + ((point.mNorth - a.mNorth) * (b.mEast - a.mEast) /
                                     (b.mNorth - a.mNorth))) {
            inside = !inside;
        }
    }
    return inside;
}

// The middle of the corners of `ring`.
Point MiddleOf(const std::vector<Point>& ring) {
    Point sum;
    for (const Point& point : ring) {
        sum.mEast += point.mEast;
        sum.mNorth += point.mNorth;
    }
    const auto count = static_cast<double>(ring.size());
    return {.mEast = sum.mEast / count, .mNorth = sum.mNorth / count};
}

// The text of the Pre-industrial Rule File with `from` replaced by `to`, once. Fails the test when
// it doesn't hold `from`.
std::string Replaced(std::string_view from, std::string_view to) {
    std::string text(ShippedText(kEra));
    const std::size_t at = text.find(from);
    EXPECT_NE(at, std::string::npos) << from;
    if (at != std::string::npos) {
        text.replace(at, from.size(), to);
    }
    return text;
}

// The Pre-industrial Rule File that ships, alone.
std::vector<std::string_view> OnlyPreIndustrial() {
    return {ShippedText(kEra)};
}

// The texts that ship, with that of the Pre-industrial Rule File replaced by `preIndustrial`.
std::vector<std::string_view> WithPreIndustrial(std::string_view preIndustrial) {
    std::vector<std::string_view> texts = ShippedTexts();
    for (std::string_view& text : texts) {
        if (text == ShippedText(kEra)) {
            text = preIndustrial;
        }
    }
    return texts;
}

// The place of `text` among the texts that ship.
std::uint32_t PlaceOf(std::string_view text) {
    const std::vector<std::string_view>& texts = ShippedTexts();
    return static_cast<std::uint32_t>(std::ranges::find(texts, text) - texts.begin());
}

} // namespace

// ---- What is here

TEST(HostQuestions, FindsTheBuildingAtTheMiddleOfAMainBuildingAndItsDistrict) {
    ASSERT_TRUE(HostSettlements::Village());
    const Settlement& village = *HostSettlements::Village();
    const std::vector<AboutBuilding> buildings = AllBuildings(village, {});
    std::size_t checked = 0;
    for (std::uint32_t i = 0; i < buildings.size(); ++i) {
        const AboutBuilding& about = buildings[i];
        const Point middle = MiddleOf(about.mOutline);
        if (about.mPart != "main_building" || !RingHolds(about.mOutline, middle)) {
            continue;
        }
        const WhatIsHere here = FindWhatIsHere(village, middle);
        if (here.mBuilding != i) {
            continue; // a building that overlaps this one, such as a bay, with a lower number
        }
        EXPECT_EQ(here.mMainBuilding, i);
        EXPECT_TRUE(here.mLot.has_value());
        EXPECT_TRUE(here.mBlock.has_value());
        EXPECT_EQ(here.mDistrict, 0U);
        EXPECT_FALSE(here.mOpenLand.has_value());
        EXPECT_FALSE(here.mStreet.has_value());
        ++checked;
    }
    EXPECT_GT(checked, 60U);
}

TEST(HostQuestions, FindsNothingOutsideEverythingTooFarForTheGridAndAtAPointThatIsNotFinite) {
    ASSERT_TRUE(HostSettlements::Village());
    const Settlement& village = *HostSettlements::Village();
    constexpr double kNaN = std::numeric_limits<double>::quiet_NaN();
    constexpr double kInfinity = std::numeric_limits<double>::infinity();
    for (const Point point :
         {Point{.mEast = 50'000.0, .mNorth = 0.0}, Point{.mEast = 2.0e6, .mNorth = 0.0},
          Point{.mEast = 0.0, .mNorth = -2.0e6}, Point{.mEast = 1.0e300, .mNorth = 1.0e300},
          Point{.mEast = kNaN, .mNorth = 0.0}, Point{.mEast = 0.0, .mNorth = kNaN},
          Point{.mEast = kInfinity, .mNorth = 0.0}, Point{.mEast = 0.0, .mNorth = -kInfinity}}) {
        EXPECT_EQ(FindWhatIsHere(village, point), WhatIsHere{})
            << point.mEast << ", " << point.mNorth;
    }
}

// ---- About a building and a District

TEST(HostQuestions, LeadsTenBuildingsOfEachToTheTextThatPlacedThem) {
    const std::vector<std::string> lines = LinesOf(ShippedText(kEra));
    const std::uint32_t file = PlaceOf(ShippedText(kEra));
    for (const auto& [name, settlement, table] :
         {std::tuple("village", HostSettlements::Village(), "[village.placement]"),
          std::tuple("grown_town", HostSettlements::GrownTown(), "[grown_town.placement]")}) {
        SCOPED_TRACE(name);
        ASSERT_TRUE(settlement);
        const std::vector<AboutBuilding> buildings = AllBuildings(*settlement, {});
        const std::vector<std::uint32_t> ten = TenBuildings(buildings);
        ASSERT_EQ(ten.size(), 10U);
        std::array<std::size_t, 4> kinds{};
        for (const std::uint32_t i : ten) {
            const Result<AboutBuilding> described =
                DescribeBuilding(*settlement, i, ShippedTexts());
            ASSERT_TRUE(described.has_value()) << described.error().mMessage;
            const AboutBuilding& about = *described;
            SCOPED_TRACE(testing::Message() << "building " << i << ", " << about.mPart);
            EXPECT_EQ(about.mEra, kEra);
            EXPECT_EQ(about.mDistrictKind, name);
            EXPECT_EQ(about.mPhase, 0U);
            EXPECT_EQ(about.mRoof, "gabled");
            EXPECT_GE(about.mStoreys, 1);
            EXPECT_GE(about.mOutline.size(), 3U);
            ASSERT_TRUE(about.mPlacedBy.has_value());
            ASSERT_TRUE(about.mStoreysFrom.has_value());
            EXPECT_EQ(about.mPlacedBy->mRuleFile, file);
            EXPECT_EQ(about.mStoreysFrom->mRuleFile, file);
            EXPECT_EQ(TableAbove(lines, about.mPlacedBy->mLine), table);
            EXPECT_NE(ValueAt(lines, *about.mPlacedBy).find(ShapeOf(about)), std::string::npos)
                << ValueAt(lines, *about.mPlacedBy);
            EXPECT_EQ(TableAbove(lines, about.mStoreysFrom->mLine), table);
            // A shed gets its storeys from the rule that placed it.
            if (about.mStoreysFrom != about.mPlacedBy) {
                EXPECT_EQ(KeyAbove(lines, about.mStoreysFrom->mLine), "storeys");
            }
            kinds[0] += about.mAmenity == "church" ? 1U : 0U;
            kinds[1] += about.mPart == "rear_building" ? 1U : 0U;
            kinds[2] += about.mPart == "side_wing" ? 1U : 0U;
            kinds[3] += about.mPart == "main_building" && !about.mAmenity ? 1U : 0U;
        }
        EXPECT_EQ(kinds[0], 1U) << "a church";
        EXPECT_GE(kinds[1], 1U) << "a barn";
        EXPECT_GE(kinds[2], 1U) << "a side wing";
        EXPECT_GE(kinds[3], 1U) << "a house";
    }
}

TEST(HostQuestions, LeadsABuildingOfAPlannedTownToTheRuleItTookOverWithBasedOn) {
    ASSERT_TRUE(HostSettlements::PlannedTown());
    const std::vector<std::string> lines = LinesOf(ShippedText(kEra));
    const std::vector<AboutBuilding> buildings = AllBuildings(*HostSettlements::PlannedTown(), {});
    const auto found = std::ranges::find_if(buildings, [](const AboutBuilding& about) {
        return about.mPart == "main_building" && !about.mAmenity;
    });
    ASSERT_NE(found, buildings.end());
    const Result<AboutBuilding> house =
        DescribeBuilding(*HostSettlements::PlannedTown(),
                         static_cast<std::uint32_t>(found - buildings.begin()), ShippedTexts());
    ASSERT_TRUE(house.has_value()) << house.error().mMessage;
    EXPECT_EQ(house->mDistrictKind, "planned_town");
    ASSERT_TRUE(house->mPlacedBy.has_value());
    EXPECT_EQ(TableAbove(lines, house->mPlacedBy->mLine), "[grown_town.placement]");
    EXPECT_NE(ValueAt(lines, *house->mPlacedBy).find("Front"), std::string::npos);
    // Its storeys come from a rule of their own, which it took over too.
    ASSERT_TRUE(house->mStoreysFrom.has_value());
    EXPECT_NE(house->mStoreysFrom, house->mPlacedBy);
    EXPECT_EQ(TableAbove(lines, house->mStoreysFrom->mLine), "[grown_town.placement]");
    EXPECT_EQ(KeyAbove(lines, house->mStoreysFrom->mLine), "storeys");
}

TEST(HostQuestions, GivesTheWordsOfARuleFileForPartRoofAndAmenity) {
    ASSERT_TRUE(HostSettlements::GrownTown());
    const std::vector<AboutBuilding> buildings = AllBuildings(*HostSettlements::GrownTown(), {});
    std::vector<std::string> amenities;
    for (const AboutBuilding& about : buildings) {
        EXPECT_TRUE(about.mPart == "main_building" || about.mPart == "side_wing" ||
                    about.mPart == "rear_building" || about.mPart == "shed" ||
                    about.mPart == "garage" || about.mPart == "bay")
            << about.mPart;
        if (about.mAmenity && std::ranges::find(amenities, *about.mAmenity) == amenities.end()) {
            amenities.push_back(*about.mAmenity);
        }
    }
    std::ranges::sort(amenities);
    EXPECT_EQ(amenities, (std::vector<std::string>{"church", "town_hall"}));
}

TEST(HostQuestions, MovesEveryPlaceDownOneLineWithALineAddedAtTheTop) {
    ASSERT_TRUE(HostSettlements::GrownTown());
    const Settlement& town = *HostSettlements::GrownTown();
    const std::string moved = "# A line added at the top.\n" + std::string(ShippedText(kEra));
    const std::vector<std::string_view> movedTexts = {moved};
    const std::vector<AboutBuilding> before = AllBuildings(town, OnlyPreIndustrial());
    const std::vector<AboutBuilding> after = AllBuildings(town, movedTexts);
    ASSERT_EQ(after.size(), before.size());
    ASSERT_GT(before.size(), 100U);
    for (std::size_t i = 0; i < before.size(); ++i) {
        for (const auto& [from, to] : {std::pair(before[i].mPlacedBy, after[i].mPlacedBy),
                                       std::pair(before[i].mStoreysFrom, after[i].mStoreysFrom)}) {
            ASSERT_TRUE(from && to) << "building " << i;
            EXPECT_EQ(to->mRuleFile, from->mRuleFile);
            EXPECT_EQ(to->mLine, from->mLine + 1);
            EXPECT_EQ(to->mColumn, from->mColumn);
        }
    }
    const Result<AboutDistrict> district = DescribeDistrict(town, 0, OnlyPreIndustrial());
    const Result<AboutDistrict> movedDistrict = DescribeDistrict(town, 0, movedTexts);
    ASSERT_TRUE(district.has_value() && movedDistrict.has_value());
    for (const auto& [from, to] : {std::pair(district->mStreets, movedDistrict->mStreets),
                                   std::pair(district->mLots, movedDistrict->mLots)}) {
        ASSERT_TRUE(from && to);
        EXPECT_EQ(to->mLine, from->mLine + 1);
        EXPECT_EQ(to->mColumn, from->mColumn);
    }
}

TEST(HostQuestions, GivesNoPlaceForADeletedRuleAndAnswersTheRest) {
    ASSERT_TRUE(HostSettlements::Village());
    const Settlement& village = *HostSettlements::Village();
    // ShedRow placed the sheds of the gardens. Without it the gardens are green to their end.
    std::string deleted =
        Replaced("ShedRow = \"across from house_side { rest: Green | 7: Shed }\"\n", "");
    const std::size_t garden = deleted.find("5.5: ShedRow");
    ASSERT_NE(garden, std::string::npos);
    deleted.replace(garden, 12, "5.5: Green");
    const std::vector<AboutBuilding> before = AllBuildings(village, OnlyPreIndustrial());
    const std::vector<AboutBuilding> after =
        AllBuildings(village, std::vector<std::string_view>{deleted});
    ASSERT_EQ(after.size(), before.size());
    std::size_t sheds = 0;
    for (std::size_t i = 0; i < before.size(); ++i) {
        SCOPED_TRACE(testing::Message() << "building " << i << ", " << before[i].mPart);
        EXPECT_EQ(after[i].mPart, before[i].mPart);
        EXPECT_EQ(after[i].mStoreys, before[i].mStoreys);
        EXPECT_EQ(after[i].mOutline, before[i].mOutline);
        if (before[i].mPart == "shed") {
            // A shed gets its storeys from the rule that placed it too.
            EXPECT_FALSE(after[i].mPlacedBy.has_value());
            EXPECT_EQ(after[i].mStoreysFrom.has_value(),
                      before[i].mStoreysFrom != before[i].mPlacedBy);
            ++sheds;
        } else {
            ASSERT_TRUE(before[i].mPlacedBy.has_value());
            ASSERT_TRUE(after[i].mPlacedBy.has_value());
            ASSERT_TRUE(after[i].mStoreysFrom.has_value());
            // Every line after the one deleted moved up.
            EXPECT_LE(after[i].mPlacedBy->mLine, before[i].mPlacedBy->mLine);
        }
    }
    EXPECT_GT(sheds, 0U);
}

TEST(HostQuestions, DescribesADistrictWithItsOutlineAndTechniques) {
    ASSERT_TRUE(HostSettlements::Village());
    const Settlement& village = *HostSettlements::Village();
    const std::vector<std::string> lines = LinesOf(ShippedText(kEra));
    const Result<AboutDistrict> about = DescribeDistrict(village, 0, ShippedTexts());
    ASSERT_TRUE(about.has_value()) << about.error().mMessage;
    EXPECT_EQ(about->mDistrictKind, "village");
    EXPECT_EQ(about->mEra, kEra);
    EXPECT_EQ(about->mPhase, 0U);
    ASSERT_FALSE(about->mOutline.empty());
    EXPECT_GE(about->mOutline.front().size(), 3U);
    // The middle of the outline lies in the District, as a host finds it by a click.
    EXPECT_EQ(FindWhatIsHere(village, MiddleOf(about->mOutline.front())).mDistrict, 0U);
    ASSERT_TRUE(about->mStreets && about->mLots);
    EXPECT_EQ(TableAbove(lines, about->mStreets->mLine), "[village.streets]");
    EXPECT_EQ(ValueAt(lines, *about->mStreets), "grown_lanes");
    EXPECT_EQ(TableAbove(lines, about->mLots->mLine), "[village.lots]");
    EXPECT_EQ(ValueAt(lines, *about->mLots), "nearest_front");
}

TEST(HostQuestions, AnswersTheSameFromSeveralThreadsAtOnce) {
    ASSERT_TRUE(HostSettlements::GrownTown());
    const Settlement& town = *HostSettlements::GrownTown();
    const std::vector<std::string_view> texts = OnlyPreIndustrial();
    const std::vector<AboutBuilding> expected = AllBuildings(town, texts);
    const Result<AboutDistrict> district = DescribeDistrict(town, 0, texts);
    ASSERT_TRUE(district.has_value());
    const std::string_view text = ShippedTexts().front();
    const Result<RuleFileContents> contents = DescribeRuleFile(text);
    ASSERT_TRUE(contents.has_value());
    ASSERT_FALSE(contents->mSliders.empty());
    const RuleFileSlider& slider = contents->mSliders.front();
    const Result<std::string> moved = MoveSlider(text, slider.mName, slider.mMax);
    ASSERT_TRUE(moved.has_value());
    std::array<std::size_t, 4> mismatches{};
    std::vector<std::thread> threads;
    for (std::size_t t = 0; t < mismatches.size(); ++t) {
        threads.emplace_back([&, t] {
            for (std::size_t i = t; i < expected.size(); i += mismatches.size()) {
                const auto building = static_cast<std::uint32_t>(i);
                const Result<AboutBuilding> about = DescribeBuilding(town, building, texts);
                const WhatIsHere here = FindWhatIsHere(town, expected[i].mOutline.front());
                const Result<AboutDistrict> aboutDistrict = DescribeDistrict(town, 0, texts);
                const Result<RuleFileContents> described = DescribeRuleFile(text);
                const Result<std::string> movedAgain = MoveSlider(text, slider.mName, slider.mMax);
                const Result<std::string> setBack = SetSliderBack(*moved, slider.mName);
                mismatches[t] += !about.has_value() || *about != expected[i] ? 1U : 0U;
                mismatches[t] += here.mBuilding.has_value() ? 0U : 1U;
                mismatches[t] +=
                    !aboutDistrict.has_value() || *aboutDistrict != *district ? 1U : 0U;
                mismatches[t] += !described.has_value() || *described != *contents ? 1U : 0U;
                mismatches[t] += !movedAgain.has_value() || *movedAgain != *moved ? 1U : 0U;
                mismatches[t] += !setBack.has_value() || *setBack != text ? 1U : 0U;
            }
        });
    }
    for (std::thread& thread : threads) {
        thread.join();
    }
    EXPECT_EQ(mismatches, (std::array<std::size_t, 4>{}));
}

TEST(HostQuestions, SaysHowLongItTakesToDescribeABuildingWithThreeRuleFiles) {
    ASSERT_TRUE(HostSettlements::GrownTown());
    const Settlement& town = *HostSettlements::GrownTown();
    ASSERT_EQ(ShippedTexts().size(), 3U);
    std::chrono::steady_clock::duration shortest = std::chrono::hours(1);
    for (int i = 0; i < 20; ++i) {
        const auto start = std::chrono::steady_clock::now();
        const Result<AboutBuilding> about = DescribeBuilding(town, 0, ShippedTexts());
        const auto took = std::chrono::steady_clock::now() - start;
        ASSERT_TRUE(about.has_value());
        shortest = std::min(shortest, took);
    }
    std::cout << "DescribeBuilding with three Rule Files: "
              << std::chrono::duration<double, std::milli>(shortest).count() << " ms\n";
}

// ---- Mistakes

TEST(HostQuestions, SaysWhichTextHasAMistakeWithItsLineColumnAndKeyPath) {
    ASSERT_TRUE(HostSettlements::Village());
    const Settlement& village = *HostSettlements::Village();
    // The number itself goes into a comment, because tuning changes it.
    const std::string broken =
        Replaced("main_buildings_per_100_m = ", "main_buildings_per_100_m = \"many\" # ");
    const std::vector<std::string_view> texts = WithPreIndustrial(broken);
    const std::uint32_t file = PlaceOf(ShippedText(kEra));
    const Result<AboutBuilding> building = DescribeBuilding(village, 0, texts);
    const Result<AboutDistrict> district = DescribeDistrict(village, 0, texts);
    const Result<RuleFileContents> contents = DescribeRuleFile(broken);
    ASSERT_FALSE(building.has_value());
    ASSERT_FALSE(district.has_value());
    ASSERT_FALSE(contents.has_value());
    for (const CityGrammar::Error& error : {building.error(), district.error()}) {
        EXPECT_EQ(error.mCode, ErrorCode::RuleFileInvalid);
        EXPECT_TRUE(error.mMessage.starts_with("Rule File " + std::to_string(file) + ": "))
            << error.mMessage;
        EXPECT_EQ(error.mKeyPath, contents.error().mKeyPath);
        EXPECT_EQ(error.mLine, contents.error().mLine);
        EXPECT_EQ(error.mColumn, contents.error().mColumn);
    }
    EXPECT_EQ(contents.error().mCode, ErrorCode::RuleFileInvalid);
    EXPECT_EQ(contents.error().mKeyPath, "village.main_buildings_per_100_m");
    const std::vector<std::string> lines = LinesOf(broken);
    ASSERT_GE(contents.error().mLine, 1);
    EXPECT_TRUE(lines[static_cast<std::size_t>(contents.error().mLine) - 1].starts_with(
        "main_buildings_per_100_m"));
    EXPECT_GT(contents.error().mColumn, 0);
    for (const Result<std::string>& slider :
         {MoveSlider(broken, "junctions", 60.0), SetSliderBack(broken, "junctions")}) {
        ASSERT_FALSE(slider.has_value());
        EXPECT_EQ(slider.error().mCode, ErrorCode::RuleFileInvalid);
        EXPECT_EQ(slider.error().mLine, contents.error().mLine);
    }
}

TEST(HostQuestions, GivesOutOfRangeForANumberThatNamesNoBuildingOrDistrict) {
    ASSERT_TRUE(HostSettlements::Village());
    const Settlement& village = *HostSettlements::Village();
    const auto count = static_cast<std::uint32_t>(AllBuildings(village, {}).size());
    for (const std::uint32_t building :
         {count, count + 1, std::numeric_limits<std::uint32_t>::max()}) {
        const Result<AboutBuilding> about = DescribeBuilding(village, building, ShippedTexts());
        ASSERT_FALSE(about.has_value());
        EXPECT_EQ(about.error().mCode, ErrorCode::OutOfRange);
        EXPECT_NE(about.error().mMessage.find(std::to_string(building)), std::string::npos)
            << about.error().mMessage;
    }
    for (const std::uint32_t district : {1U, std::numeric_limits<std::uint32_t>::max()}) {
        const Result<AboutDistrict> about = DescribeDistrict(village, district, ShippedTexts());
        ASSERT_FALSE(about.has_value());
        EXPECT_EQ(about.error().mCode, ErrorCode::OutOfRange);
    }
}

TEST(HostQuestions, AnswersWithoutPlacesWhenNoTextIsGiven) {
    ASSERT_TRUE(HostSettlements::Village());
    const Result<AboutBuilding> about = DescribeBuilding(*HostSettlements::Village(), 0, {});
    ASSERT_TRUE(about.has_value());
    EXPECT_EQ(about->mEra, kEra);
    EXPECT_FALSE(about->mPlacedBy.has_value());
    EXPECT_FALSE(about->mStoreysFrom.has_value());
}

// ---- What a Rule File has, and Sliders

namespace {

struct ExpectedSlider {
    std::string_view mName;
    std::vector<std::string> mDistrictKinds;
};

struct ExpectedFile {
    std::string_view mEra;
    std::vector<std::string> mDistrictKinds;
    std::vector<ExpectedSlider> mSliders;
};

// The Sliders of the Rule Files that ship, and the District Kinds whose rules name them, as the
// files say. green_village takes the streets and the choice `joined` of village over with
// `based_on`, so it uses its Sliders too, and planned_town has Lots of its own, without
// `town_lot`.
const std::vector<ExpectedFile>& ExpectedFiles() {
    static const std::vector<ExpectedFile> files = {
        {.mEra = "Contemporary",
         .mDistrictKinds = {"apartments", "inner_city", "village_edge"},
         .mSliders = {{"estate_block", {"apartments"}},
                      {"centre_block", {"inner_city"}},
                      {"gap_share", {"inner_city"}},
                      {"row_length", {"village_edge"}}}},
        {.mEra = "Gründerzeit",
         .mDistrictKinds = {"tenements", "rows", "villas"},
         .mSliders = {{"rear_share", {"tenements"}},
                      {"tenement_width", {"tenements"}},
                      {"tenement_block", {"tenements"}},
                      {"row_width", {"rows"}},
                      {"villa_width", {"villas"}}}},
        {.mEra = "Pre-industrial",
         .mDistrictKinds = {"village", "grown_town", "planned_town", "green_village"},
         .mSliders = {{"joined_share", {"village", "green_village"}},
                      {"junctions", {"village", "green_village"}},
                      {"town_lot", {"grown_town"}}}},
    };
    return files;
}

} // namespace

TEST(HostQuestions, ListsEverySliderOfTheShippedRuleFilesWithTheDistrictKindsThatUseIt) {
    ASSERT_EQ(CityGrammar::BuiltInRuleFiles().size(), ExpectedFiles().size());
    for (const ExpectedFile& expected : ExpectedFiles()) {
        SCOPED_TRACE(expected.mEra);
        const Result<RuleFileContents> contents = DescribeRuleFile(ShippedText(expected.mEra));
        ASSERT_TRUE(contents.has_value()) << contents.error().mMessage;
        EXPECT_EQ(contents->mEra, expected.mEra);
        EXPECT_EQ(contents->mDistrictKinds, expected.mDistrictKinds);
        EXPECT_FALSE(contents->mAsksAboutRegion);
        ASSERT_EQ(contents->mSliders.size(), expected.mSliders.size());
        for (std::size_t i = 0; i < expected.mSliders.size(); ++i) {
            const RuleFileSlider& slider = contents->mSliders[i];
            EXPECT_EQ(slider.mName, expected.mSliders[i].mName);
            EXPECT_EQ(slider.mDistrictKinds, expected.mSliders[i].mDistrictKinds) << slider.mName;
            EXPECT_EQ(slider.mShippedValue, slider.mValue) << slider.mName;
            EXPECT_FALSE(slider.mLabel.empty());
            EXPECT_LE(slider.mMin, slider.mValue);
            EXPECT_LE(slider.mValue, slider.mMax);
            EXPECT_GT(slider.mStep, 0.0);
        }
    }
}

TEST(HostQuestions, GivesEachValueOfASliderAsTheRuleFileWritesIt) {
    const Result<RuleFileContents> contents = DescribeRuleFile(ShippedText(kEra));
    ASSERT_TRUE(contents.has_value());
    ASSERT_EQ(contents->mSliders.size(), 3U);
    EXPECT_EQ(contents->mSliders[0], (RuleFileSlider{.mName = "joined_share",
                                                     .mLabel = "Yards joined",
                                                     .mValue = 60,
                                                     .mMin = 0,
                                                     .mMax = 100,
                                                     .mStep = 5,
                                                     .mUnit = SliderUnit::Percent,
                                                     .mDistrictKinds = {"village", "green_village"},
                                                     .mShippedValue = 60}));
    EXPECT_EQ(contents->mSliders[2].mUnit, SliderUnit::Metres);
    EXPECT_EQ(contents->mSliders[2].mValue, 8.7);
    EXPECT_EQ(contents->mSliders[2].mStep, 0.1);
}

TEST(HostQuestions, SaysWhetherARuleAsksAboutTheRegion) {
    const std::string asks = Replaced("[village.placement]\nstoreys    = [\n",
                                      "[village.placement]\nstoreys    = [\n"
                                      "  { when = \"region is north\", do = 1 },\n");
    const Result<RuleFileContents> contents = DescribeRuleFile(asks);
    ASSERT_TRUE(contents.has_value()) << contents.error().mMessage;
    EXPECT_TRUE(contents->mAsksAboutRegion);
}

TEST(HostQuestions, MovesEachShippedSliderAndSetsItBackToTheSameTextByteForByte) {
    std::size_t checked = 0;
    for (const CityGrammar::BuiltInRuleFile& file : CityGrammar::BuiltInRuleFiles()) {
        SCOPED_TRACE(file.mEra);
        const Result<RuleFileContents> contents = DescribeRuleFile(file.mText);
        ASSERT_TRUE(contents.has_value());
        for (const RuleFileSlider& slider : contents->mSliders) {
            SCOPED_TRACE(slider.mName);
            for (const double to : {slider.mMin, slider.mMax}) {
                if (to == slider.mValue) {
                    continue;
                }
                const Result<std::string> moved = MoveSlider(file.mText, slider.mName, to);
                ASSERT_TRUE(moved.has_value()) << moved.error().mMessage;
                ASSERT_NE(*moved, file.mText);
                const Result<RuleFileContents> movedContents = DescribeRuleFile(*moved);
                ASSERT_TRUE(movedContents.has_value());
                const auto found = std::ranges::find(movedContents->mSliders, slider.mName,
                                                     &RuleFileSlider::mName);
                ASSERT_NE(found, movedContents->mSliders.end());
                EXPECT_EQ(found->mValue, to);
                EXPECT_EQ(found->mShippedValue, slider.mValue);
                const Result<std::string> back = SetSliderBack(*moved, slider.mName);
                ASSERT_TRUE(back.has_value()) << back.error().mMessage;
                EXPECT_EQ(*back, file.mText);
                ++checked;
            }
        }
    }
    EXPECT_GE(checked, 20U);
}

TEST(HostQuestions, SnapsASliderSetBackToTheLimitsInTheText) {
    // A person narrowed the limits of town_lot, so the 8.7 it ships with lies above them.
    const std::string narrowed =
        Replaced("value = 8.7, min = 6, max = 14,", "value = 7, min = 6, max = 8,");
    const Result<std::string> back = SetSliderBack(narrowed, "town_lot");
    ASSERT_TRUE(back.has_value()) << back.error().mMessage;
    const Result<RuleFileContents> contents = DescribeRuleFile(*back);
    ASSERT_TRUE(contents.has_value());
    EXPECT_EQ(contents->mSliders[2].mValue, 8.0);
    EXPECT_EQ(contents->mSliders[2].mShippedValue, 8.7);
}

TEST(HostQuestions, FailsToSetBackASliderOfAMadeUpEraWithAMessageOfItsOwn) {
    const std::string madeUp = Replaced("era = \"Pre-industrial\"", "era = \"Made-up\"");
    const Result<RuleFileContents> contents = DescribeRuleFile(madeUp);
    ASSERT_TRUE(contents.has_value()) << contents.error().mMessage;
    for (const RuleFileSlider& slider : contents->mSliders) {
        EXPECT_FALSE(slider.mShippedValue.has_value()) << slider.mName;
    }
    const Result<std::string> back = SetSliderBack(madeUp, "junctions");
    ASSERT_FALSE(back.has_value());
    EXPECT_EQ(back.error().mCode, ErrorCode::OutOfRange);
    EXPECT_EQ(back.error().mMessage,
              "the Slider `junctions` can't be set back: no Rule File ships for the Era `Made-up`");
}

TEST(HostQuestions, FailsToSetBackASliderThatAPersonAddedWithAMessageOfItsOwn) {
    const std::string added = Replaced(
        "[sliders]\n", "[sliders]\nmy_slider = { value = 3, min = 0, max = 10, step = 1, unit = "
                       "\"m\", label = \"Mine\" }\n");
    const Result<RuleFileContents> contents = DescribeRuleFile(added);
    ASSERT_TRUE(contents.has_value()) << contents.error().mMessage;
    ASSERT_EQ(contents->mSliders.size(), 4U);
    EXPECT_EQ(contents->mSliders[0].mName, "my_slider");
    EXPECT_FALSE(contents->mSliders[0].mShippedValue.has_value());
    EXPECT_TRUE(contents->mSliders[0].mDistrictKinds.empty());
    EXPECT_EQ(contents->mSliders[1].mShippedValue, 60.0);
    const Result<std::string> back = SetSliderBack(added, "my_slider");
    ASSERT_FALSE(back.has_value());
    EXPECT_EQ(back.error().mCode, ErrorCode::OutOfRange);
    EXPECT_EQ(back.error().mMessage,
              "the Slider `my_slider` can't be set back: the Rule File that ships for the Era "
              "`Pre-industrial` has no Slider of that name");
}

TEST(HostQuestions, FailsToMoveOrSetBackASliderThatIsNotThere) {
    for (const Result<std::string>& result : {MoveSlider(ShippedText(kEra), "junction", 60.0),
                                              SetSliderBack(ShippedText(kEra), "junction")}) {
        ASSERT_FALSE(result.has_value());
        EXPECT_EQ(result.error().mCode, ErrorCode::OutOfRange);
        EXPECT_NE(result.error().mMessage.find("no Slider called `junction`"), std::string::npos)
            << result.error().mMessage;
        EXPECT_NE(result.error().mMessage.find("junctions"), std::string::npos)
            << result.error().mMessage;
    }
    const Result<std::string> notFinite =
        MoveSlider(ShippedText(kEra), "junctions", std::numeric_limits<double>::quiet_NaN());
    ASSERT_FALSE(notFinite.has_value());
    EXPECT_EQ(notFinite.error().mCode, ErrorCode::OutOfRange);
}
