#include "Settlement/PhaseKeys.hpp"

#include "Growth/Phases.hpp"
#include "Layout/Layout.hpp"
#include "Rules/RuleFile.hpp"

#include <CityGrammar/Result.hpp>
#include <CityGrammar/RuleFiles.hpp>

#include <gtest/gtest.h>

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

// What the halves of each Phase are made from (#396): the keys of the Rule Files, and what the
// first half of a Phase reads of the Layout before it.

using CityGrammar::Detail::AmenityKind;
using CityGrammar::Detail::BuildingPart;
using CityGrammar::Detail::FirstHalfReads;
using CityGrammar::Detail::Footprint;
using CityGrammar::Detail::KeysOfPhases;
using CityGrammar::Detail::Layout;
using CityGrammar::Detail::Lot;
using CityGrammar::Detail::OpenLand;
using CityGrammar::Detail::PhaseKeys;
using CityGrammar::Detail::ResolvedPhase;
using CityGrammar::Detail::RuleFile;
using CityGrammar::Detail::Tree;
using CityGrammar::Detail::WallLine;

namespace {

// A Layout by hand with one of each that a second half makes: a Lot, a Footprint, open land, a
// wall and a tree.
Layout SmallLayout() {
    Layout layout;
    layout.mLots.push_back(
        Lot{.mBlock = 0, .mArea = {{{0, 0}, {1000, 0}, {1000, 1000}, {0, 1000}}}});
    layout.mFootprints.push_back(Footprint{.mLot = 0,
                                           .mOutline = {{0, 0}, {500, 0}, {500, 500}, {0, 500}},
                                           .mStoreys = 2,
                                           .mEavesHeightGu = 6000});
    layout.mOpenLand.push_back(
        OpenLand{.mBlock = 0, .mLot = 0, .mArea = {{{500, 0}, {1000, 0}, {1000, 500}}}});
    layout.mWalls.push_back(WallLine{.mBlock = 0, .mLot = 0, .mLine = {{500, 0}, {500, 500}}});
    layout.mTrees.push_back(Tree{.mPlace = {700, 700}, .mCrownRadiusGu = 2000});
    return layout;
}

// Whether `change` to SmallLayout changes what a first half reads of it.
bool Changes(const std::function<void(Layout&)>& change) {
    Layout changed = SmallLayout();
    change(changed);
    return FirstHalfReads(changed) != FirstHalfReads(SmallLayout());
}

TEST(FirstHalfReads, ChangesForWhatTheFirstHalvesReadOfLotsFootprintsAndBlocks) {
    EXPECT_TRUE(Changes([](Layout& l) { l.mLots[0].mBlock = 1; }));
    EXPECT_TRUE(Changes([](Layout& l) { l.mLots[0].mAmenity = AmenityKind::Playground; }));
    EXPECT_TRUE(Changes([](Layout& l) { l.mLots.push_back(l.mLots[0]); }));
    EXPECT_TRUE(Changes([](Layout& l) { l.mFootprints[0].mOutline[1].mEast = 600; }));
    EXPECT_TRUE(Changes([](Layout& l) { l.mFootprints[0].mPart = BuildingPart::Garage; }));
    EXPECT_TRUE(Changes([](Layout& l) { l.mFootprints[0].mLot = 1; }));
    EXPECT_TRUE(Changes([](Layout& l) { l.mOpenLand[0].mBlock = 1; }));
    EXPECT_TRUE(Changes([](Layout& l) { l.mWalls[0].mBlock = 1; }));
    EXPECT_TRUE(Changes([](Layout& l) { l.mWalls.clear(); }));
}

TEST(FirstHalfReads, ChangesNotForWhatNoFirstHalfReads) {
    EXPECT_FALSE(Changes([](Layout& l) { l.mFootprints[0].mStoreys = 3; }));
    EXPECT_FALSE(Changes([](Layout& l) { l.mFootprints[0].mEavesHeightGu = 9000; }));
    EXPECT_FALSE(Changes([](Layout& l) { l.mFootprints[0].mRoofPitch = 0.5; }));
    EXPECT_FALSE(Changes([](Layout& l) { l.mLots[0].mKeptChoices.push_back({.mChoice = "a"}); }));
    EXPECT_FALSE(Changes([](Layout& l) { l.mLots[0].mArea[0][1].mEast = 1100; }));
    EXPECT_FALSE(Changes([](Layout& l) { l.mLots[0].mPartner = 1; }));
    EXPECT_FALSE(Changes([](Layout& l) { l.mOpenLand[0].mArea[0][0].mEast = 400; }));
    EXPECT_FALSE(Changes([](Layout& l) { l.mWalls[0].mLine[0].mNorth = 100; }));
    EXPECT_FALSE(Changes([](Layout& l) { l.mTrees.clear(); }));
    EXPECT_FALSE(Changes([](Layout& l) { l.mFootpaths.push_back({}); }));
    // What the first halves made themselves, which their own keys cover.
    EXPECT_FALSE(Changes([](Layout& l) { l.mStreets.push_back({}); }));
    EXPECT_FALSE(Changes([](Layout& l) { l.mBlocks.push_back({}); }));
}

// The Rule Files that ship, read, in their order.
std::vector<RuleFile> ShippedFiles() {
    std::vector<RuleFile> files;
    for (const CityGrammar::BuiltInRuleFile& file : CityGrammar::BuiltInRuleFiles()) {
        CityGrammar::Result<RuleFile> read = CityGrammar::Detail::ReadRuleFile(file.mText);
        EXPECT_TRUE(read.has_value());
        if (read.has_value()) {
            files.push_back(std::move(read).value());
        }
    }
    return files;
}

TEST(KeysOfPhases, APhaseReadsTheRuleFilesOfItAndOfThePhasesBeforeIt) {
    std::vector<RuleFile> files = ShippedFiles();
    ASSERT_EQ(files.size(), 3U);
    // Three Phases of the three Eras, in the order of the files, and a fourth of the first again.
    std::vector<ResolvedPhase> phases(4);
    for (std::size_t p = 0; p < phases.size(); ++p) {
        phases[p].mRuleFile = p % files.size();
        phases[p].mEra = files[p % files.size()].mEra;
    }
    const std::vector<PhaseKeys> keys = KeysOfPhases(files, phases);
    ASSERT_EQ(keys.size(), 4U);
    for (const PhaseKeys& key : keys) {
        EXPECT_EQ(key.mOlderReads, 0U);
    }
    // The Sliders of the second file, among them one that its streets name, change both keys of
    // the second Phase and of those after it, but not of the first.
    for (CityGrammar::Detail::SliderDefinition& slider : files[1].mSliders) {
        slider.mValue += 1.0;
    }
    const std::vector<PhaseKeys> edited = KeysOfPhases(files, phases);
    EXPECT_EQ(edited[0], keys[0]);
    for (std::size_t p = 1; p < keys.size(); ++p) {
        SCOPED_TRACE(p);
        EXPECT_NE(edited[p].mFirstHalf, keys[p].mFirstHalf);
        EXPECT_NE(edited[p].mWhole, keys[p].mWhole);
    }
}

} // namespace
