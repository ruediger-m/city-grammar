#include "Placement/Amenities.hpp"

#include "Basics/Assert.hpp"
#include "Basics/Logging.hpp"
#include "Geometry/Clipper.hpp"
#include "Geometry/Grid.hpp"
#include "Geometry/Polygon.hpp"
#include "Geometry/Rings.hpp"
#include "Growth/CentreLand.hpp"
#include "Growth/Phases.hpp"
#include "Layout/Layout.hpp"
#include "Layout/StreetLand.hpp"
#include "Placement/LotFrame.hpp"
#include "Rules/Evaluation.hpp"
#include "Rules/Facts.hpp"
#include "Rules/RuleFile.hpp"

#include <CityGrammar/Log.hpp>
#include <CityGrammar/SettlementSettings.hpp>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <format>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace CityGrammar::Detail {

namespace {

// The words that LeftOutMessage puts after the Amenity and its Phase, which CheckAmenities looks
// for.
constexpr std::string_view kFoundNoRoom = "found no room";

// The District Kind of a District, found in the Rule File of its Era among `files`.
struct KindOf {
    const RuleFile* mFile = nullptr;
    std::size_t mKind = 0;
};

std::optional<KindOf> FindKind(std::span<const RuleFile> files, const District& district) {
    for (const RuleFile& file : files) {
        if (file.mEra != district.mEra) {
            continue;
        }
        const auto kind =
            std::ranges::find(file.mDistrictKinds, district.mDistrictKind, &DistrictKind::mName);
        if (kind == file.mDistrictKinds.end()) {
            return std::nullopt;
        }
        return KindOf{.mFile = &file,
                      .mKind = static_cast<std::size_t>(kind - file.mDistrictKinds.begin())};
    }
    return std::nullopt;
}

// The Rank whose word is `word`, or a village for a word that isn't one, which CheckLayout's data
// checks don't rule out.
Rank RankOf(std::string_view word) {
    const std::span<const std::string_view> words = RankWords();
    const auto found = std::ranges::find(words, word);
    return found == words.end() ? Rank::Village : static_cast<Rank>(found - words.begin());
}

// The index of the first District of Phase `phase`, if there is one.
std::optional<std::uint32_t> FirstDistrictOf(const Layout& layout, std::uint32_t phase) {
    for (std::size_t i = 0; i < layout.mDistricts.size(); ++i) {
        if (layout.mDistricts[i].mPhase == phase) {
            return static_cast<std::uint32_t>(i);
        }
    }
    return std::nullopt;
}

// The Phase of Block `block`'s District, or none when an index is out of range.
std::optional<std::uint32_t> PhaseOfBlock(const Layout& layout, std::uint32_t block) {
    if (block >= layout.mBlocks.size()) {
        return std::nullopt;
    }
    const std::uint32_t district = layout.mBlocks[block].mDistrict;
    if (district >= layout.mDistricts.size()) {
        return std::nullopt;
    }
    return layout.mDistricts[district].mPhase;
}

// What the Districts of Phase `phase` have of an Amenity.
struct AmenityCount {
    // Lots and Blocks with it, a Lot and its Block counting once.
    std::int64_t mPlaces = 0;
    // Lots with it that have a Main Building.
    std::int64_t mBuildings = 0;
};

// What the Districts of the Phases from `firstPhase` up to below `endPhase` have of `kind`.
AmenityCount CountOf(const Layout& layout, AmenityKind kind, std::uint32_t firstPhase,
                     std::uint32_t endPhase) {
    const auto inPhases = [&](std::uint32_t block) {
        const std::optional<std::uint32_t> phase = PhaseOfBlock(layout, block);
        return phase.has_value() && *phase >= firstPhase && *phase < endPhase;
    };
    std::vector<bool> withMainBuilding(layout.mLots.size(), false);
    for (const Footprint& footprint : layout.mFootprints) {
        if (footprint.mPart == BuildingPart::MainBuilding && footprint.mLot < layout.mLots.size()) {
            withMainBuilding[footprint.mLot] = true;
        }
    }
    AmenityCount count;
    std::vector<bool> blockHasLot(layout.mBlocks.size(), false);
    for (std::size_t i = 0; i < layout.mLots.size(); ++i) {
        const Lot& lot = layout.mLots[i];
        if (lot.mAmenity != kind || !inPhases(lot.mBlock)) {
            continue;
        }
        ++count.mPlaces;
        blockHasLot[lot.mBlock] = true;
        if (withMainBuilding[i]) {
            ++count.mBuildings;
        }
    }
    for (std::size_t i = 0; i < layout.mBlocks.size(); ++i) {
        if (layout.mBlocks[i].mAmenity == kind && !blockHasLot[i] &&
            inPhases(static_cast<std::uint32_t>(i))) {
            ++count.mPlaces;
        }
    }
    return count;
}

// Whether the Amenity needs a building of its own to count as made.
bool NeedsBuilding(AmenityKind kind) {
    return kind == AmenityKind::Church || kind == AmenityKind::TownHall;
}

// The facts and the Evaluator that the lines of `amenities` of a District are worked out with.
class AmenityValues {
public:
    AmenityValues(const Layout& layout, std::uint32_t district, const KindOf& kind,
                  const SettlementSettings& settings)
        : mEvaluator(*kind.mFile, kind.mKind, settings.mSeed),
          mPlace{.mPhase = layout.mDistricts[district].mPhase, .mDistrict = district} {
        const std::uint32_t phase = layout.mDistricts[district].mPhase;
        double settlementMainBuildings = 0.0;
        for (std::uint32_t i = 0; i <= phase && i < layout.mPhases.size(); ++i) {
            settlementMainBuildings += static_cast<double>(layout.mPhases[i].mMainBuildingsAsked);
        }
        const Phase& thePhase = layout.mPhases[phase];
        mFacts = EverywhereFacts(RankOf(thePhase.mRank), settings.mRegion,
                                 static_cast<double>(thePhase.mMainBuildingsAsked),
                                 settlementMainBuildings);
        mSettlementMainBuildings = settlementMainBuildings;
    }

    // Whether the line `amenity` holds: it has no `when`, or its `when` holds.
    bool Holds(const AmenityDefinition& amenity) {
        return !amenity.mWhen.has_value() ||
               mEvaluator.Holds(amenity.mWhen->mValue, mFacts, mPlace) == true;
    }

    // The first number above 0 that a case of `cases` that applies gives, or `otherwise`.
    double NumberOr(const Cases<Calculation>& cases, std::string_view key, double otherwise) {
        std::optional<std::size_t> at = mEvaluator.FirstCase(cases, key, mFacts, mPlace);
        while (at.has_value()) {
            const std::optional<double> number =
                mEvaluator.Calculate(cases[*at].mDo.mValue, mFacts, mPlace);
            if (number.has_value() && std::isfinite(*number) && *number > 0.0) {
                return *number;
            }
            at = mEvaluator.FirstCase(cases, key, mFacts, mPlace, *at + 1);
        }
        return otherwise;
    }

    [[nodiscard]] double SettlementMainBuildings() const noexcept {
        return mSettlementMainBuildings;
    }

private:
    Evaluator mEvaluator;
    Place mPlace;
    FactValues mFacts = {};
    double mSettlementMainBuildings = 0.0;
};

// All rings of the water of `layout`, outer rings and holes, as one area.
Rings AllWater(const Layout& layout) {
    Rings water;
    for (const Rings& area : layout.mWater) {
        water.insert(water.end(), area.begin(), area.end());
    }
    return water;
}

// Adds each of `pieces` as open land of `kind` on Block `block`, tidied.
void AddOpenLand(Layout& layout, std::uint32_t block, OpenLandKind kind,
                 std::vector<Rings> pieces) {
    for (Rings& piece : pieces) {
        TidyArea(piece);
        if (!piece.empty()) {
            layout.mOpenLand.push_back(
                {.mKind = kind, .mBlock = block, .mLot = std::nullopt, .mArea = std::move(piece)});
        }
    }
}

// The size of a town hall's Lot, in metres.
struct TownHallSize {
    double mWidthM = kTownHallSideM;
    double mLengthM = kTownHallSideM;
};

// The Lot of a town hall of `size` on the market square `area`, as AddAmenityLots says: empty when
// no edge takes one; std::nullopt when Clipper2 failed.
std::optional<Rings> TownHallLot(const Rings& area, std::span<const Ring> reach,
                                 const TownHallSize& size) {
    const Ring& outline = area.front();
    std::vector<std::size_t> edges;
    for (std::size_t i = 0; i < outline.size(); ++i) {
        const GridPoint& from = outline[i];
        const GridPoint& to = outline[(i + 1) % outline.size()];
        if (from != to && MiddleOnLand(reach, from, to)) {
            edges.push_back(i);
        }
    }
    // The longest first, the first of them when two are as long: a total order (ADR 0001).
    std::ranges::stable_sort(edges, [&outline](std::size_t a, std::size_t b) {
        return SquaredLength(outline[a], outline[(a + 1) % outline.size()]) >
               SquaredLength(outline[b], outline[(b + 1) % outline.size()]);
    });
    const double leastSquareM = kTownHallLeastShare * size.mWidthM * size.mLengthM;
    for (const std::size_t edge : edges) {
        const LotFrame frame = FrameOfEdge(outline, edge);
        const double middleM = frame.AcrossOf(outline[(edge + 1) % outline.size()]) / 2.0;
        const double leftM = middleM - (size.mWidthM / 2.0);
        const double rightM = middleM + (size.mWidthM / 2.0);
        // Counter-clockwise, as `across` and `back` turn as east and north do.
        const Ring rectangle = {
            frame.ToGrid(leftM, -kTownHallBeyondEdgeM), frame.ToGrid(rightM, -kTownHallBeyondEdgeM),
            frame.ToGrid(rightM, size.mLengthM), frame.ToGrid(leftM, size.mLengthM)};
        std::optional<Rings> lot = Largest(BooleanAreas(BooleanOperation::Intersection, area,
                                                        std::span<const Ring>(&rectangle, 1)));
        if (!lot.has_value()) {
            return std::nullopt;
        }
        if (!lot->empty() && TwiceAreaToSquareMetres(TwiceSignedArea(*lot)) >= leastSquareM) {
            return lot;
        }
    }
    return Rings{};
}

// The town hall line of the District Kind `kind` that District `district` is due at `square`, if
// there is one.
const AmenityDefinition* TownHallLine(const Layout& layout, std::span<const DueAmenity> due,
                                      std::uint32_t district) {
    for (const DueAmenity& amenity : due) {
        if (amenity.mPhase == layout.mDistricts[district].mPhase &&
            amenity.mDefinition->mKind == AmenityKind::TownHall &&
            amenity.mDefinition->mWhere.mValue == AmenityWhere::Square) {
            return amenity.mDefinition;
        }
    }
    return nullptr;
}

} // namespace

std::vector<DueAmenity> DueAmenities(const Layout& layout, std::span<const RuleFile> files,
                                     const SettlementSettings& settings) {
    std::vector<DueAmenity> due;
    for (std::uint32_t phase = 0; phase < layout.mPhases.size(); ++phase) {
        const std::optional<std::uint32_t> district = FirstDistrictOf(layout, phase);
        if (!district.has_value()) {
            continue;
        }
        const std::optional<KindOf> kind = FindKind(files, layout.mDistricts[*district]);
        if (!kind.has_value()) {
            continue;
        }
        AmenityValues values(layout, *district, *kind, settings);
        for (const AmenityDefinition& amenity :
             kind->mFile->mDistrictKinds[kind->mKind].mAmenities) {
            if (!values.Holds(amenity)) {
                continue;
            }
            const std::int64_t older = CountOf(layout, amenity.mKind, 0, phase).mPlaces;
            std::int64_t total = older + 1;
            if (amenity.mOnePer.has_value()) {
                total = static_cast<std::int64_t>(
                    std::floor(values.SettlementMainBuildings() / amenity.mOnePer->mValue));
            }
            if (amenity.mAtMost.has_value()) {
                total = std::min(total, amenity.mAtMost->mValue);
            }
            if (total > older) {
                due.push_back({.mDefinition = &amenity, .mPhase = phase, .mCount = total - older});
            }
        }
    }
    return due;
}

void AddAmenityLots(Layout& layout, std::uint32_t district, const RuleFile& file,
                    const SettlementSettings& settings, LogSink* logSink) {
    CITY_GRAMMAR_ASSERT(district < layout.mDistricts.size(), "the District exists");
    const std::vector<DueAmenity> due =
        DueAmenities(layout, std::span<const RuleFile>(&file, 1), settings);
    const AmenityDefinition* townHall = TownHallLine(layout, due, district);
    std::optional<TownHallSize> townHallSize;
    if (townHall != nullptr) {
        const std::optional<KindOf> kind =
            FindKind(std::span<const RuleFile>(&file, 1), layout.mDistricts[district]);
        CITY_GRAMMAR_ASSERT(kind.has_value(), "the Rule File has the District Kind");
        if (kind.has_value()) {
            AmenityValues values(layout, district, *kind, settings);
            townHallSize = TownHallSize{
                .mWidthM = values.NumberOr(townHall->mWidthM, "town_hall.width", kTownHallSideM),
                .mLengthM =
                    values.NumberOr(townHall->mLengthM, "town_hall.length", kTownHallSideM)};
        }
    }
    const Rings water = AllWater(layout);
    std::optional<Rings> reach;
    const std::size_t blocks = layout.mBlocks.size();
    for (std::size_t i = 0; i < blocks; ++i) {
        const auto block = static_cast<std::uint32_t>(i);
        const Block& theBlock = layout.mBlocks[i];
        if (theBlock.mDistrict != district || !theBlock.mAmenity.has_value() ||
            theBlock.mArea.empty()) {
            continue;
        }
        const Rings area = theBlock.mArea;
        switch (*theBlock.mAmenity) {
        case AmenityKind::Church:
            layout.mLots.push_back(
                {.mBlock = block, .mArea = area, .mAmenity = AmenityKind::Church});
            break;
        case AmenityKind::Green: {
            std::optional<std::vector<Rings>> pieces =
                water.empty() ? std::optional<std::vector<Rings>>(std::vector<Rings>{area})
                              : BooleanAreas(BooleanOperation::Difference, area, water);
            if (!pieces.has_value()) {
                Log(logSink, LogLevel::Error, LogSource::Settlement,
                    "The open land of the green on Block {} could not be worked out, so it has "
                    "none.",
                    block);
                break;
            }
            AddOpenLand(layout, block, OpenLandKind::Green, std::move(*pieces));
            break;
        }
        case AmenityKind::MarketSquare: {
            Rings lot;
            if (townHallSize.has_value()) {
                if (!reach.has_value()) {
                    reach = StreetReach(layout);
                }
                std::optional<Rings> found =
                    reach.has_value() ? TownHallLot(area, *reach, *townHallSize) : std::nullopt;
                if (!found.has_value()) {
                    Log(logSink, LogLevel::Error, LogSource::Settlement,
                        "The town hall on Block {} could not be worked out, so it has none.",
                        block);
                } else {
                    lot = std::move(*found);
                }
            }
            std::optional<std::vector<Rings>> square =
                lot.empty() ? std::optional<std::vector<Rings>>(std::vector<Rings>{area})
                            : BooleanAreas(BooleanOperation::Difference, area, lot);
            if (!square.has_value()) {
                Log(logSink, LogLevel::Error, LogSource::Settlement,
                    "The open land of the market square on Block {} could not be worked out, so "
                    "it has none.",
                    block);
                break;
            }
            if (!lot.empty()) {
                layout.mLots.push_back(
                    {.mBlock = block, .mArea = std::move(lot), .mAmenity = AmenityKind::TownHall});
            }
            AddOpenLand(layout, block, OpenLandKind::Square, std::move(*square));
            break;
        }
        default:
            break;
        }
    }
}

std::vector<MissingAmenity> MissingAmenities(const Layout& layout, std::span<const RuleFile> files,
                                             const SettlementSettings& settings) {
    std::vector<MissingAmenity> missing;
    for (const DueAmenity& due : DueAmenities(layout, files, settings)) {
        const AmenityKind kind = due.mDefinition->mKind;
        const AmenityCount count = CountOf(layout, kind, due.mPhase, due.mPhase + 1);
        const std::int64_t placed = std::min(count.mPlaces, due.mCount);
        for (std::int64_t i = placed; i < due.mCount; ++i) {
            missing.push_back({.mName = due.mDefinition->mName, .mPhase = due.mPhase});
        }
        if (NeedsBuilding(kind)) {
            for (std::int64_t i = std::min(count.mBuildings, placed); i < placed; ++i) {
                missing.push_back({.mName = due.mDefinition->mName,
                                   .mPhase = due.mPhase,
                                   .mWithoutBuilding = true});
            }
        }
    }
    return missing;
}

std::string LeftOutMessage(const MissingAmenity& missing) {
    return missing.mWithoutBuilding
               ? std::format("The Amenity {} of Phase {} {} for its building, so it has none.",
                             missing.mName, missing.mPhase, kFoundNoRoom)
               : std::format("The Amenity {} of Phase {} {}, so it is left out.", missing.mName,
                             missing.mPhase, kFoundNoRoom);
}

void WarnOfMissingAmenities(const Layout& layout, std::span<const RuleFile> files,
                            const SettlementSettings& settings, LogSink* logSink) {
    for (const MissingAmenity& missing : MissingAmenities(layout, files, settings)) {
        Log(logSink, LogLevel::Warning, LogSource::Settlement, "{}", LeftOutMessage(missing));
    }
}

std::vector<std::string> CheckAmenities(const Layout& layout, std::span<const RuleFile> files,
                                        const SettlementSettings& settings,
                                        std::span<const LogRecord> records) {
    std::vector<std::string> mistakes;
    for (const MissingAmenity& missing : MissingAmenities(layout, files, settings)) {
        const std::string start = std::format("The Amenity {} of Phase {} {}", missing.mName,
                                              missing.mPhase, kFoundNoRoom);
        const bool said = std::ranges::any_of(records, [&start](const LogRecord& record) {
            return record.mLevel == LogLevel::Warning && record.mSource == LogSource::Settlement &&
                   record.mMessage.starts_with(start);
        });
        if (!said) {
            mistakes.push_back(std::format(
                "The Amenity {} of Phase {} is due but has no {}, and the log doesn't say why",
                missing.mName, missing.mPhase, missing.mWithoutBuilding ? "building" : "place"));
        }
    }
    return mistakes;
}

} // namespace CityGrammar::Detail
