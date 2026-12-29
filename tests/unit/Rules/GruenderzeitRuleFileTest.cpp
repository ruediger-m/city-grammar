#include "Geometry/Grid.hpp"
#include "Growth/Phases.hpp"
#include "Layout/Layout.hpp"
#include "Layout/LotsFacts.hpp"
#include "RuleFileChecks.hpp"
#include "Rules/Evaluation.hpp"
#include "Rules/Facts.hpp"
#include "Rules/RuleFile.hpp"

#include <CityGrammar/Result.hpp>
#include <CityGrammar/RuleFiles.hpp>
#include <CityGrammar/SettlementSettings.hpp>

#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <iterator>
#include <optional>
#include <string>
#include <string_view>
#include <tuple>
#include <utility>
#include <variant>
#include <vector>

// The Rule File of the Gründerzeit that ships, built into the library, and the fact
// `settlement.main_buildings`.

using CityGrammar::PhaseSettings;
using CityGrammar::Rank;
using CityGrammar::Region;
using CityGrammar::Result;
using CityGrammar::SettlementSettings;
using CityGrammar::Detail::AmenityDefinition;
using CityGrammar::Detail::AmenityKind;
using CityGrammar::Detail::AmenityWhere;
using CityGrammar::Detail::BelongsShares;
using CityGrammar::Detail::Calculation;
using CityGrammar::Detail::Cases;
using CityGrammar::Detail::DistrictKind;
using CityGrammar::Detail::Evaluator;
using CityGrammar::Detail::EverywhereFacts;
using CityGrammar::Detail::FactValues;
using CityGrammar::Detail::MainBuildingsPer;
using CityGrammar::Detail::Place;
using CityGrammar::Detail::ResolvedPhase;
using CityGrammar::Detail::ResolvePhases;
using CityGrammar::Detail::RuleFile;
using CityGrammar::Detail::SliderDefinition;
using CityGrammar::Detail::SliderUnit;
using CityGrammar::Detail::TowerTop;
using CityGrammar::Detail::Value;
using CityGrammar::Detail::ValueKind;
using RuleFileChecks::ReadBuiltInOfEra;
using RuleFileChecks::RuleNames;

namespace {

const RuleFile& Gruenderzeit() {
    static const RuleFile file = ReadBuiltInOfEra("Gründerzeit").value_or(RuleFile{});
    return file;
}

std::size_t KindIndex(const RuleFile& file, std::string_view name) {
    const auto found = std::ranges::find(file.mDistrictKinds, name, &DistrictKind::mName);
    EXPECT_NE(found, file.mDistrictKinds.end()) << name;
    return static_cast<std::size_t>(found - file.mDistrictKinds.begin());
}

const DistrictKind& Kind(std::string_view name) {
    return Gruenderzeit().mDistrictKinds.at(KindIndex(Gruenderzeit(), name));
}

// The only case of the value `key` of `lots` or `streets`, which names a Slider.
std::string NamedIn(const std::optional<CityGrammar::Detail::Technique>& technique,
                    std::string_view key) {
    const Cases<Value>* cases = CityGrammar::Detail::CasesOf(technique, key);
    if (cases == nullptr || cases->size() != 1 ||
        cases->front().mDo.mValue.mKind != ValueKind::Name) {
        ADD_FAILURE() << key << " is no single name";
        return {};
    }
    return cases->front().mDo.mValue.mName.mText;
}

const AmenityDefinition* FindAmenity(const DistrictKind& kind, AmenityKind amenity) {
    const auto found = std::ranges::find(kind.mAmenities, amenity, &AmenityDefinition::mKind);
    return found != kind.mAmenities.end() ? &*found : nullptr;
}

// The facts for everywhere of a Phase of `phaseMainBuildings` with the Rank `rank`, in a
// Settlement of `settlementMainBuildings` so far.
FactValues Everywhere(Rank rank, double phaseMainBuildings,
                      double settlementMainBuildings = 1'000.0) {
    return EverywhereFacts(rank, Region::North, phaseMainBuildings, settlementMainBuildings);
}

// What the first applying case of `cases` of District Kind `kind` gives with `facts`.
std::optional<double> FirstNumber(std::string_view kind, const Cases<Calculation>& cases,
                                  const FactValues& facts) {
    Evaluator evaluator(Gruenderzeit(), KindIndex(Gruenderzeit(), kind), 1);
    for (const auto& oneCase : cases) {
        if (!oneCase.mWhen.has_value() ||
            evaluator.Holds(oneCase.mWhen->mValue, facts, Place{}).value_or(false)) {
            return evaluator.Calculate(oneCase.mDo.mValue, facts, Place{});
        }
    }
    return std::nullopt;
}

// Whether the `when` of `amenity`, if any, holds with `facts`.
bool Has(std::string_view kind, const AmenityDefinition& amenity, const FactValues& facts) {
    Evaluator evaluator(Gruenderzeit(), KindIndex(Gruenderzeit(), kind), 1);
    return !amenity.mWhen.has_value() ||
           evaluator.Holds(amenity.mWhen->mValue, facts, Place{}).value_or(false);
}

constexpr std::array kRanks = {Rank::Village, Rank::SmallTown, Rank::MiddleSizedTown,
                               Rank::BigCity};

} // namespace

TEST(GruenderzeitRuleFile, IsBuiltInWithItsThreeDistrictKindsSlidersAndCounts) {
    ASSERT_TRUE(ReadBuiltInOfEra("Gründerzeit").has_value());
    const RuleFile& file = Gruenderzeit();
    EXPECT_EQ(file.mEra, "Gründerzeit");
    std::vector<std::string> names;
    std::ranges::transform(file.mDistrictKinds, std::back_inserter(names), &DistrictKind::mName);
    EXPECT_EQ(names, (std::vector<std::string>{"tenements", "rows", "villas"}));

    // Name, value, min, max, step, label.
    using SliderLine = std::tuple<std::string, double, double, double, double, std::string>;
    std::vector<SliderLine> sliders;
    for (const SliderDefinition& slider : file.mSliders) {
        sliders.emplace_back(slider.mName, slider.mValue, slider.mMin, slider.mMax, slider.mStep,
                             slider.mLabel);
        EXPECT_EQ(slider.mUnit,
                  slider.mName == "rear_share" ? SliderUnit::Percent : SliderUnit::Metres)
            << slider.mName;
    }
    EXPECT_EQ(sliders, (std::vector<SliderLine>{
                           {"rear_share", 50.0, 0.0, 100.0, 5.0, "Rear buildings"},
                           {"tenement_width", 18.0, 12.0, 30.0, 0.5, "Lot width"},
                           {"tenement_block", 140.0, 80.0, 220.0, 10.0, "Block length"},
                           {"row_width", 8.0, 5.5, 12.0, 0.5, "Lot width"},
                           {"villa_width", 20.0, 16.0, 34.0, 1.0, "Lot width"},
                       }));
    EXPECT_EQ(NamedIn(Kind("tenements").mLots, "width"), "tenement_width");
    EXPECT_EQ(NamedIn(Kind("tenements").mStreets, "block_length"), "tenement_block");
    EXPECT_EQ(NamedIn(Kind("rows").mLots, "width"), "row_width");
    EXPECT_EQ(NamedIn(Kind("villas").mLots, "width"), "villa_width");

    // Name, what they are counted on, how many.
    for (const auto& [kind, per, count] :
         {std::tuple{"tenements", MainBuildingsPer::HundredMetresOfStreetFront, 4.3},
          std::tuple{"rows", MainBuildingsPer::HundredMetresOfStreetFront, 10.1},
          std::tuple{"villas", MainBuildingsPer::HectareOfBlocks, 11.9}}) {
        SCOPED_TRACE(kind);
        ASSERT_TRUE(Kind(kind).mMainBuildingsFit.has_value());
        EXPECT_EQ(Kind(kind).mMainBuildingsFit->mPer, per);
        EXPECT_EQ(Kind(kind).mMainBuildingsFit->mCount.mValue, count);
    }

    // `floors` comes after the choices that were there before, and the choices of how a building
    // looks, one per building, after it.
    for (const auto& [kind, choices, look] :
         {std::tuple{"tenements", std::vector<std::string>{"fullness", "rear_building", "floors"},
                     std::vector<std::string>{"brick_walls", "stone_ground_floor", "roofing",
                                              "bays", "balconies"}},
          std::tuple{"rows", std::vector<std::string>{"wing_length", "floors"},
                     std::vector<std::string>{"roofing", "bays", "balconies"}},
          std::tuple{"villas", std::vector<std::string>{"double", "width", "depth", "floors"},
                     std::vector<std::string>{"roofing"}}}) {
        SCOPED_TRACE(kind);
        std::vector<std::string> read;
        std::ranges::transform(Kind(kind).mChoices, std::back_inserter(read),
                               &CityGrammar::Detail::ChoiceDefinition::mName);
        std::vector<std::string> expected = choices;
        expected.insert(expected.end(), look.begin(), look.end());
        EXPECT_EQ(read, expected);
        ASSERT_EQ(Kind(kind).mChoices.size(), expected.size());
        EXPECT_EQ(Kind(kind).mChoices.at(choices.size() - 1).mPer,
                  CityGrammar::Detail::ChoicePer::Lot);
        for (std::size_t i = choices.size(); i < expected.size(); ++i) {
            EXPECT_EQ(Kind(kind).mChoices[i].mPer, CityGrammar::Detail::ChoicePer::Building);
        }
    }

    // Each District Kind has the rules of the Amenities after its own.
    for (const auto& [kind, own] :
         {std::pair{"tenements", std::vector<std::string>{"Lot", "Yard", "Wing"}},
          std::pair{"rows", std::vector<std::string>{"Lot", "Yard", "Wing"}},
          std::pair{"villas", std::vector<std::string>{"Lot", "House"}}}) {
        SCOPED_TRACE(kind);
        std::vector<std::string> expected = own;
        for (const std::string amenity :
             {"School", "TownHall", "MarketHall", "Court", "CourtWings", "CourtSide"}) {
            expected.push_back(amenity);
        }
        EXPECT_EQ(RuleNames(Kind(kind).mPlacementRules), expected);
    }
}

TEST(GruenderzeitRuleFile, BelongsByRankAndTheMainBuildingsOfThePhase) {
    // tenements, rows and villas, in percent.
    for (const Rank rank : kRanks) {
        SCOPED_TRACE(static_cast<int>(rank));
        const bool bigCity = rank == Rank::BigCity;
        EXPECT_EQ(BelongsShares(Gruenderzeit(), Everywhere(rank, 499.0)),
                  bigCity ? (std::vector<double>{80.0, 20.0, 0.0})
                          : (std::vector<double>{60.0, 40.0, 0.0}));
        EXPECT_EQ(BelongsShares(Gruenderzeit(), Everywhere(rank, 500.0)),
                  bigCity ? (std::vector<double>{80.0, 20.0, 0.0})
                          : (std::vector<double>{45.0, 40.0, 15.0}));
    }
}

TEST(GruenderzeitRuleFile, GivesEachDistrictKindTheAmenitiesOfTheTable) {
    // How many Main Buildings one is due for, or how many at most, and where.
    struct Line {
        AmenityKind mKind;
        std::optional<double> mOnePer;
        std::optional<std::int64_t> mAtMost;
        AmenityWhere mWhere;
    };
    const auto lines = [](double square, double church, double school,
                          std::optional<double> marketHall) {
        std::vector<Line> made = {
            {AmenityKind::Square, square, std::nullopt, AmenityWhere::MainStreet},
            {AmenityKind::Church, church, std::nullopt, AmenityWhere::Square},
            {AmenityKind::School, school, std::nullopt, AmenityWhere::SideStreet},
            {AmenityKind::Park, 1'000.0, std::nullopt, AmenityWhere::OuterEdge}};
        if (marketHall.has_value()) {
            made.push_back(
                {AmenityKind::MarketHall, marketHall, std::nullopt, AmenityWhere::MainStreet});
        }
        made.push_back({AmenityKind::Court, std::nullopt, 1, AmenityWhere::Corner});
        made.push_back({AmenityKind::TownHall, std::nullopt, 1, AmenityWhere::Square});
        made.push_back({AmenityKind::Cemetery, std::nullopt, 1, AmenityWhere::OuterEdge});
        return made;
    };
    for (const auto& [kind, expected] :
         {std::pair{"tenements", lines(250.0, 600.0, 300.0, 1'000.0)},
          std::pair{"rows", lines(600.0, 1'000.0, 700.0, std::nullopt)},
          std::pair{"villas", lines(300.0, 800.0, 600.0, std::nullopt)}}) {
        SCOPED_TRACE(kind);
        const std::vector<AmenityDefinition>& read = Kind(kind).mAmenities;
        ASSERT_EQ(read.size(), expected.size());
        for (std::size_t i = 0; i < read.size(); ++i) {
            SCOPED_TRACE(read[i].mName);
            EXPECT_EQ(read[i].mKind, expected[i].mKind);
            EXPECT_EQ(read[i].mOnePer.has_value(), expected[i].mOnePer.has_value());
            if (read[i].mOnePer.has_value() && expected[i].mOnePer.has_value()) {
                EXPECT_EQ(read[i].mOnePer->mValue, *expected[i].mOnePer);
            }
            EXPECT_EQ(read[i].mAtMost.has_value(), expected[i].mAtMost.has_value());
            if (read[i].mAtMost.has_value() && expected[i].mAtMost.has_value()) {
                EXPECT_EQ(read[i].mAtMost->mValue, *expected[i].mAtMost);
            }
            EXPECT_EQ(read[i].mWhere.mValue, expected[i].mWhere);
        }

        // A square and a park take a whole Block, so they have no size.
        for (const AmenityKind wholeBlock : {AmenityKind::Square, AmenityKind::Park}) {
            const AmenityDefinition* amenity = FindAmenity(Kind(kind), wholeBlock);
            ASSERT_NE(amenity, nullptr);
            EXPECT_TRUE(amenity->mWidthM.empty() && amenity->mLengthM.empty() &&
                        amenity->mAreaSquareM.empty());
        }
        const AmenityDefinition* church = FindAmenity(Kind(kind), AmenityKind::Church);
        ASSERT_NE(church, nullptr);
        const FactValues town = Everywhere(Rank::SmallTown, 600.0);
        EXPECT_EQ(FirstNumber(kind, church->mWidthM, town), 26.0);
        EXPECT_EQ(FirstNumber(kind, church->mLengthM, town), 50.0);
        EXPECT_EQ(FirstNumber(kind, church->mTowerHeightM, town), 37.0);
        ASSERT_EQ(church->mTowerTop.size(), 1U);
        EXPECT_EQ(std::get<TowerTop>(church->mTowerTop[0].mDo.mValue), TowerTop::Spire);

        const AmenityDefinition* school = FindAmenity(Kind(kind), AmenityKind::School);
        ASSERT_NE(school, nullptr);
        EXPECT_EQ(FirstNumber(kind, school->mWidthM, town), 60.0);
        const AmenityDefinition* townHall = FindAmenity(Kind(kind), AmenityKind::TownHall);
        ASSERT_NE(townHall, nullptr);
        EXPECT_EQ(FirstNumber(kind, townHall->mWidthM, town), 40.0);
        EXPECT_EQ(FirstNumber(kind, townHall->mLengthM, town), 30.0);

        // The court is larger in a big city.
        const AmenityDefinition* court = FindAmenity(Kind(kind), AmenityKind::Court);
        ASSERT_NE(court, nullptr);
        for (const Rank rank : {Rank::SmallTown, Rank::MiddleSizedTown}) {
            EXPECT_EQ(FirstNumber(kind, court->mWidthM, Everywhere(rank, 600.0)), 40.0);
            EXPECT_EQ(FirstNumber(kind, court->mLengthM, Everywhere(rank, 600.0)), 35.0);
        }
        EXPECT_EQ(FirstNumber(kind, court->mWidthM, Everywhere(Rank::BigCity, 600.0)), 70.0);
        EXPECT_EQ(FirstNumber(kind, court->mLengthM, Everywhere(Rank::BigCity, 600.0)), 55.0);

        // The court, the town hall and the cemetery aren't in a village, the market hall only in
        // a big city.
        for (const AmenityDefinition& amenity : Kind(kind).mAmenities) {
            SCOPED_TRACE(amenity.mName);
            const bool notInVillage = amenity.mKind == AmenityKind::Court ||
                                      amenity.mKind == AmenityKind::TownHall ||
                                      amenity.mKind == AmenityKind::Cemetery;
            const bool onlyInBigCity = amenity.mKind == AmenityKind::MarketHall;
            for (const Rank rank : kRanks) {
                const bool has = onlyInBigCity ? rank == Rank::BigCity
                                               : !(notInVillage && rank == Rank::Village);
                EXPECT_EQ(Has(kind, amenity, Everywhere(rank, 600.0)), has)
                    << static_cast<int>(rank);
            }
        }
    }
}

TEST(GruenderzeitRuleFile, GivesTheCemeteryOfASettlementOf1030MainBuildings20600SquareMetres) {
    for (const std::string_view kind : {"tenements", "rows", "villas"}) {
        SCOPED_TRACE(kind);
        const AmenityDefinition* cemetery = FindAmenity(Kind(kind), AmenityKind::Cemetery);
        ASSERT_NE(cemetery, nullptr);
        EXPECT_TRUE(cemetery->mWidthM.empty() && cemetery->mLengthM.empty());
        // Only the Main Buildings of the whole Settlement count, not those of the Phase.
        EXPECT_EQ(FirstNumber(kind, cemetery->mAreaSquareM,
                              Everywhere(Rank::MiddleSizedTown, 500.0, 1'030.0)),
                  20'600.0);
        EXPECT_EQ(FirstNumber(kind, cemetery->mAreaSquareM,
                              Everywhere(Rank::MiddleSizedTown, 1'030.0, 2'000.0)),
                  40'000.0);
    }
}

namespace {

std::vector<RuleFile> BuiltInFiles() {
    std::vector<RuleFile> files;
    for (const std::string_view era : {"Pre-industrial", "Gründerzeit"}) {
        std::optional<RuleFile> file = ReadBuiltInOfEra(era);
        EXPECT_TRUE(file.has_value()) << era;
        files.push_back(std::move(file).value_or(RuleFile{}));
    }
    return files;
}

PhaseSettings PhaseOf(std::string era, std::int64_t mainBuildings, std::string kind) {
    return {.mEra = std::move(era), .mMainBuildings = mainBuildings, .mDistrictKind = kind};
}

} // namespace

TEST(SettlementMainBuildings, IsThoseOfTheOnlyPhase) {
    const std::vector<RuleFile> files = BuiltInFiles();
    const SettlementSettings settings{.mSeed = 5,
                                      .mPhases = {PhaseOf("Pre-industrial", 40, "village")}};
    const Result<std::vector<ResolvedPhase>> resolved = ResolvePhases(settings, files);
    ASSERT_TRUE(resolved.has_value()) << resolved.error().mMessage;
    ASSERT_EQ(resolved->size(), 1U);
    EXPECT_EQ((*resolved)[0].mMainBuildings, 40);
    EXPECT_EQ((*resolved)[0].mSettlementMainBuildings, 40);

    const FactValues facts = EverywhereFacts(Rank::Village, Region::North, 40.0, 40.0);
    EXPECT_EQ(std::get<double>(facts.Get("settlement.main_buildings")), 40.0);
}

TEST(SettlementMainBuildings, AddsUpThisPhaseAndAllBeforeIt) {
    const std::vector<RuleFile> files = BuiltInFiles();
    const SettlementSettings settings{.mSeed = 5,
                                      .mPhases = {PhaseOf("Pre-industrial", 30, "village"),
                                                  PhaseOf("Gründerzeit", 500, "tenements"),
                                                  PhaseOf("Gründerzeit", 500, "rows")}};
    const Result<std::vector<ResolvedPhase>> resolved = ResolvePhases(settings, files);
    ASSERT_TRUE(resolved.has_value()) << resolved.error().mMessage;
    ASSERT_EQ(resolved->size(), 3U);
    std::vector<std::int64_t> phase;
    std::vector<std::int64_t> settlement;
    for (const ResolvedPhase& resolvedPhase : *resolved) {
        phase.push_back(resolvedPhase.mMainBuildings);
        settlement.push_back(resolvedPhase.mSettlementMainBuildings);
    }
    EXPECT_EQ(phase, (std::vector<std::int64_t>{30, 500, 500}));
    EXPECT_EQ(settlement, (std::vector<std::int64_t>{30, 530, 1'030}));

    // So the cemetery of the last Phase takes 20 m² for each of the 1,030.
    const ResolvedPhase& last = resolved->back();
    const FactValues facts =
        EverywhereFacts(last.mRank, last.mRegion, static_cast<double>(last.mMainBuildings),
                        static_cast<double>(last.mSettlementMainBuildings));
    EXPECT_EQ(std::get<double>(facts.Get("phase.main_buildings")), 500.0);
    EXPECT_EQ(std::get<double>(facts.Get("settlement.main_buildings")), 1'030.0);
    const AmenityDefinition* cemetery = FindAmenity(Kind("rows"), AmenityKind::Cemetery);
    ASSERT_NE(cemetery, nullptr);
    EXPECT_EQ(FirstNumber("rows", cemetery->mAreaSquareM, facts), 20'600.0);
}

TEST(SettlementMainBuildings, IsAFactOfTheLotsTooAsThePhaseSays) {
    using CityGrammar::Detail::MetresToGu;
    CityGrammar::Detail::Layout layout;
    const auto at = [](double eastM, double northM) {
        return CityGrammar::Detail::GridPoint{.mEast = MetresToGu(eastM),
                                              .mNorth = MetresToGu(northM)};
    };
    layout.mBlocks.push_back(
        {.mArea = {{at(0.0, 0.0), at(20.0, 0.0), at(20.0, 20.0), at(0.0, 20.0)}}});
    const CityGrammar::Detail::PhaseFacts phase{.mRank = "small_town",
                                                .mRegion = "north",
                                                .mMainBuildings = 500.0,
                                                .mSettlementMainBuildings = 1'030.0};
    const FactValues facts = CityGrammar::Detail::LotsFacts(layout, 0, phase, {});
    EXPECT_EQ(std::get<double>(facts.Get("phase.main_buildings")), 500.0);
    EXPECT_EQ(std::get<double>(facts.Get("settlement.main_buildings")), 1'030.0);
}
