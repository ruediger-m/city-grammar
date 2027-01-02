#include <CityGrammar/Ground.hpp>

#include <gtest/gtest.h>

// The public header Ground.hpp compiles by itself: it is the first this file includes, and it
// includes only the standard library and other public headers (#362).

namespace {

TEST(GroundHeader, CompilesByItselfAndStartsWithEveryGroupChanged) {
    const CityGrammar::GroundOfSettlement empty;
    EXPECT_TRUE(empty.mGround.mChanged);
    EXPECT_TRUE(empty.mWalls.mChanged);
    EXPECT_TRUE(empty.mRiver.mChanged);
    EXPECT_TRUE(empty.mRailway.mChanged);
    EXPECT_TRUE(empty.mSurroundings.mChanged);
    EXPECT_TRUE(empty.mTrees.mChanged);
    EXPECT_TRUE(empty.mGround.mParts.empty());
}

} // namespace
