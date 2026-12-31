#include "Plan/DrawLayout.hpp"
#include "Settlement/SettlementAccess.hpp"

#include <CityGrammar/Plan.hpp>
#include <CityGrammar/Result.hpp>
#include <CityGrammar/RuleFiles.hpp>
#include <CityGrammar/Settlement.hpp>
#include <CityGrammar/SettlementSettings.hpp>

#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <cstddef>
#include <format>
#include <string_view>
#include <vector>

// MakePlan: the Plan of a Settlement in each style, with and without a scale bar.

using CityGrammar::BuiltInRuleFile;
using CityGrammar::BuiltInRuleFiles;
using CityGrammar::MakePlan;
using CityGrammar::MakeSettlement;
using CityGrammar::PhaseSettings;
using CityGrammar::Plan;
using CityGrammar::PlanLayer;
using CityGrammar::PlanOptions;
using CityGrammar::PlanStyle;
using CityGrammar::Result;
using CityGrammar::Settlement;
using CityGrammar::Shape;
using CityGrammar::Detail::DrawLayout;
using CityGrammar::Detail::LayoutOf;

namespace {

// Example 1 of tests/examples/, a village of 20 round a green, made with the built-in Rule Files.
Result<Settlement> Example1() {
    std::vector<std::string_view> texts;
    for (const BuiltInRuleFile& file : BuiltInRuleFiles()) {
        texts.push_back(file.mText);
    }
    return MakeSettlement(
        {.mSeed = 1,
         .mPhases = {PhaseSettings{
             .mEra = "Pre-industrial", .mMainBuildings = 20, .mDistrictKind = "green_village"}}},
        texts, nullptr, nullptr);
}

bool HasScaleBar(const Plan& plan) {
    return std::ranges::any_of(
        plan.mShapes, [](const Shape& shape) { return shape.mLayer == PlanLayer::ScaleBar; });
}

} // namespace

TEST(MakePlan, GivesThePlansOfDrawLayoutInEachStyleWithAndWithoutAScaleBar) {
    const Result<Settlement> settlement = Example1();
    ASSERT_TRUE(settlement) << settlement.error().mMessage;
    std::size_t checked = 0;
    std::vector<Plan> plans;
    for (const PlanStyle style : {PlanStyle::Coloured, PlanStyle::BlackPlan, PlanStyle::ByEra}) {
        for (const bool scaleBar : {true, false}) {
            SCOPED_TRACE(std::format("style {}, scale bar {}", static_cast<int>(style), scaleBar));
            const PlanOptions options{.mStyle = style, .mScaleBar = scaleBar};
            const Plan plan = MakePlan(*settlement, options);
            EXPECT_EQ(plan, DrawLayout(LayoutOf(*settlement), nullptr, options));
            EXPECT_EQ(HasScaleBar(plan), scaleBar);
            EXPECT_EQ(std::ranges::count(plans, plan), 0) << "each style draws another Plan";
            plans.push_back(plan);
            ++checked;
        }
    }
    EXPECT_EQ(checked, 6U);
}

TEST(MakePlan, IsTheColouredPlanWithAScaleBarWithoutOptions) {
    const Result<Settlement> settlement = Example1();
    ASSERT_TRUE(settlement) << settlement.error().mMessage;
    const Plan plan = MakePlan(*settlement);
    EXPECT_EQ(plan, DrawLayout(LayoutOf(*settlement), nullptr,
                               {.mStyle = PlanStyle::Coloured, .mScaleBar = true}));
    EXPECT_TRUE(HasScaleBar(plan));
}
