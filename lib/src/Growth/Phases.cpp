#include "Growth/Phases.hpp"

#include "Basics/Hash.hpp"
#include "Rules/Evaluation.hpp"
#include "Rules/Facts.hpp"
#include "Rules/Notation.hpp"
#include "Rules/RuleFile.hpp"

#include <CityGrammar/Result.hpp>
#include <CityGrammar/SettlementSettings.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <format>
#include <initializer_list>
#include <limits>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

namespace CityGrammar::Detail {

namespace {

constexpr std::int64_t kFewestMainBuildings = 20;
constexpr std::int64_t kMostMainBuildings = 10'000;
constexpr std::int64_t kMostMainBuildingsOfVillage = 350;
constexpr std::int64_t kMostMainBuildingsOfVillageWithoutCrossing = 45;
constexpr std::int64_t kFewestMainBuildingsOfOldTownCentre = 80;
constexpr std::int64_t kMostMainBuildingsOfOldTownCentre = 200;

// The most Main Buildings of each Rank but big city, which has no limit.
constexpr std::int64_t kMostMainBuildingsOfRankVillage = 500;
constexpr std::int64_t kMostMainBuildingsOfRankSmallTown = 2'000;
constexpr std::int64_t kMostMainBuildingsOfRankMiddleSizedTown = 10'000;

Unexpected Mistake(std::string message, std::string keyPath) {
    return Unexpected(Error{.mCode = ErrorCode::OutOfRange,
                            .mMessage = std::move(message),
                            .mKeyPath = std::move(keyPath)});
}

std::string PhaseKey(std::size_t phase, std::string_view setting) {
    return std::format("phases[{}].{}", phase, setting);
}

// `a + b`, or the nearest limit of std::int64_t when that overflows, so that a number of Main
// Buildings that is far too large stays too large.
std::int64_t AddSaturated(std::int64_t a, std::int64_t b) noexcept {
    if (b > 0 && a > std::numeric_limits<std::int64_t>::max() - b) {
        return std::numeric_limits<std::int64_t>::max();
    }
    if (b < 0 && a < std::numeric_limits<std::int64_t>::min() - b) {
        return std::numeric_limits<std::int64_t>::min();
    }
    return a + b;
}

// Whether a case of `cases` gives the word `word`, as a word or as a result of a choice it names.
bool CanBeWord(const Cases<Value>* cases, const DistrictKind& kind, std::string_view word) {
    if (cases == nullptr) {
        return false;
    }
    return std::ranges::any_of(*cases, [&](const Case<Value>& valueCase) {
        const Value& value = valueCase.mDo.mValue;
        if (value.mKind == ValueKind::Word) {
            return value.mWord == word;
        }
        if (value.mKind == ValueKind::Name && value.mName.mKind == NameKind::Choice &&
            value.mName.mIndex < kind.mChoices.size()) {
            return std::ranges::any_of(kind.mChoices[value.mName.mIndex].mResults,
                                       [&](const NumberOrWord& result) {
                                           const auto* text = std::get_if<std::string>(&result);
                                           return text != nullptr && *text == word;
                                       });
        }
        return false;
    });
}

// The first of `words` that a case of the `technique` of the streets of `kind` can give; empty when
// none can.
std::string_view TechniqueAmong(const DistrictKind& kind,
                                std::initializer_list<std::string_view> words) {
    const Cases<Value>* technique = CasesOf(kind.mStreets, "technique");
    for (const std::string_view word : words) {
        if (CanBeWord(technique, kind, word)) {
            return word;
        }
    }
    return {};
}

// An old town centre is known by its market square, never by its name.
bool HasMarketSquare(const DistrictKind& kind) {
    return std::ranges::any_of(kind.mAmenities, [](const AmenityDefinition& amenity) {
        return amenity.mKind == AmenityKind::MarketSquare;
    });
}

// The technique of the streets of `kind` that lays out grids, as FirstPhaseTechnique gives one that
// keeps it to the first Phase.
std::string_view GridTechnique(const DistrictKind& kind) {
    return TechniqueAmong(kind, {"grids_between_main_streets", "cut_in_two"});
}

} // namespace

std::string_view FirstPhaseTechnique(const DistrictKind& kind) {
    return TechniqueAmong(kind, {"grown_lanes", "parallel_streets"});
}

bool StartsAsLaterPhase(const DistrictKind& kind) {
    return CasesOf(kind.mStreets, "centre") == nullptr && !GridTechnique(kind).empty();
}

// The limits apply to the District Kind once it is picked (simplest reading). One that later
// Phases can build too only has the lower limit that they have. Without it, a first Phase below 0
// would let a later one ask for more than the whole Settlement may have. That a village's `form`
// can never be `crossing` means: `streets.centre` is a word other than `crossing`, or names a
// choice none of whose results is `crossing` (simplest reading).
MainBuildingsRange FirstPhaseMainBuildings(const DistrictKind& kind) {
    if (FirstPhaseTechnique(kind).empty()) {
        return {.mFewest = kFewestMainBuildings, .mMost = kMostMainBuildings};
    }
    if (HasMarketSquare(kind)) {
        return {.mFewest = kFewestMainBuildingsOfOldTownCentre,
                .mMost = kMostMainBuildingsOfOldTownCentre};
    }
    if (!CanBeWord(CasesOf(kind.mStreets, "centre"), kind, "crossing")) {
        return {.mFewest = kFewestMainBuildings,
                .mMost = kMostMainBuildingsOfVillageWithoutCrossing};
    }
    return {.mFewest = kFewestMainBuildings, .mMost = kMostMainBuildingsOfVillage};
}

namespace {

// The mistake of a first Phase with Districts of `kind`, when its `technique` can give both streets
// that only a first Phase builds and grids: how the Phase grows would hang on a roll or a case.
Result<void> CheckOneWayToGrow(const DistrictKind& kind) {
    const std::string_view lanes = FirstPhaseTechnique(kind);
    const std::string_view grids = GridTechnique(kind);
    if (lanes.empty() || grids.empty()) {
        return {};
    }
    return Mistake(std::format("The District Kind {} can lay out its streets as {} or as {}, so it "
                               "isn't clear how the first Phase grows. Give it one technique.",
                               kind.mName, lanes, grids),
                   PhaseKey(0, "district_kind"));
}

// Whether the Main Buildings of the first Phase fit its District Kind (FirstPhaseMainBuildings).
Result<void> CheckFirstPhaseSize(const DistrictKind& kind, std::int64_t mainBuildings) {
    const std::string key = PhaseKey(0, "main_buildings");
    const MainBuildingsRange range = FirstPhaseMainBuildings(kind);
    if (FirstPhaseTechnique(kind).empty()) {
        if (mainBuildings < range.mFewest) {
            return Mistake(std::format("The first Phase asks for {} Main Buildings, but every "
                                       "Phase asks for at least {}.",
                                       mainBuildings, range.mFewest),
                           key);
        }
        return {};
    }
    if (mainBuildings >= range.mFewest && mainBuildings <= range.mMost) {
        return {};
    }
    if (HasMarketSquare(kind)) {
        return Mistake(std::format("The first Phase asks for {} Main Buildings, but the old "
                                   "town centre {} has {} to {}.",
                                   mainBuildings, kind.mName, range.mFewest, range.mMost),
                       key);
    }
    if (!CanBeWord(CasesOf(kind.mStreets, "centre"), kind, "crossing")) {
        return Mistake(std::format("The first Phase asks for {} Main Buildings, but the "
                                   "village {}, whose Centre is never a crossing, has {} to "
                                   "{}.",
                                   mainBuildings, kind.mName, range.mFewest, range.mMost),
                       key);
    }
    return Mistake(std::format("The first Phase asks for {} Main Buildings, but the village {} "
                               "has {} to {}.",
                               mainBuildings, kind.mName, range.mFewest, range.mMost),
                   key);
}

// The District Kind of `file` that the Phase at `phase` builds, picked by the shares of
// `belongs`. The kinds are taken in file order, and the roll belongs to the Phase (ADR 0001).
Result<std::size_t> PickDistrictKind(const SettlementSettings& settings, std::size_t phase,
                                     const RuleFile& file, Rank rank,
                                     std::int64_t settlementMainBuildings) {
    const std::optional<std::size_t> picked =
        PickBelongs(file,
                    EverywhereFacts(rank, settings.mRegion,
                                    static_cast<double>(settings.mPhases[phase].mMainBuildings),
                                    static_cast<double>(settlementMainBuildings)),
                    Hash(settings.mSeed, StreamId::DistrictKind, phase));
    if (picked.has_value()) {
        return *picked;
    }
    return Mistake(std::format("No District Kind of the Era {} belongs in a Settlement of the "
                               "Rank {}. Name one for Phase {}.",
                               file.mEra, RankWord(rank), phase + 1),
                   PhaseKey(phase, "district_kind"));
}

Result<void> CheckMainBuildings(const SettlementSettings& settings) {
    std::int64_t total = 0;
    for (const PhaseSettings& phase : settings.mPhases) {
        total = AddSaturated(total, phase.mMainBuildings);
    }
    if (total < kFewestMainBuildings || total > kMostMainBuildings) {
        return Mistake(std::format("All Phases together ask for {} Main Buildings, but a "
                                   "Settlement has {} to {}.",
                                   total, kFewestMainBuildings, kMostMainBuildings),
                       "phases");
    }
    for (std::size_t phase = 1; phase < settings.mPhases.size(); ++phase) {
        if (settings.mPhases[phase].mMainBuildings < kFewestMainBuildings) {
            return Mistake(std::format("Phase {} asks for {} Main Buildings, but a Phase after "
                                       "the first asks for at least {}.",
                                       phase + 1, settings.mPhases[phase].mMainBuildings,
                                       kFewestMainBuildings),
                           PhaseKey(phase, "main_buildings"));
        }
    }
    return {};
}

} // namespace

FactValues EverywhereFacts(Rank rank, Region region, double mainBuildings,
                           double settlementMainBuildings) {
    FactValues facts;
    facts.Set("rank", std::string(RankWord(rank)));
    facts.Set("region", std::string(RegionWord(region)));
    facts.Set("centre.distance", 0.0);
    facts.Set("phase.main_buildings", mainBuildings);
    facts.Set("settlement.main_buildings", settlementMainBuildings);
    return facts;
}

Rank RankOfMainBuildings(std::int64_t mainBuildings) noexcept {
    if (mainBuildings <= kMostMainBuildingsOfRankVillage) {
        return Rank::Village;
    }
    if (mainBuildings <= kMostMainBuildingsOfRankSmallTown) {
        return Rank::SmallTown;
    }
    if (mainBuildings <= kMostMainBuildingsOfRankMiddleSizedTown) {
        return Rank::MiddleSizedTown;
    }
    return Rank::BigCity;
}

Result<std::vector<ResolvedPhase>> ResolvePhases(const SettlementSettings& settings,
                                                 std::span<const RuleFile> ruleFiles) noexcept {
    if (Result<void> checked = CheckMainBuildings(settings); !checked) {
        return Unexpected(std::move(checked).error());
    }
    std::vector<ResolvedPhase> resolved;
    resolved.reserve(settings.mPhases.size());
    // Whether the first Phase's District Kind has a market square: then the Settlement began as
    // a town.
    bool beganAsTown = false;
    std::int64_t mainBuildingsSoFar = 0;
    for (std::size_t phase = 0; phase < settings.mPhases.size(); ++phase) {
        const PhaseSettings& asked = settings.mPhases[phase];
        mainBuildingsSoFar = AddSaturated(mainBuildingsSoFar, asked.mMainBuildings);

        const auto file = std::ranges::find(ruleFiles, asked.mEra, &RuleFile::mEra);
        if (file == ruleFiles.end()) {
            return Mistake(
                std::format("No Rule File builds the Era {} of Phase {}.", asked.mEra, phase + 1),
                PhaseKey(phase, "era"));
        }

        // The order: the Rank from the setting, the Borough rule or the Main Buildings first, then
        // the District Kind. A Settlement that began as a town raises a Rank that was not set: that
        // of the first Phase after its District Kind is picked, since the market square of that
        // kind is what makes it a town, and that of a later one before, so that its District Kinds
        // are those of the Rank it ends with. The Rank counts this Phase and those before it, never
        // later ones (ADR 0005).
        Rank rank = RankOfMainBuildings(mainBuildingsSoFar);
        const bool rankSet = asked.mRank.has_value();
        if (rankSet) {
            rank = *asked.mRank;
        } else if (settings.mBorough && !(phase == 0 && asked.mEra == kPreIndustrial)) {
            rank = Rank::BigCity;
        }
        const auto raiseRankOfATown = [&] {
            if (beganAsTown && !rankSet) {
                rank = std::max(rank, Rank::SmallTown);
            }
        };
        raiseRankOfATown();

        std::size_t kind = 0;
        if (asked.mDistrictKind.has_value()) {
            const DistrictKind* named = DistrictKindNamed(*file, *asked.mDistrictKind);
            if (named == nullptr) {
                return Mistake(std::format("The Rule File of the Era {} has no District Kind {}.",
                                           asked.mEra, *asked.mDistrictKind),
                               PhaseKey(phase, "district_kind"));
            }
            kind = DistrictKindIndex(*file, *named);
        } else {
            Result<std::size_t> picked =
                PickDistrictKind(settings, phase, *file, rank, mainBuildingsSoFar);
            if (!picked) {
                return Unexpected(std::move(picked).error());
            }
            kind = *picked;
        }

        const DistrictKind& districtKind = file->mDistrictKinds[kind];
        if (phase == 0) {
            if (Result<void> checked = CheckOneWayToGrow(districtKind); !checked) {
                return Unexpected(std::move(checked).error());
            }
            if (Result<void> checked = CheckFirstPhaseSize(districtKind, asked.mMainBuildings);
                !checked) {
                return Unexpected(std::move(checked).error());
            }
            beganAsTown = HasMarketSquare(districtKind);
            raiseRankOfATown();
        } else if (const std::string_view technique = FirstPhaseTechnique(districtKind);
                   !technique.empty()) {
            // Later Phases are checked, but making them is not part of this work (simplest
            // reading).
            return Mistake(std::format("The District Kind {} lays out its streets as {}, so only "
                                       "the first Phase can build it, not Phase {}.",
                                       districtKind.mName, technique, phase + 1),
                           PhaseKey(phase, "district_kind"));
        }

        std::vector<double> shares(file->mDistrictKinds.size(), 0.0);
        // A first Phase that grows as a later one takes the shares of a later one.
        const bool growsAsLater = phase == 0 && StartsAsLaterPhase(districtKind);
        const bool oneKind = asked.mDistrictKind.has_value() || (phase == 0 && !growsAsLater);
        if (oneKind) {
            shares[kind] = 1.0;
        } else {
            const std::vector<double> percent =
                BelongsShares(*file, EverywhereFacts(rank, settings.mRegion,
                                                     static_cast<double>(asked.mMainBuildings),
                                                     static_cast<double>(mainBuildingsSoFar)));
            for (std::size_t i = 0; i < shares.size() && i < percent.size(); ++i) {
                shares[i] = percent[i] / 100.0;
                if (growsAsLater && shares[i] > 0.0) {
                    if (Result<void> checked = CheckOneWayToGrow(file->mDistrictKinds[i]);
                        !checked) {
                        return Unexpected(std::move(checked).error());
                    }
                }
            }
        }
        resolved.push_back({.mEra = file->mEra,
                            .mRuleFile = static_cast<std::size_t>(file - ruleFiles.begin()),
                            .mDistrictKind = kind,
                            .mShares = std::move(shares),
                            .mRank = rank,
                            .mMainBuildings = asked.mMainBuildings,
                            .mSettlementMainBuildings = mainBuildingsSoFar,
                            .mRegion = settings.mRegion,
                            .mGrowsAsLater = growsAsLater});
    }
    return resolved;
}

} // namespace CityGrammar::Detail
