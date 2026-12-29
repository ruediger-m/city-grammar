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
constexpr std::int64_t kMostVillageMainBuildings = 350;
constexpr std::int64_t kMostVillageWithoutCrossingMainBuildings = 45;
constexpr std::int64_t kFewestOldTownCentreMainBuildings = 80;
constexpr std::int64_t kMostOldTownCentreMainBuildings = 200;

// The most Main Buildings of each Rank but big city, which has no limit.
constexpr std::int64_t kMostVillage = 500;
constexpr std::int64_t kMostSmallTown = 2'000;
constexpr std::int64_t kMostMiddleSizedTown = 10'000;

constexpr std::string_view kPreIndustrial = "Pre-industrial";

Unexpected Mistake(std::string message, std::string keyPath) {
    return Unexpected(Error{.mCode = ErrorCode::OutOfRange,
                            .mMessage = std::move(message),
                            .mKeyPath = std::move(keyPath)});
}

std::string PhaseKey(std::size_t phase, std::string_view setting) {
    return std::format("phases[{}].{}", phase, setting);
}

std::string_view WordOfFact(std::string_view fact, std::size_t index) noexcept {
    const Fact* found = FindFact(fact);
    return found != nullptr && index < found->mWords.size() ? found->mWords[index]
                                                            : std::string_view();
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

// The cases of the key `key` of `technique`, or none.
const Cases<Value>* ValueOf(const std::optional<Technique>& technique, std::string_view key) {
    if (!technique.has_value()) {
        return nullptr;
    }
    const auto found = std::ranges::find(technique->mValues, key, &TechniqueValue::mKey);
    return found != technique->mValues.end() ? &found->mValue : nullptr;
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

// The technique of the streets of `kind` that keeps it to the first Phase, `grown_lanes` or
// `parallel_streets`, or empty.
std::string_view FirstPhaseTechnique(const DistrictKind& kind) {
    const Cases<Value>* technique = ValueOf(kind.mStreets, "technique");
    for (const std::string_view word : {"grown_lanes", "parallel_streets"}) {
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

// Whether the Main Buildings of the first Phase fit its District Kind, which keeps to the first
// Phase. The limits apply to the District Kind once it is picked (simplest reading). That a
// village's `form` can never be `crossing` means: `streets.centre` is a word other than
// `crossing`, or names a choice none of whose results is `crossing` (simplest reading).
Result<void> CheckFirstPhaseSize(const DistrictKind& kind, std::int64_t mainBuildings) {
    const std::string key = PhaseKey(0, "main_buildings");
    if (HasMarketSquare(kind)) {
        if (mainBuildings < kFewestOldTownCentreMainBuildings ||
            mainBuildings > kMostOldTownCentreMainBuildings) {
            return Mistake(std::format("The first Phase asks for {} Main Buildings, but the old "
                                       "town centre {} has {} to {}.",
                                       mainBuildings, kind.mName, kFewestOldTownCentreMainBuildings,
                                       kMostOldTownCentreMainBuildings),
                           key);
        }
        return {};
    }
    if (!CanBeWord(ValueOf(kind.mStreets, "centre"), kind, "crossing")) {
        if (mainBuildings < kFewestMainBuildings ||
            mainBuildings > kMostVillageWithoutCrossingMainBuildings) {
            return Mistake(std::format("The first Phase asks for {} Main Buildings, but the "
                                       "village {}, whose Centre is never a crossing, has {} to "
                                       "{}.",
                                       mainBuildings, kind.mName, kFewestMainBuildings,
                                       kMostVillageWithoutCrossingMainBuildings),
                           key);
        }
        return {};
    }
    if (mainBuildings < kFewestMainBuildings || mainBuildings > kMostVillageMainBuildings) {
        return Mistake(std::format("The first Phase asks for {} Main Buildings, but the village {} "
                                   "has {} to {}.",
                                   mainBuildings, kind.mName, kFewestMainBuildings,
                                   kMostVillageMainBuildings),
                       key);
    }
    return {};
}

// The facts for everywhere of the Phase at `phase`, for `belongs`. Its District has no place
// yet, so `centre.distance` is that of the Centre.
FactValues EverywhereFacts(const SettlementSettings& settings, std::size_t phase, Rank rank) {
    FactValues facts;
    facts.Set("rank", std::string(RankWord(rank)));
    facts.Set("region", std::string(RegionWord(settings.mRegion)));
    facts.Set("centre.distance", 0.0);
    facts.Set("phase.main_buildings", static_cast<double>(settings.mPhases[phase].mMainBuildings));
    return facts;
}

// The District Kind of `file` that the Phase at `phase` builds, picked by the shares of
// `belongs`. The kinds are taken in file order, and the roll belongs to the Phase (ADR 0001).
Result<std::size_t> PickDistrictKind(const SettlementSettings& settings, std::size_t phase,
                                     const RuleFile& file, Rank rank) {
    const std::vector<double> shares = BelongsShares(file, EverywhereFacts(settings, phase, rank));
    const double roll = ToUnitDouble(Hash(settings.mSeed, StreamId::DistrictKind, phase)) * 100.0;
    std::optional<std::size_t> last;
    double sum = 0.0;
    for (std::size_t kind = 0; kind < shares.size(); ++kind) {
        if (shares[kind] <= 0.0) {
            continue;
        }
        sum += shares[kind];
        if (roll < sum) {
            return kind;
        }
        last = kind;
    }
    // When rounding leaves the sum below the roll, the last kind with a share takes it.
    if (last.has_value()) {
        return *last;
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

Rank RankOfMainBuildings(std::int64_t mainBuildings) noexcept {
    if (mainBuildings <= kMostVillage) {
        return Rank::Village;
    }
    if (mainBuildings <= kMostSmallTown) {
        return Rank::SmallTown;
    }
    if (mainBuildings <= kMostMiddleSizedTown) {
        return Rank::MiddleSizedTown;
    }
    return Rank::BigCity;
}

std::string_view RankWord(Rank rank) noexcept {
    return WordOfFact("rank", static_cast<std::size_t>(rank));
}

std::string_view RegionWord(Region region) noexcept {
    return WordOfFact("region", static_cast<std::size_t>(region));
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

        // The order is the simplest reading: the Rank from the setting, the Borough rule or the
        // Main Buildings first, then the District Kind, then the market square raises a Rank that
        // was not set. The Rank counts this Phase and those before it, never later ones
        // (ADR 0005).
        Rank rank = RankOfMainBuildings(mainBuildingsSoFar);
        const bool rankSet = asked.mRank.has_value();
        if (rankSet) {
            rank = *asked.mRank;
        } else if (settings.mBorough && !(phase == 0 && asked.mEra == kPreIndustrial)) {
            rank = Rank::BigCity;
        }

        std::size_t kind = 0;
        if (asked.mDistrictKind.has_value()) {
            const auto named =
                std::ranges::find(file->mDistrictKinds, *asked.mDistrictKind, &DistrictKind::mName);
            if (named == file->mDistrictKinds.end()) {
                return Mistake(std::format("The Rule File of the Era {} has no District Kind {}.",
                                           asked.mEra, *asked.mDistrictKind),
                               PhaseKey(phase, "district_kind"));
            }
            kind = static_cast<std::size_t>(named - file->mDistrictKinds.begin());
        } else {
            Result<std::size_t> picked = PickDistrictKind(settings, phase, *file, rank);
            if (!picked) {
                return Unexpected(std::move(picked).error());
            }
            kind = *picked;
        }

        const DistrictKind& districtKind = file->mDistrictKinds[kind];
        const std::string_view technique = FirstPhaseTechnique(districtKind);
        if (!technique.empty()) {
            // Later Phases are checked, but making them is not part of this work (simplest
            // reading).
            if (phase > 0) {
                return Mistake(std::format("The District Kind {} lays out its streets as {}, so "
                                           "only the first Phase can build it, not Phase {}.",
                                           districtKind.mName, technique, phase + 1),
                               PhaseKey(phase, "district_kind"));
            }
            if (Result<void> checked = CheckFirstPhaseSize(districtKind, asked.mMainBuildings);
                !checked) {
                return Unexpected(std::move(checked).error());
            }
        }
        if (phase == 0) {
            beganAsTown = HasMarketSquare(districtKind);
        }

        if (beganAsTown && !rankSet) {
            rank = std::max(rank, Rank::SmallTown);
        }
        resolved.push_back({.mEra = file->mEra,
                            .mRuleFile = static_cast<std::size_t>(file - ruleFiles.begin()),
                            .mDistrictKind = kind,
                            .mRank = rank});
    }
    return resolved;
}

} // namespace CityGrammar::Detail
