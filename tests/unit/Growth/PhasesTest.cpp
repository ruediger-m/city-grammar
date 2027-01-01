#include "Growth/Phases.hpp"

#include "Basics/Hash.hpp"
#include "Rules/Evaluation.hpp"
#include "Rules/RuleFile.hpp"
#include "unit/Rules/RuleFileChecks.hpp"

#include <CityGrammar/Result.hpp>
#include <CityGrammar/SettlementSettings.hpp>

#include <gtest/gtest.h>

#include <cstddef>
#include <cstdint>
#include <format>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <tuple>
#include <utility>
#include <vector>

// The settings of a Settlement, resolved into each Phase's Rule File, District Kind and Rank.

using CityGrammar::ErrorCode;
using CityGrammar::PhaseSettings;
using CityGrammar::Rank;
using CityGrammar::Region;
using CityGrammar::Result;
using CityGrammar::SettlementSettings;
using CityGrammar::Detail::Hash;
using CityGrammar::Detail::RankOfMainBuildings;
using CityGrammar::Detail::ReadRuleFile;
using CityGrammar::Detail::ResolvedPhase;
using CityGrammar::Detail::ResolvePhases;
using CityGrammar::Detail::RuleFile;
using CityGrammar::Detail::StreamId;
using CityGrammar::Detail::ToUnitDouble;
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

// A small Pre-industrial Rule File with the District Kinds `kinds`, for what the built-in one
// can't show.
std::vector<RuleFile> SmallFile(std::string_view kinds) {
    std::vector<RuleFile> files;
    Result<RuleFile> file =
        ReadRuleFile("format = 1\nera = \"Pre-industrial\"\n" + std::string(kinds));
    if (file.has_value()) {
        files.push_back(std::move(file).value());
    } else {
        ADD_FAILURE() << file.error().mMessage << " at " << file.error().mKeyPath;
    }
    return files;
}

// What `settings` resolve to with `files`: the name of each Phase's District Kind and its Rank, or
// the key path of the mistake alone.
std::vector<std::pair<std::string, Rank>> KindsAndRanks(const SettlementSettings& settings,
                                                        const std::vector<RuleFile>& files) {
    const Result<std::vector<ResolvedPhase>> resolved = ResolvePhases(settings, files);
    if (!resolved.has_value()) {
        return {{resolved.error().mKeyPath, Rank::Village}};
    }
    std::vector<std::pair<std::string, Rank>> phases;
    for (const ResolvedPhase& phase : *resolved) {
        phases.emplace_back(files[phase.mRuleFile].mDistrictKinds[phase.mDistrictKind].mName,
                            phase.mRank);
    }
    return phases;
}

// A Settlement of the Gründerzeit alone, whose tenements only have the limits of every Phase.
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
}

TEST(Phases, ResolveEachPhaseToItsRuleFileDistrictKindAndRank) {
    const Result<std::vector<ResolvedPhase>> resolved =
        Resolve(Settings({PreIndustrial(100, "grown_town"), Gruenderzeit(900)}));
    ASSERT_TRUE(resolved.has_value()) << resolved.error().mMessage;
    ASSERT_EQ(resolved->size(), 2U);
    // Each named District Kind has all of its Phase.
    std::vector<double> grownTown(Files()[0].mDistrictKinds.size(), 0.0);
    grownTown[1] = 1.0;
    std::vector<double> tenements(Files()[1].mDistrictKinds.size(), 0.0);
    tenements[0] = 1.0;
    EXPECT_EQ((*resolved)[0], (ResolvedPhase{.mEra = "Pre-industrial",
                                             .mRuleFile = 0,
                                             .mDistrictKind = 1,
                                             .mShares = grownTown,
                                             .mRank = Rank::SmallTown,
                                             .mMainBuildings = 100,
                                             .mSettlementMainBuildings = 100}));
    EXPECT_EQ((*resolved)[1], (ResolvedPhase{.mEra = "Gründerzeit",
                                             .mRuleFile = 1,
                                             .mDistrictKind = 0,
                                             .mShares = tenements,
                                             .mRank = Rank::SmallTown,
                                             .mMainBuildings = 900,
                                             .mSettlementMainBuildings = 1000}));
}

TEST(Phases, CarryTheMainBuildingsAskedAndTheRegionOfTheSettlement) {
    SettlementSettings settings = Settings({PreIndustrial(30, "village"), Gruenderzeit(500)});
    settings.mRegion = Region::North;
    const Result<std::vector<ResolvedPhase>> resolved = Resolve(settings);
    ASSERT_TRUE(resolved.has_value()) << resolved.error().mMessage;
    ASSERT_EQ(resolved->size(), 2U);
    EXPECT_EQ((*resolved)[0].mMainBuildings, 30);
    EXPECT_EQ((*resolved)[1].mMainBuildings, 500);
    EXPECT_EQ((*resolved)[0].mRegion, Region::North);
    EXPECT_EQ((*resolved)[1].mRegion, Region::North);
}

TEST(Phases, AllPhasesTogetherHave20To10000MainBuildings) {
    EXPECT_EQ(MistakeOf(GruenderzeitOnly({19})).mKeyPath, "phases");
    EXPECT_TRUE(Resolve(GruenderzeitOnly({20})).has_value());
    EXPECT_TRUE(Resolve(GruenderzeitOnly({5000, 5000})).has_value());
    EXPECT_EQ(MistakeOf(GruenderzeitOnly({5000, 5001})).mKeyPath, "phases");
    EXPECT_EQ(MistakeOf(Settings({})).mKeyPath, "phases");
    // Far too many still are too many, and don't overflow into a number in the range.
    EXPECT_EQ(MistakeOf(GruenderzeitOnly({INT64_MAX, INT64_MAX, 20})).mKeyPath, "phases");
    // Nor do far too few.
    EXPECT_EQ(MistakeOf(GruenderzeitOnly({INT64_MIN, -INT64_MAX, 50})).mKeyPath, "phases");
}

TEST(Phases, AFirstPhaseOfAnyDistrictKindHasAtLeast20MainBuildings) {
    // A later Phase brings the Settlement to at least 20, so only the first Phase's limit is
    // broken.
    EXPECT_EQ(MistakeOf(GruenderzeitOnly({19, 20})).mKeyPath, "phases[0].main_buildings");
    EXPECT_TRUE(Resolve(GruenderzeitOnly({20, 20})).has_value());
    // Below 0, it would let a later Phase ask for more than the whole Settlement may have.
    EXPECT_EQ(MistakeOf(GruenderzeitOnly({-5000, 15000})).mKeyPath, "phases[0].main_buildings");
    EXPECT_EQ(MistakeOf(GruenderzeitOnly({INT64_MIN, INT64_MAX, 21})).mKeyPath,
              "phases[0].main_buildings");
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

TEST(Phases, AnOldTownCentreIsToldByItsMarketSquareNotItsName) {
    const std::vector<RuleFile> files = SmallFile(R"(
[fair]
streets = { technique = "grown_lanes", centre = "market" }
[fair.amenities]
market_square = { at_most = 1, where = "centre", area = 1400 }

[old_town]
streets = { technique = "grown_lanes", centre = "crossing" }
)");
    const std::vector<std::pair<std::string, Rank>> mistake = {
        {"phases[0].main_buildings", Rank::Village}};
    EXPECT_EQ(KindsAndRanks(Settings({PreIndustrial(79, "fair")}), files), mistake);
    EXPECT_EQ(KindsAndRanks(Settings({PreIndustrial(80, "fair")}), files),
              (std::vector<std::pair<std::string, Rank>>{{"fair", Rank::SmallTown}}));
    // Without a market square it is a village, whatever its name.
    EXPECT_EQ(KindsAndRanks(Settings({PreIndustrial(350, "old_town")}), files),
              (std::vector<std::pair<std::string, Rank>>{{"old_town", Rank::Village}}));
}

TEST(Phases, TheCentreOfAVillageCanBeAWordOrHaveSeveralCases) {
    const std::vector<RuleFile> files = SmallFile(R"(
[at_crossing]
streets = { technique = "grown_lanes", centre = "crossing" }

[by_road]
streets = { technique = "grown_lanes", centre = "road" }

[either]
streets = { technique = "grown_lanes", centre = [
  { when = "phase.main_buildings <= 45", do = "road" },
  { do = "crossing" },
] }
)");
    const std::vector<std::pair<std::string, Rank>> mistake = {
        {"phases[0].main_buildings", Rank::Village}};
    // 350 where the Centre can be a crossing, in any of its cases, and 45 where it never is.
    const std::vector<std::pair<std::string, std::int64_t>> most = {
        {"at_crossing", 350}, {"by_road", 45}, {"either", 350}};
    for (const auto& [kind, mainBuildings] : most) {
        SCOPED_TRACE(kind);
        EXPECT_EQ(KindsAndRanks(Settings({PreIndustrial(mainBuildings, kind)}), files),
                  (std::vector<std::pair<std::string, Rank>>{{kind, Rank::Village}}));
        EXPECT_EQ(KindsAndRanks(Settings({PreIndustrial(mainBuildings + 1, kind)}), files),
                  mistake);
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
        GruenderzeitOnly({19, 100}),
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

TEST(Phases, InABoroughALaterPreIndustrialPhaseIsABigCity) {
    // Only a District Kind that lays out its streets in another way can stand in a later Phase.
    const std::vector<RuleFile> files = SmallFile(R"(
[farms]
streets = { technique = "grid" }
)");
    SettlementSettings borough =
        Settings({PreIndustrial(100, "farms"), PreIndustrial(100, "farms")});
    borough.mBorough = true;
    EXPECT_EQ(KindsAndRanks(borough, files),
              (std::vector<std::pair<std::string, Rank>>{{"farms", Rank::Village},
                                                         {"farms", Rank::BigCity}}));
}

TEST(Phases, ALaterPhaseOfATownTakesItsDistrictKindsByTheRaisedRank) {
    // The market square of `fair` raises both Ranks. The first Phase picked `fair` as a village,
    // the later one takes only what belongs to a small town.
    const std::vector<RuleFile> files = SmallFile(R"(
[fair]
belongs = [ { when = "rank is village", share = 100 } ]
streets = { technique = "grown_lanes", centre = "market" }
[fair.amenities]
market_square = { at_most = 1, where = "centre", area = 1400 }

[rows]
belongs = [ { when = "not rank is village", share = 100 } ]
)");
    const SettlementSettings settings = Settings({PreIndustrial(100), PreIndustrial(100)});
    EXPECT_EQ(KindsAndRanks(settings, files),
              (std::vector<std::pair<std::string, Rank>>{{"fair", Rank::SmallTown},
                                                         {"rows", Rank::SmallTown}}));
    const Result<std::vector<ResolvedPhase>> resolved = ResolvePhases(settings, files);
    ASSERT_TRUE(resolved.has_value()) << resolved.error().mMessage;
    EXPECT_EQ((*resolved)[0].mShares, (std::vector<double>{1.0, 0.0}));
    EXPECT_EQ((*resolved)[1].mShares, (std::vector<double>{0.0, 1.0}));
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

TEST(Phases, BelongsAsksAboutTheRegionAndTheMainBuildingsOfThePhase) {
    const std::vector<RuleFile> files = SmallFile(R"(
[northern]
belongs = [ { when = "region is north", share = 100 } ]

[small]
belongs = [ { when = "region is centre_and_south and phase.main_buildings < 100", share = 100 } ]

[large]
belongs = [ { when = "region is centre_and_south and phase.main_buildings >= 100", share = 100 } ]
)");
    // The second Phase asks about its own Main Buildings, not about all so far.
    SettlementSettings settings = Settings({PreIndustrial(100), PreIndustrial(99)});
    EXPECT_EQ(KindsAndRanks(settings, files),
              (std::vector<std::pair<std::string, Rank>>{{"large", Rank::Village},
                                                         {"small", Rank::Village}}));
    settings.mRegion = Region::North;
    EXPECT_EQ(KindsAndRanks(settings, files),
              (std::vector<std::pair<std::string, Rank>>{{"northern", Rank::Village},
                                                         {"northern", Rank::Village}}));
}

TEST(Phases, EachPhaseRollsItsDistrictKindFromTheSeedItsStreamAndItsIndex) {
    const std::vector<RuleFile> files = SmallFile(R"(
[first]
belongs = [ { when = "rank is village", share = 50 } ]

[second]
belongs = [ { when = "rank is village", share = 50 } ]
)");
    // Any other roll would change every Settlement that is already made (ADR 0008).
    const auto kindOf = [](std::uint64_t seed, std::uint64_t phase) -> std::string {
        return ToUnitDouble(Hash(seed, StreamId::DistrictKind, phase)) < 0.5 ? "first" : "second";
    };
    std::int32_t different = 0;
    for (std::uint64_t seed = 0; seed < 100; ++seed) {
        const std::string first = kindOf(seed, 0);
        const std::string second = kindOf(seed, 1);
        ASSERT_EQ(KindsAndRanks(Settings({PreIndustrial(100), PreIndustrial(100)}, seed), files),
                  (std::vector<std::pair<std::string, Rank>>{{first, Rank::Village},
                                                             {second, Rank::Village}}))
            << seed;
        different += first != second ? 1 : 0;
    }
    // The two Phases often differ, so the check above does tell their rolls apart.
    EXPECT_GE(different, 25);
}

namespace {

// The built-in Rule Files of the Pre-industrial Era and the Gründerzeit, whose District Kinds have
// `belongs`.
const std::vector<RuleFile>& BuiltInFiles() {
    static const std::vector<RuleFile> files = [] {
        std::vector<RuleFile> read;
        for (const std::string_view era : {"Pre-industrial", "Gründerzeit"}) {
            std::optional<RuleFile> file = ReadBuiltInOfEra(era);
            EXPECT_TRUE(file.has_value()) << era;
            if (file.has_value()) {
                read.push_back(std::move(*file));
            }
        }
        return read;
    }();
    return files;
}

// The share of each District Kind of Phase `phase` of `settings`, by name, those above 0 alone.
std::map<std::string, double> SharesOf(const SettlementSettings& settings, std::size_t phase) {
    const Result<std::vector<ResolvedPhase>> resolved = ResolvePhases(settings, BuiltInFiles());
    if (!resolved.has_value() || resolved->size() <= phase) {
        ADD_FAILURE() << (resolved.has_value() ? "too few Phases" : resolved.error().mMessage);
        return {};
    }
    const ResolvedPhase& resolvedPhase = (*resolved)[phase];
    const RuleFile& file = BuiltInFiles()[resolvedPhase.mRuleFile];
    EXPECT_EQ(resolvedPhase.mShares.size(), file.mDistrictKinds.size());
    std::map<std::string, double> shares;
    double sum = 0.0;
    for (std::size_t i = 0; i < resolvedPhase.mShares.size(); ++i) {
        sum += resolvedPhase.mShares[i];
        if (resolvedPhase.mShares[i] > 0.0) {
            shares[file.mDistrictKinds[i].mName] = resolvedPhase.mShares[i];
        }
    }
    EXPECT_NEAR(sum, 1.0, 1e-12);
    return shares;
}

void ExpectShares(const std::map<std::string, double>& shares,
                  const std::map<std::string, double>& expected) {
    ASSERT_EQ(shares.size(), expected.size());
    for (const auto& [kind, share] : expected) {
        ASSERT_TRUE(shares.contains(kind)) << kind;
        EXPECT_NEAR(shares.at(kind), share, 1e-12) << kind;
    }
}

// A grown town of 130, then a Gründerzeit Phase of `mainBuildings` that names `kind`, if set.
SettlementSettings OnGrownTown(std::int64_t mainBuildings, std::optional<std::string> kind = {},
                               bool borough = false) {
    SettlementSettings settings = Settings({PreIndustrial(130, "grown_town"),
                                            {.mEra = "Gründerzeit",
                                             .mMainBuildings = mainBuildings,
                                             .mDistrictKind = std::move(kind)}});
    settings.mBorough = borough;
    return settings;
}

} // namespace

TEST(Phases, ALaterPhaseThatNamesNoDistrictKindTakesTheSharesOfBelongsScaledTo1) {
    // The ticket's numbers: 45, 40 and 15 with villas from 500 on, 60 and 40 below, and 80 and 20
    // in a big city, and so in every Borough.
    ExpectShares(SharesOf(OnGrownTown(900), 1),
                 {{"tenements", 0.45}, {"rows", 0.40}, {"villas", 0.15}});
    ExpectShares(SharesOf(OnGrownTown(140), 1), {{"tenements", 0.60}, {"rows", 0.40}});
    ExpectShares(SharesOf(OnGrownTown(900, {}, true), 1), {{"tenements", 0.80}, {"rows", 0.20}});
    SettlementSettings bigCity = OnGrownTown(900);
    bigCity.mPhases[1].mRank = Rank::BigCity;
    ExpectShares(SharesOf(bigCity, 1), {{"tenements", 0.80}, {"rows", 0.20}});
}

TEST(Phases, ANamedDistrictKindAndThatOfTheFirstPhaseTakeAShareOf1) {
    ExpectShares(SharesOf(OnGrownTown(900, "villas"), 1), {{"villas", 1.0}});
    ExpectShares(SharesOf(OnGrownTown(900), 0), {{"grown_town", 1.0}});
    // A first Phase that names none keeps the one it picks.
    const SettlementSettings picked = Settings({PreIndustrial(130)});
    const Result<std::vector<ResolvedPhase>> resolved = ResolvePhases(picked, BuiltInFiles());
    ASSERT_TRUE(resolved.has_value());
    const std::string kind =
        BuiltInFiles()[0].mDistrictKinds[resolved->front().mDistrictKind].mName;
    ExpectShares(SharesOf(picked, 0), {{kind, 1.0}});
}

TEST(Phases, AFirstPhaseOfGridsWithoutACentreStartsAsALaterOne) {
    const std::optional<RuleFile> gruenderzeit = ReadBuiltInOfEra("Gründerzeit");
    ASSERT_TRUE(gruenderzeit.has_value());
    for (const CityGrammar::Detail::DistrictKind& kind : gruenderzeit->mDistrictKinds) {
        EXPECT_TRUE(CityGrammar::Detail::StartsAsLaterPhase(kind)) << kind.mName;
    }
    // A village, a grown and a planned town have a `centre` or streets of their own.
    for (const CityGrammar::Detail::DistrictKind& kind : Files()[0].mDistrictKinds) {
        EXPECT_FALSE(CityGrammar::Detail::StartsAsLaterPhase(kind)) << kind.mName;
    }
}

TEST(Phases, AFirstPhaseThatStartsAsALaterOneTakesTheSharesOfEveryDistrictKind) {
    const std::optional<RuleFile> gruenderzeit = ReadBuiltInOfEra("Gründerzeit");
    ASSERT_TRUE(gruenderzeit.has_value());
    const std::vector<RuleFile> files = {*gruenderzeit};
    SettlementSettings settings =
        Settings({PhaseSettings{.mEra = "Gründerzeit", .mMainBuildings = 900}});
    const Result<std::vector<ResolvedPhase>> resolved = ResolvePhases(settings, files);
    ASSERT_TRUE(resolved.has_value()) << resolved.error().mMessage;
    EXPECT_TRUE(resolved->front().mGrowsAsLater);
    const std::vector<double> percent = CityGrammar::Detail::BelongsShares(
        *gruenderzeit,
        CityGrammar::Detail::EverywhereFacts(Rank::SmallTown, Region::CentreAndSouth, 900, 900));
    ASSERT_EQ(resolved->front().mShares.size(), percent.size());
    std::size_t withShare = 0;
    for (std::size_t i = 0; i < percent.size(); ++i) {
        EXPECT_DOUBLE_EQ(resolved->front().mShares[i], percent[i] / 100.0) << i;
        withShare += percent[i] > 0.0 ? 1U : 0U;
    }
    EXPECT_GE(withShare, 2U);
    // One named has all of it.
    settings.mPhases.front().mDistrictKind = "villas";
    const Result<std::vector<ResolvedPhase>> named = ResolvePhases(settings, files);
    ASSERT_TRUE(named.has_value()) << named.error().mMessage;
    EXPECT_EQ(named->front().mShares, (std::vector<double>{0.0, 0.0, 1.0}));
    EXPECT_TRUE(named->front().mGrowsAsLater);
}

TEST(Phases, OnlyGridsWithoutACentreStartAsALaterPhaseAWordOrAChoice) {
    const std::vector<RuleFile> files = SmallFile(R"(
[grids_with_centre]
streets = { technique = "grids_between_main_streets", centre = "crossing" }

[lanes]
streets = { technique = "grown_lanes" }

[rolled]
streets = { technique = "layout" }
[rolled.choices]
layout = { per = "district", from = "50%: grids_between_main_streets | 50%: cut_in_two" }

[rolled_lanes]
streets = { technique = "layout" }
[rolled_lanes.choices]
layout = { per = "district", from = "50%: grown_lanes | 50%: parallel_streets" }
)");
    ASSERT_EQ(files.size(), 1U);
    std::map<std::string, bool> starts;
    for (const CityGrammar::Detail::DistrictKind& kind : files.front().mDistrictKinds) {
        starts[kind.mName] = CityGrammar::Detail::StartsAsLaterPhase(kind);
    }
    EXPECT_EQ(starts, (std::map<std::string, bool>{{"grids_with_centre", false},
                                                   {"lanes", false},
                                                   {"rolled", true},
                                                   {"rolled_lanes", false}}));
}

TEST(Phases, AFirstPhaseThatCouldRollLanesOrGridsIsRefused) {
    const std::vector<RuleFile> files = SmallFile(R"(
[mixed]
belongs = []
streets = { technique = "layout" }
[mixed.choices]
layout = { per = "district", from = "50%: parallel_streets | 50%: grids_between_main_streets" }

[mixed_with_centre]
belongs = []
streets = { technique = "layout", centre = "crossing" }
[mixed_with_centre.choices]
layout = { per = "district", from = "50%: grown_lanes | 50%: cut_in_two" }

[grids]
belongs = [ { when = "phase.main_buildings >= 20", share = 100 } ]
streets = { technique = "grids_between_main_streets" }
)");
    ASSERT_EQ(files.size(), 1U);
    // Also with more Main Buildings than a village of lanes may have: the technique is the mistake.
    for (const std::int64_t mainBuildings : {40, 900}) {
        for (const auto& [kind, lanes, grids] :
             {std::tuple{"mixed", "parallel_streets", "grids_between_main_streets"},
              std::tuple{"mixed_with_centre", "grown_lanes", "cut_in_two"}}) {
            const Result<std::vector<ResolvedPhase>> resolved =
                ResolvePhases(Settings({PreIndustrial(mainBuildings, kind)}), files);
            ASSERT_FALSE(resolved.has_value()) << kind << " " << mainBuildings;
            EXPECT_EQ(resolved.error().mCode, ErrorCode::OutOfRange);
            EXPECT_EQ(resolved.error().mKeyPath, "phases[0].district_kind");
            EXPECT_EQ(resolved.error().mMessage,
                      std::format("The District Kind {} can lay out its streets as {} or as {}, so "
                                  "it isn't clear how the first Phase grows. Give it one "
                                  "technique.",
                                  kind, lanes, grids));
        }
    }
    // One that no Phase builds does no harm.
    EXPECT_TRUE(ResolvePhases(Settings({PreIndustrial(900)}), files).has_value());
}

TEST(Phases, AFirstPhaseOfGridsIsRefusedWhenAnotherKindWithAShareCouldRollLanes) {
    const std::vector<RuleFile> files = SmallFile(R"(
[grids]
belongs = [ { when = "phase.main_buildings >= 20", share = 50 } ]
streets = { technique = "grids_between_main_streets" }

[mixed]
belongs = [ { when = "phase.main_buildings >= 20", share = 50 } ]
streets = { technique = "layout" }
[mixed.choices]
layout = { per = "district", from = "50%: parallel_streets | 50%: cut_in_two" }
)");
    ASSERT_EQ(files.size(), 1U);
    // Whichever of the two the seed picks.
    for (std::uint64_t seed = 1; seed <= 8; ++seed) {
        const Result<std::vector<ResolvedPhase>> resolved =
            ResolvePhases(Settings({PreIndustrial(900)}, seed), files);
        ASSERT_FALSE(resolved.has_value()) << seed;
        EXPECT_EQ(resolved.error().mCode, ErrorCode::OutOfRange);
        EXPECT_EQ(resolved.error().mKeyPath, "phases[0].district_kind");
        EXPECT_TRUE(resolved.error().mMessage.starts_with("The District Kind mixed can"))
            << resolved.error().mMessage;
    }
    // Named, the grids have all of the Phase.
    EXPECT_TRUE(ResolvePhases(Settings({PreIndustrial(900, "grids")}), files).has_value());
}
