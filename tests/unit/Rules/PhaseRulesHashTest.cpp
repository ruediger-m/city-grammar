#include "Rules/PhaseRulesHash.hpp"

#include "Basics/WordHash.hpp"
#include "Rules/RuleFile.hpp"

#include <CityGrammar/Result.hpp>
#include <CityGrammar/RuleFiles.hpp>

#include <gtest/gtest.h>

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>

// What of a Rule File the two halves of a Phase read (#396): AddFirstHalfRules for Growth, Streets
// and Blocks, AddPhaseRules for these and Lots and Placement.

using CityGrammar::Detail::AddFirstHalfRules;
using CityGrammar::Detail::AddPhaseRules;
using CityGrammar::Detail::ReadRuleFile;
using CityGrammar::Detail::RuleFile;
using CityGrammar::Detail::WordHash;

namespace {

// The text of the Rule File of `era` that ships.
std::string ShippedText(std::string_view era) {
    for (const CityGrammar::BuiltInRuleFile& file : CityGrammar::BuiltInRuleFiles()) {
        if (file.mEra == era) {
            return std::string(file.mText);
        }
    }
    ADD_FAILURE() << "No Rule File ships for " << era;
    return {};
}

// The two hashes of a Rule File.
struct Hashes {
    std::uint64_t mFirstHalf = 0;
    std::uint64_t mWhole = 0;
};

Hashes HashesOf(const std::string& text) {
    const CityGrammar::Result<RuleFile> file = ReadRuleFile(text);
    EXPECT_TRUE(file.has_value()) << file.error().mMessage;
    if (!file.has_value()) {
        return {};
    }
    WordHash first;
    AddFirstHalfRules(first, file.value());
    WordHash whole;
    AddPhaseRules(whole, file.value());
    return {.mFirstHalf = first.Value(), .mWhole = whole.Value()};
}

// The Rule File of `era` with the first `from` replaced by `to`; an empty `from` puts `to` at the
// top.
std::string Edited(std::string_view era, std::string_view from, std::string_view to) {
    std::string text = ShippedText(era);
    if (from.empty()) {
        return std::string(to) + text;
    }
    const std::size_t at = text.find(from);
    EXPECT_NE(at, std::string::npos) << from;
    if (at != std::string::npos) {
        text.replace(at, from.size(), to);
    }
    return text;
}

// What an edit changes: nothing, only what the second half reads, or what the first half reads.
enum class Changes : std::uint8_t {
    Nothing,
    SecondHalf,
    FirstHalf,
};

void ExpectChanges(std::string_view era, std::string_view from, std::string_view to,
                   Changes changes) {
    SCOPED_TRACE(std::string(from) + " -> " + std::string(to));
    const Hashes before = HashesOf(ShippedText(era));
    const Hashes after = HashesOf(Edited(era, from, to));
    EXPECT_EQ(after.mFirstHalf == before.mFirstHalf, changes != Changes::FirstHalf);
    EXPECT_EQ(after.mWhole == before.mWhole, changes == Changes::Nothing);
}

constexpr std::string_view kGruenderzeit = "Gründerzeit";

TEST(PhaseRulesHash, ChangesNotForCommentsLabelsLimitsAnUnusedSliderOrThe3DBuildings) {
    ExpectChanges(kGruenderzeit, "", "# A comment.\n", Changes::Nothing);
    ExpectChanges(kGruenderzeit, "Rear buildings", "Rear houses", Changes::Nothing);
    ExpectChanges(kGruenderzeit, "value = 50, min = 0, max = 100, step = 5",
                  "value = 50, min = 0, max = 95, step = 10", Changes::Nothing);
    // A Slider before the others moves their places, which counts nothing either.
    ExpectChanges(
        kGruenderzeit, "[sliders]\n",
        "[sliders]\nunused = { value = 1, min = 0, max = 2, step = 1, unit = \"m\", label "
        "= \"Unused\" }\n",
        Changes::Nothing);
    ExpectChanges(kGruenderzeit, R"(do = "tin" })", R"(do = "slate" })", Changes::Nothing);
    ExpectChanges(kGruenderzeit, "{ do = 0.75 }", "{ do = 0.8 }", Changes::Nothing);
    ExpectChanges(kGruenderzeit, R"(GableWindows = "across { repeat 2.7: Window }")",
                  R"(GableWindows = "across { repeat 2.8: Window }")", Changes::Nothing);
    ExpectChanges(kGruenderzeit, R"(tower_top = "spire")", R"(tower_top = "onion")",
                  Changes::Nothing);
}

TEST(PhaseRulesHash, ChangesOnlyForTheSecondHalfForPlacementAndTheLots) {
    ExpectChanges(kGruenderzeit, R"(do = "hipped" })", R"(do = "gabled" })", Changes::SecondHalf);
    ExpectChanges(kGruenderzeit, R"(church", do = 1 })", R"(church", do = 2 })",
                  Changes::SecondHalf);
    ExpectChanges(kGruenderzeit, "back { 12.5: Front", "back { 13.5: Front", Changes::SecondHalf);
    ExpectChanges(kGruenderzeit, R"(from = "25%: nearly_empty | 50%: normal)",
                  R"(from = "30%: nearly_empty | 45%: normal)", Changes::SecondHalf);
    ExpectChanges(kGruenderzeit, "vary = 14", "vary = 12", Changes::SecondHalf);
    ExpectChanges(kGruenderzeit, "tenement_width = { value = 18", "tenement_width = { value = 18.5",
                  Changes::SecondHalf);
    ExpectChanges(kGruenderzeit, "short_side_depth = 30", "short_side_depth = 32",
                  Changes::SecondHalf);
    // Every choice counts for the second half, even one that only the rules of Buildings ask.
    ExpectChanges(
        kGruenderzeit, R"(bays               = { per = "building", from = "35%: yes | 65%)",
        R"(bays               = { per = "building", from = "40%: yes | 60%)", Changes::SecondHalf);
    // A choice that only Placement asks.
    ExpectChanges("Pre-industrial", R"({ do = "16%: farm | 84%: cottage" })",
                  R"({ do = "20%: farm | 80%: cottage" })", Changes::SecondHalf);
}

TEST(PhaseRulesHash, ChangesForTheFirstHalfForWhatGrowthReads) {
    ExpectChanges(kGruenderzeit, "short_side_depth = 30", "short_side_depth = 0",
                  Changes::FirstHalf);
    // Blocks that stay whole keep their corners (#394).
    ExpectChanges("Contemporary", R"(lots = { technique = "whole_block" })",
                  R"(lots = { technique = "strips", width = 20, depth = 30, leftover = "green" })",
                  Changes::FirstHalf);
    ExpectChanges(kGruenderzeit, "side_street = 15", "side_street = 16", Changes::FirstHalf);
    ExpectChanges(kGruenderzeit, "tenement_block = { value = 140", "tenement_block = { value = 150",
                  Changes::FirstHalf);
    ExpectChanges(kGruenderzeit, "main_buildings_per_100_m = 4.2", "main_buildings_per_100_m = 4.5",
                  Changes::FirstHalf);
    ExpectChanges(kGruenderzeit, "main_buildings_per_hectare = 10.5",
                  "main_buildings_per_hectare = 12.5", Changes::FirstHalf);
    ExpectChanges(kGruenderzeit, "school      = { one_per = 300,", "school      = { one_per = 350,",
                  Changes::FirstHalf);
    ExpectChanges(kGruenderzeit, R"({ when = "rank is big_city", share = 80 })",
                  R"({ when = "rank is big_city", share = 70 })", Changes::FirstHalf);
    // The choice that `streets` of the village name.
    ExpectChanges("Pre-industrial", R"({ do = "34%: green | 33%: road | 33%: crossing" })",
                  R"({ do = "30%: green | 37%: road | 33%: crossing" })", Changes::FirstHalf);
}

// Growth counts the Main Buildings of the village edge by its Lots, which are cut by draws
// (ADR 0010), so all of its `lots` and the choices that they name count for the first half.
TEST(PhaseRulesHash, ChangesForTheFirstHalfForTheLotsOfTheVillageEdgeButNotOfOtherKinds) {
    constexpr std::string_view kContemporary = "Contemporary";
    constexpr std::string_view kWidth = "width = 18   # a single house";
    ExpectChanges(kContemporary, kWidth, "width = 20", Changes::FirstHalf);
    ExpectChanges(kContemporary, "least_depth = 15.5", "least_depth = 16", Changes::FirstHalf);
    ExpectChanges(kContemporary, "semi_detached_share = 22", "semi_detached_share = 30",
                  Changes::FirstHalf);
    // What only its Placement reads still counts for the second half alone.
    ExpectChanges(kContemporary, R"(SmallHouse = "across { rest: Green | 7: Front)",
                  R"(SmallHouse = "across { rest: Green | 8: Front)", Changes::SecondHalf);
    // No choice that ships is named in its `lots`, so one is added here.
    const auto withWidths = [&](std::string_view widths) {
        std::string text = Edited(kContemporary, kWidth, R"(width = "house_lot")");
        constexpr std::string_view kChoices = "[village_edge.choices]\n";
        const std::size_t at = text.find(kChoices);
        EXPECT_NE(at, std::string::npos);
        text.insert(at + kChoices.size(),
                    "house_lot = { per = \"block\", from = \"" + std::string(widths) + "\" }\n");
        return HashesOf(text);
    };
    EXPECT_NE(withWidths("50%: 17 | 50%: 19").mFirstHalf,
              withWidths("40%: 17 | 60%: 19").mFirstHalf);
}

} // namespace
