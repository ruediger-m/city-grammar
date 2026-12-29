#include "Growth/Phases.hpp"

#include "Rules/RuleFile.hpp"
#include "unit/Rules/RuleFileChecks.hpp"

#include <CityGrammar/Result.hpp>
#include <CityGrammar/SettlementSettings.hpp>

#include <gtest/gtest.h>

#include <cstddef>
#include <cstdint>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

// The settings of a Settlement, resolved into each Phase's Rule File, District Kind and Rank.

using CityGrammar::ErrorCode;
using CityGrammar::PhaseSettings;
using CityGrammar::Rank;
using CityGrammar::Region;
using CityGrammar::Result;
using CityGrammar::SettlementSettings;
using CityGrammar::Detail::RankOfMainBuildings;
using CityGrammar::Detail::RankWord;
using CityGrammar::Detail::ReadRuleFile;
using CityGrammar::Detail::RegionWord;
using CityGrammar::Detail::ResolvedPhase;
using CityGrammar::Detail::ResolvePhases;
using CityGrammar::Detail::RuleFile;
using RuleFileChecks::ReadBuiltInOfEra;
using RuleFileChecks::ReadTestRules;

namespace {

// The built-in Pre-industrial Rule File, then the Gründerzeit one of tests/rules, whose District
// Kinds lay out grids and have no `belongs`.
std::vector<RuleFile> RuleFiles() {
    std::vector<RuleFile> files;
    std::optional<RuleFile> preIndustrial = ReadBuiltInOfEra("Pre-industrial");
    EXPECT_TRUE(preIndustrial.has_value());
    if (preIndustrial.has_value()) {
        files.push_back(std::move(*preIndustrial));
    }
    Result<RuleFile> gruenderzeit = ReadRuleFile(ReadTestRules("gruenderzeit.toml"));
    EXPECT_TRUE(gruenderzeit.has_value());
    if (gruenderzeit.has_value()) {
        files.push_back(std::move(gruenderzeit).value());
    }
    return files;
}

const std::vector<RuleFile>& Files() {
    static const std::vector<RuleFile> files = RuleFiles();
    return files;
}

PhaseSettings PreIndustrial(std::int64_t mainBuildings, std::optional<std::string> kind = {}) {
    return {.mEra = "Pre-industrial",
            .mMainBuildings = mainBuildings,
            .mDistrictKind = std::move(kind)};
}

PhaseSettings Gruenderzeit(std::int64_t mainBuildings) {
    return {.mEra = "Gründerzeit", .mMainBuildings = mainBuildings, .mDistrictKind = "tenements"};
}

SettlementSettings Settings(std::vector<PhaseSettings> phases, std::uint64_t seed = 1) {
    return {.mSeed = seed, .mPhases = std::move(phases)};
}

Result<std::vector<ResolvedPhase>> Resolve(const SettlementSettings& settings) {
    return ResolvePhases(settings, Files());
}

// The name of the District Kind that `phase` builds.
std::string KindOf(const ResolvedPhase& phase) {
    return Files()[phase.mRuleFile].mDistrictKinds[phase.mDistrictKind].mName;
}

// The Ranks of the Phases, or a failure.
std::vector<Rank> RanksOf(const SettlementSettings& settings) {
    const Result<std::vector<ResolvedPhase>> resolved = Resolve(settings);
    if (!resolved.has_value()) {
        ADD_FAILURE() << resolved.error().mMessage;
        return {};
    }
    std::vector<Rank> ranks;
    for (const ResolvedPhase& phase : *resolved) {
        ranks.push_back(phase.mRank);
    }
    return ranks;
}

// The mistake that `settings` make. Fails the test when they make none, or another kind.
CityGrammar::Error MistakeOf(const SettlementSettings& settings) {
    const Result<std::vector<ResolvedPhase>> resolved = Resolve(settings);
    if (resolved.has_value()) {
        ADD_FAILURE() << "no mistake";
        return {.mCode = ErrorCode::RuleFileInvalid};
    }
    EXPECT_EQ(resolved.error().mCode, ErrorCode::OutOfRange);
    EXPECT_FALSE(resolved.error().mMessage.empty());
    return resolved.error();
}

// A Settlement of the Gründerzeit alone, whose tenements no size limit of the first Phase holds.
SettlementSettings GruenderzeitOnly(const std::vector<std::int64_t>& mainBuildingsOfEach) {
    std::vector<PhaseSettings> phases;
    for (const std::int64_t mainBuildings : mainBuildingsOfEach) {
        phases.push_back(Gruenderzeit(mainBuildings));
    }
    return Settings(std::move(phases));
}

} // namespace

TEST(Phases, TheSettingsDefaultToCentreAndSouthWithoutABorough) {
    const SettlementSettings settings;
    EXPECT_EQ(settings.mRegion, Region::CentreAndSouth);
    EXPECT_FALSE(settings.mBorough);
    EXPECT_TRUE(settings.mPhases.empty());
    EXPECT_EQ(RegionWord(Region::North), "north");
    EXPECT_EQ(RegionWord(Region::CentreAndSouth), "centre_and_south");
    EXPECT_EQ(RankWord(Rank::Village), "village");
    EXPECT_EQ(RankWord(Rank::SmallTown), "small_town");
    EXPECT_EQ(RankWord(Rank::MiddleSizedTown), "middle_sized_town");
    EXPECT_EQ(RankWord(Rank::BigCity), "big_city");
}

TEST(Phases, ResolveEachPhaseToItsRuleFileDistrictKindAndRank) {
    const Result<std::vector<ResolvedPhase>> resolved =
        Resolve(Settings({PreIndustrial(100, "grown_town"), Gruenderzeit(900)}));
    ASSERT_TRUE(resolved.has_value()) << resolved.error().mMessage;
    ASSERT_EQ(resolved->size(), 2U);
    EXPECT_EQ((*resolved)[0], (ResolvedPhase{.mEra = "Pre-industrial",
                                             .mRuleFile = 0,
                                             .mDistrictKind = 1,
                                             .mRank = Rank::SmallTown}));
    EXPECT_EQ(
        (*resolved)[1],
        (ResolvedPhase{
            .mEra = "Gründerzeit", .mRuleFile = 1, .mDistrictKind = 0, .mRank = Rank::SmallTown}));
}

TEST(Phases, AllPhasesTogetherHave20To10000MainBuildings) {
    EXPECT_EQ(MistakeOf(GruenderzeitOnly({19})).mKeyPath, "phases");
    EXPECT_TRUE(Resolve(GruenderzeitOnly({20})).has_value());
    EXPECT_TRUE(Resolve(GruenderzeitOnly({5000, 5000})).has_value());
    EXPECT_EQ(MistakeOf(GruenderzeitOnly({5000, 5001})).mKeyPath, "phases");
    EXPECT_EQ(MistakeOf(Settings({})).mKeyPath, "phases");
    // Far too many still are too many, and don't overflow into a number in the range.
    EXPECT_EQ(MistakeOf(GruenderzeitOnly({INT64_MAX, INT64_MAX, 20})).mKeyPath, "phases");
}

TEST(Phases, APhaseAfterTheFirstHasAtLeast20MainBuildings) {
    const CityGrammar::Error mistake = MistakeOf(GruenderzeitOnly({100, 19}));
    EXPECT_EQ(mistake.mKeyPath, "phases[1].main_buildings");
    EXPECT_TRUE(Resolve(GruenderzeitOnly({100, 20})).has_value());
}

TEST(Phases, AVillageHas20To350MainBuildings) {
    // A later Phase brings the Settlement to at least 20, so only the village's limit is broken.
    EXPECT_EQ(MistakeOf(Settings({PreIndustrial(19, "village"), Gruenderzeit(20)})).mKeyPath,
              "phases[0].main_buildings");
    EXPECT_TRUE(Resolve(Settings({PreIndustrial(20, "village"), Gruenderzeit(20)})).has_value());
    EXPECT_TRUE(Resolve(Settings({PreIndustrial(350, "village")})).has_value());
    EXPECT_EQ(MistakeOf(Settings({PreIndustrial(351, "village")})).mKeyPath,
              "phases[0].main_buildings");
    // Picked rather than named, the limit is the same.
    EXPECT_TRUE(Resolve(Settings({PreIndustrial(350)})).has_value());
    EXPECT_EQ(MistakeOf(Settings({PreIndustrial(351)})).mKeyPath, "phases[0].main_buildings");
}

TEST(Phases, AVillageWhoseCentreIsNeverACrossingHas20To45MainBuildings) {
    EXPECT_EQ(MistakeOf(Settings({PreIndustrial(19, "green_village"), Gruenderzeit(20)})).mKeyPath,
              "phases[0].main_buildings");
    EXPECT_TRUE(
        Resolve(Settings({PreIndustrial(20, "green_village"), Gruenderzeit(20)})).has_value());
    EXPECT_TRUE(Resolve(Settings({PreIndustrial(45, "green_village")})).has_value());
    EXPECT_EQ(MistakeOf(Settings({PreIndustrial(46, "green_village")})).mKeyPath,
              "phases[0].main_buildings");
}

TEST(Phases, AnOldTownCentreHas80To200MainBuildings) {
    for (const std::string kind : {"grown_town", "planned_town"}) {
        SCOPED_TRACE(kind);
        EXPECT_EQ(MistakeOf(Settings({PreIndustrial(79, kind)})).mKeyPath,
                  "phases[0].main_buildings");
        EXPECT_TRUE(Resolve(Settings({PreIndustrial(80, kind)})).has_value());
        EXPECT_TRUE(Resolve(Settings({PreIndustrial(200, kind)})).has_value());
        EXPECT_EQ(MistakeOf(Settings({PreIndustrial(201, kind)})).mKeyPath,
                  "phases[0].main_buildings");
    }
}

TEST(Phases, TheEraIsOneThatARuleFileHas) {
    PhaseSettings unknown = Gruenderzeit(100);
    unknown.mEra = "Contemporary";
    EXPECT_EQ(MistakeOf(Settings({PreIndustrial(100, "grown_town"), unknown})).mKeyPath,
              "phases[1].era");
}

TEST(Phases, TheDistrictKindIsOneThatTheErasRuleFileHas) {
    // tenements is a District Kind of the Gründerzeit, not of the Pre-industrial Era.
    EXPECT_EQ(MistakeOf(Settings({PreIndustrial(100, "tenements")})).mKeyPath,
              "phases[0].district_kind");
}

TEST(Phases, GrownLanesAndParallelStreetsAreOnlyForTheFirstPhase) {
    for (const std::string kind : {"village", "grown_town", "planned_town"}) {
        SCOPED_TRACE(kind);
        EXPECT_EQ(MistakeOf(Settings({Gruenderzeit(100), PreIndustrial(100, kind)})).mKeyPath,
                  "phases[1].district_kind");
    }
}

TEST(Phases, NoDistrictKindThatBelongsIsAMistakeNamingTheEraAndTheRank) {
    PhaseSettings unnamed = Gruenderzeit(100);
    unnamed.mDistrictKind.reset();
    const CityGrammar::Error mistake = MistakeOf(Settings({unnamed}));
    EXPECT_EQ(mistake.mKeyPath, "phases[0].district_kind");
    EXPECT_NE(mistake.mMessage.find("Gründerzeit"), std::string::npos) << mistake.mMessage;
    EXPECT_NE(mistake.mMessage.find("village"), std::string::npos) << mistake.mMessage;
}

TEST(Phases, EachMistakeHasAMessageOfItsOwn) {
    PhaseSettings unknownEra = Gruenderzeit(100);
    unknownEra.mEra = "Contemporary";
    PhaseSettings unnamed = Gruenderzeit(100);
    unnamed.mDistrictKind.reset();
    const std::vector<SettlementSettings> mistakes = {
        GruenderzeitOnly({19}),
        GruenderzeitOnly({100, 19}),
        Settings({Gruenderzeit(100), PreIndustrial(100, "village")}),
        Settings({PreIndustrial(351, "village")}),
        Settings({PreIndustrial(46, "green_village")}),
        Settings({PreIndustrial(79, "grown_town")}),
        Settings({unknownEra}),
        Settings({PreIndustrial(100, "tenements")}),
        Settings({unnamed}),
    };
    std::set<std::string> messages;
    for (const SettlementSettings& settings : mistakes) {
        messages.insert(MistakeOf(settings).mMessage);
    }
    EXPECT_EQ(messages.size(), mistakes.size());
}

TEST(Phases, TheRankFollowsFromTheMainBuildingsOfThisPhaseAndThoseBefore) {
    const std::vector<std::pair<std::int64_t, Rank>> limits = {{500, Rank::Village},
                                                               {501, Rank::SmallTown},
                                                               {2000, Rank::SmallTown},
                                                               {2001, Rank::MiddleSizedTown},
                                                               {10000, Rank::MiddleSizedTown}};
    for (const auto& [mainBuildings, rank] : limits) {
        SCOPED_TRACE(mainBuildings);
        // Counted over the Phases: the first has 20 and the second the rest.
        EXPECT_EQ(RanksOf(GruenderzeitOnly({20, mainBuildings - 20})),
                  (std::vector<Rank>{Rank::Village, rank}));
    }
}

TEST(Phases, MoreThan10000MainBuildingsAreABigCity) {
    // No Settlement asks for more than 10,000, but a set Rank or a Borough can be a big city.
    EXPECT_EQ(RankOfMainBuildings(10000), Rank::MiddleSizedTown);
    EXPECT_EQ(RankOfMainBuildings(10001), Rank::BigCity);
    EXPECT_EQ(RankOfMainBuildings(500), Rank::Village);
    EXPECT_EQ(RankOfMainBuildings(501), Rank::SmallTown);
}

TEST(Phases, ASettlementThatBeganWithAMarketSquareIsAtLeastASmallTown) {
    EXPECT_EQ(RanksOf(Settings({PreIndustrial(100, "grown_town"), Gruenderzeit(100)})),
              (std::vector<Rank>{Rank::SmallTown, Rank::SmallTown}));
    EXPECT_EQ(RanksOf(Settings({PreIndustrial(100, "village"), Gruenderzeit(100)})),
              (std::vector<Rank>{Rank::Village, Rank::Village}));
    // It raises a Rank, never lowers one.
    EXPECT_EQ(RanksOf(Settings({PreIndustrial(100, "grown_town"), Gruenderzeit(3000)})),
              (std::vector<Rank>{Rank::SmallTown, Rank::MiddleSizedTown}));
    // A Rank that is set stays as it is.
    PhaseSettings set = Gruenderzeit(100);
    set.mRank = Rank::Village;
    EXPECT_EQ(RanksOf(Settings({PreIndustrial(100, "grown_town"), set})),
              (std::vector<Rank>{Rank::SmallTown, Rank::Village}));
}

TEST(Phases, InABoroughEveryPhaseIsABigCityButAPreIndustrialFirstOne) {
    SettlementSettings borough = GruenderzeitOnly({100, 100});
    borough.mBorough = true;
    EXPECT_EQ(RanksOf(borough), (std::vector<Rank>{Rank::BigCity, Rank::BigCity}));

    SettlementSettings oldBorough = Settings({PreIndustrial(100, "village"), Gruenderzeit(100)});
    oldBorough.mBorough = true;
    EXPECT_EQ(RanksOf(oldBorough), (std::vector<Rank>{Rank::Village, Rank::BigCity}));
    // Picked by its own Rank, the Pre-industrial first Phase is a village.
    oldBorough.mPhases[0].mDistrictKind.reset();
    const Result<std::vector<ResolvedPhase>> resolved = Resolve(oldBorough);
    ASSERT_TRUE(resolved.has_value()) << resolved.error().mMessage;
    EXPECT_EQ(KindOf((*resolved)[0]), "village");
}

TEST(Phases, ARankThatIsSetIsUsedAsItIs) {
    PhaseSettings set = PreIndustrial(100, "village");
    set.mRank = Rank::MiddleSizedTown;
    EXPECT_EQ(RanksOf(Settings({set, Gruenderzeit(100)})),
              (std::vector<Rank>{Rank::MiddleSizedTown, Rank::Village}));
    SettlementSettings borough = Settings({Gruenderzeit(100)});
    borough.mBorough = true;
    borough.mPhases[0].mRank = Rank::SmallTown;
    EXPECT_EQ(RanksOf(borough), (std::vector<Rank>{Rank::SmallTown}));
}

TEST(Phases, APhasesRankStaysWhenAPhaseIsAdded) {
    const SettlementSettings before = GruenderzeitOnly({400});
    const SettlementSettings after = GruenderzeitOnly({400, 5000});
    EXPECT_EQ(RanksOf(before), (std::vector<Rank>{Rank::Village}));
    EXPECT_EQ(RanksOf(after), (std::vector<Rank>{Rank::Village, Rank::MiddleSizedTown}));
    const Result<std::vector<ResolvedPhase>> one = Resolve(before);
    const Result<std::vector<ResolvedPhase>> two = Resolve(after);
    ASSERT_TRUE(one.has_value());
    ASSERT_TRUE(two.has_value());
    EXPECT_EQ((*one)[0], (*two)[0]);
}

TEST(Phases, ARankVillageAlwaysPicksTheVillage) {
    for (std::uint64_t seed = 0; seed < 1000; ++seed) {
        const Result<std::vector<ResolvedPhase>> resolved =
            Resolve(Settings({PreIndustrial(100)}, seed));
        ASSERT_TRUE(resolved.has_value()) << seed << ": " << resolved.error().mMessage;
        ASSERT_EQ(KindOf((*resolved)[0]), "village") << seed;
    }
}

TEST(Phases, ASmallTownPicksEachTownForAboutHalfOfTheSeeds) {
    std::map<std::string, std::int32_t> picked;
    constexpr std::int32_t kSeeds = 1000;
    for (std::uint64_t seed = 0; seed < kSeeds; ++seed) {
        PhaseSettings phase = PreIndustrial(100);
        phase.mRank = Rank::SmallTown;
        const Result<std::vector<ResolvedPhase>> resolved = Resolve(Settings({phase}, seed));
        ASSERT_TRUE(resolved.has_value()) << seed << ": " << resolved.error().mMessage;
        ++picked[KindOf((*resolved)[0])];
    }
    EXPECT_EQ(picked.size(), 2U);
    for (const std::string kind : {"grown_town", "planned_town"}) {
        SCOPED_TRACE(kind);
        EXPECT_GE(picked[kind], kSeeds * 40 / 100);
        EXPECT_LE(picked[kind], kSeeds * 60 / 100);
    }
}

TEST(Phases, TheSameSeedPicksTheSameDistrictKind) {
    std::set<std::string> kinds;
    for (std::uint64_t seed = 0; seed < 20; ++seed) {
        PhaseSettings phase = PreIndustrial(100);
        phase.mRank = Rank::BigCity;
        const SettlementSettings settings = Settings({phase}, seed);
        const Result<std::vector<ResolvedPhase>> first = Resolve(settings);
        const Result<std::vector<ResolvedPhase>> again = Resolve(settings);
        ASSERT_TRUE(first.has_value());
        ASSERT_TRUE(again.has_value());
        EXPECT_EQ(*first, *again) << seed;
        kinds.insert(KindOf((*first)[0]));
    }
    // Different seeds do pick differently, so the check above is not of a constant.
    EXPECT_EQ(kinds.size(), 2U);
}
