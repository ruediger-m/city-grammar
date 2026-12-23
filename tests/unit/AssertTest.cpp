#include "Basics/Assert.hpp"

#include <gtest/gtest.h>

TEST(Assert, DoesNothingWhenTheConditionHolds) {
    CITY_GRAMMAR_ASSERT(1 + 1 == 2, "never printed");
}

#if CITY_GRAMMAR_ASSERTIONS
TEST(AssertDeathTest, PrintsTheFileTheMessageAndTheConditionThenAborts) {
    const int lots = 0;
    EXPECT_DEATH(CITY_GRAMMAR_ASSERT(lots > 0, "a Block needs a Lot"),
                 "AssertTest.cpp.*a Block needs a Lot.*lots > 0");
}
#else
TEST(Assert, DoesNotEvaluateTheConditionWhenItIsOff) {
    int calls = 0;
    CITY_GRAMMAR_ASSERT(++calls > 0, "never printed");
    EXPECT_EQ(calls, 0);
}
#endif
