#include "Placement/Amenities.hpp"

#include "Basics/Assert.hpp"
#include "Basics/Logging.hpp"
#include "Geometry/Clipper.hpp"
#include "Geometry/Grid.hpp"
#include "Geometry/Polygon.hpp"
#include "Growth/Phases.hpp"
#include "Layout/Layout.hpp"
#include "Layout/LotFrame.hpp"
#include "Layout/StreetLand.hpp"
#include "Placement/AmenityLots.hpp"
#include "Placement/AmenityValues.hpp"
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

// The start of LeftOutMessage, up to the words "found no room", which CheckAmenities looks for.
// Phases count from 1 for people, as the other messages about Phases do.
std::string LeftOutStart(const MissingAmenity& missing) {
    return std::format("The Amenity {} of Phase {} found no room", missing.mName,
                       missing.mPhase + 1);
}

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
        const DistrictKind* kind = DistrictKindNamed(file, district.mDistrictKind);
        if (kind == nullptr) {
            return std::nullopt;
        }
        return KindOf{.mFile = &file, .mKind = DistrictKindIndex(file, *kind)};
    }
    return std::nullopt;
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

// What the Districts of some Phases have of an Amenity.
struct AmenityCount {
    // Lots and Blocks with it, a Lot and its Block counting once, and so do the Blocks that one
    // Amenity takes together.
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
        const Block& block = layout.mBlocks[i];
        if (block.mAmenity == kind && !block.mPartOf.has_value() && !blockHasLot[i] &&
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

// All rings of the water of `layout`, outer rings and holes, as one area.
Rings AllWater(const Layout& layout) {
    Rings water;
    for (const Rings& area : layout.mWater) {
        water.insert(water.end(), area.begin(), area.end());
    }
    return water;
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
        std::optional<Rings> lot =
            LotAtEdge(area, frame, middleM - (size.mWidthM / 2.0), middleM + (size.mWidthM / 2.0),
                      size.mLengthM, leastSquareM);
        if (!lot.has_value() || !lot->empty()) {
            return lot;
        }
    }
    return Rings{};
}

// The line of `amenities` among `due` that gives District `district`'s Phase a town hall at
// `square`, if there is one.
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

// What the Centre of a first Phase that grows as a later one has of `kind`: the Block of the
// first Phase with an Amenity that holds the Centre, with its Lots, as CountOf counts them.
std::int64_t CentreCountOf(const Layout& layout, AmenityKind kind) {
    for (std::size_t i = 0; i < layout.mBlocks.size(); ++i) {
        const Block& block = layout.mBlocks[i];
        if (!block.mAmenity.has_value() || block.mArea.empty() ||
            PhaseOfBlock(layout, static_cast<std::uint32_t>(i)) != 0U ||
            Locate(block.mArea.front(), layout.mCentre) != RingSide::Inside) {
            continue;
        }
        const auto lots = std::ranges::count_if(
            layout.mLots, [&](const Lot& lot) { return lot.mBlock == i && lot.mAmenity == kind; });
        return lots > 0 ? lots : (block.mAmenity == kind ? 1 : 0);
    }
    return 0;
}

// Appends what the first Phase is due by the lines of `kind`, the District Kind of its first
// District `district`, as DueAmenities says.
void AppendFirstPhase(const Layout& layout, std::uint32_t district, const KindOf& kind,
                      const SettlementSettings& settings, std::vector<DueAmenity>& due) {
    AmenityValues values(layout, district, *kind.mFile, kind.mKind, settings);
    for (const AmenityDefinition& amenity : kind.mFile->mDistrictKinds[kind.mKind].mAmenities) {
        if (!values.Holds(amenity)) {
            continue;
        }
        std::int64_t total = 1;
        if (amenity.mOnePer.has_value()) {
            total = static_cast<std::int64_t>(
                std::floor(values.SettlementMainBuildings() / amenity.mOnePer->mValue));
        }
        if (amenity.mAtMost.has_value()) {
            total = std::min(total, amenity.mAtMost->mValue);
        }
        if (total > 0) {
            due.push_back({.mDefinition = &amenity,
                           .mLines = {{.mKind = kind.mKind, .mDefinition = &amenity}},
                           .mPhase = 0,
                           .mCount = total});
        }
    }
}

// The lines of the Phases after the first, as DueAmenities counts them.
class LaterPhases {
public:
    LaterPhases(const Layout& layout, std::span<const RuleFile> files,
                const SettlementSettings& settings)
        : mLayout(layout), mFiles(files), mSettings(settings) {
        for (std::uint32_t phase = 0; phase < layout.mPhases.size(); ++phase) {
            mPhases.push_back(KindsOf(phase));
        }
        // The first Phase counts for nothing when its streets keep it to the first Phase, as an
        // old town centre's do.
        if (!mPhases.empty() && !mPhases[0].empty()) {
            const PhaseKind& first = mPhases[0].front();
            mFirstLeftOut =
                !FirstPhaseTechnique(first.mKind.mFile->mDistrictKinds[first.mKind.mKind]).empty();
        }
    }

    // Appends what Phase `phase`, after the first or a first Phase that grows as a later one, is
    // due.
    void Append(std::uint32_t phase, std::vector<DueAmenity>& due) {
        const std::vector<PhaseKind>& kinds = mPhases[phase];
        if (kinds.empty()) {
            return;
        }
        std::vector<std::string_view> names;
        for (const PhaseKind& kind : kinds) {
            for (const AmenityDefinition& amenity :
                 kind.mKind.mFile->mDistrictKinds[kind.mKind.mKind].mAmenities) {
                if (std::ranges::find(names, amenity.mName) == names.end()) {
                    names.push_back(amenity.mName);
                }
            }
        }
        for (const std::string_view name : names) {
            const std::vector<AmenityLine> lines = LinesOf(phase, name);
            if (lines.empty()) {
                continue;
            }
            const AmenityDefinition& first = *lines.front().mDefinition;
            if (first.mKind == AmenityKind::TownHall && mSettings.mBorough) {
                continue;
            }
            // The park of `apartments` and `inner_city`, a strip that is taken before there are
            // streets, which nothing lays out yet, so nothing warns that it is missing.
            if (first.mWhere.mValue == AmenityWhere::OuterEdge && !first.mWidthM.empty()) {
                continue;
            }
            const std::uint32_t counted = mFirstLeftOut ? 1 : 0;
            // A first Phase that grows as a later one has what its Centre has already.
            const std::int64_t ofCentre = phase == 0 ? CentreCountOf(mLayout, first.mKind) : 0;
            const std::int64_t have =
                CountOf(mLayout, first.mKind, counted, phase).mPlaces + ofCentre;
            const std::int64_t haveAll = CountOf(mLayout, first.mKind, 0, phase).mPlaces + ofCentre;
            std::int64_t count = 1;
            const bool perMainBuildings = std::ranges::any_of(lines, [](const AmenityLine& line) {
                return line.mDefinition->mOnePer.has_value();
            });
            if (perMainBuildings) {
                double parts = 0.0;
                for (std::uint32_t earlier = counted; earlier <= phase; ++earlier) {
                    parts += PartOf(earlier, name);
                }
                count = static_cast<std::int64_t>(std::floor(parts + 0.5)) - have;
            }
            const auto limit = std::ranges::find_if(lines, [](const AmenityLine& line) {
                return line.mDefinition->mAtMost.has_value();
            });
            if (limit != lines.end()) {
                const std::optional<Located<std::int64_t>>& atMost = limit->mDefinition->mAtMost;
                if (atMost.has_value()) {
                    count = std::min(count, atMost->mValue - haveAll);
                }
            }
            if (count > 0) {
                due.push_back(
                    {.mDefinition = &first, .mLines = lines, .mPhase = phase, .mCount = count});
            }
        }
    }

private:
    // A District Kind that a Phase has Districts of, with its first District and its share.
    struct PhaseKind {
        KindOf mKind = {};
        std::uint32_t mDistrict = 0;
        double mShare = 0.0;
    };

    // The District Kinds of Phase `phase`, in the order in which its Districts name them, with
    // their shares scaled to them.
    [[nodiscard]] std::vector<PhaseKind> KindsOf(std::uint32_t phase) const {
        std::vector<PhaseKind> kinds;
        for (std::size_t i = 0; i < mLayout.mDistricts.size(); ++i) {
            const District& district = mLayout.mDistricts[i];
            if (district.mPhase != phase) {
                continue;
            }
            const std::optional<KindOf> kind = FindKind(mFiles, district);
            if (!kind.has_value()) {
                continue;
            }
            const bool known = std::ranges::any_of(kinds, [&](const PhaseKind& other) {
                return other.mKind.mFile == kind->mFile && other.mKind.mKind == kind->mKind;
            });
            if (!known) {
                kinds.push_back({.mKind = *kind, .mDistrict = static_cast<std::uint32_t>(i)});
            }
        }
        if (kinds.empty()) {
            return kinds;
        }
        const FactValues facts = PhaseFacts(mLayout, phase, mSettings.mRegion);
        double sum = 0.0;
        for (PhaseKind& kind : kinds) {
            const std::vector<double> shares = BelongsShares(*kind.mKind.mFile, facts);
            kind.mShare = kind.mKind.mKind < shares.size() ? shares[kind.mKind.mKind] : 0.0;
            sum += kind.mShare;
        }
        for (PhaseKind& kind : kinds) {
            kind.mShare = sum > 0.0 ? kind.mShare / sum : 1.0 / static_cast<double>(kinds.size());
        }
        return kinds;
    }

    // The line named `name` of each District Kind of Phase `phase` whose `when` holds.
    [[nodiscard]] std::vector<AmenityLine> LinesOf(std::uint32_t phase,
                                                   std::string_view name) const {
        std::vector<AmenityLine> lines;
        for (const PhaseKind& kind : mPhases[phase]) {
            const DistrictKind& districtKind = kind.mKind.mFile->mDistrictKinds[kind.mKind.mKind];
            const auto line =
                std::ranges::find(districtKind.mAmenities, name, &AmenityDefinition::mName);
            if (line == districtKind.mAmenities.end()) {
                continue;
            }
            AmenityValues values(mLayout, kind.mDistrict, *kind.mKind.mFile, kind.mKind.mKind,
                                 mSettings);
            if (values.Holds(*line)) {
                lines.push_back({.mKind = kind.mKind.mKind, .mDefinition = &*line});
            }
        }
        return lines;
    }

    // What Phase `phase` adds to the Amenities named `name` by the lines with `one_per`.
    [[nodiscard]] double PartOf(std::uint32_t phase, std::string_view name) const {
        double part = 0.0;
        const double asked = static_cast<double>(mLayout.mPhases[phase].mMainBuildingsAsked);
        for (const AmenityLine& line : LinesOf(phase, name)) {
            const std::optional<Located<double>>& onePer = line.mDefinition->mOnePer;
            const auto kind = std::ranges::find(mPhases[phase], line.mKind,
                                                [](const PhaseKind& k) { return k.mKind.mKind; });
            if (onePer.has_value() && kind != mPhases[phase].end()) {
                part += asked * kind->mShare / onePer->mValue;
            }
        }
        return part;
    }

    const Layout& mLayout;
    std::span<const RuleFile> mFiles;
    const SettlementSettings& mSettings;
    std::vector<std::vector<PhaseKind>> mPhases;
    bool mFirstLeftOut = false;
};

} // namespace

std::int64_t PlacesInPhase(const Layout& layout, AmenityKind kind, std::uint32_t phase) {
    return CountOf(layout, kind, phase, phase + 1).mPlaces;
}

bool FirstPhaseGrowsAsLater(const Layout& layout, std::span<const RuleFile> files) {
    const std::optional<std::uint32_t> district = FirstDistrictOf(layout, 0);
    if (!district.has_value()) {
        return false;
    }
    const std::optional<KindOf> kind = FindKind(files, layout.mDistricts[*district]);
    return kind.has_value() && StartsAsLaterPhase(kind->mFile->mDistrictKinds[kind->mKind]);
}

std::vector<DueAmenity> DueAmenities(const Layout& layout, std::span<const RuleFile> files,
                                     const SettlementSettings& settings) {
    std::vector<DueAmenity> due;
    if (layout.mPhases.empty()) {
        return due;
    }
    LaterPhases later(layout, files, settings);
    if (const std::optional<std::uint32_t> district = FirstDistrictOf(layout, 0);
        district.has_value()) {
        if (const std::optional<KindOf> kind = FindKind(files, layout.mDistricts[*district]);
            kind.has_value()) {
            if (FirstPhaseGrowsAsLater(layout, files)) {
                later.Append(0, due);
            } else {
                AppendFirstPhase(layout, *district, *kind, settings, due);
            }
        }
    }
    for (std::uint32_t phase = 1; phase < layout.mPhases.size(); ++phase) {
        later.Append(phase, due);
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
            AmenityValues values(layout, district, *kind->mFile, kind->mKind, settings);
            townHallSize = TownHallSize{
                .mWidthM =
                    values.Number(townHall->mWidthM, "town_hall.width").value_or(kTownHallSideM),
                .mLengthM =
                    values.Number(townHall->mLengthM, "town_hall.length").value_or(kTownHallSideM)};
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
    return LeftOutStart(missing) + (missing.mWithoutBuilding ? " for its building, so it has none."
                                                             : ", so it is left out.");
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
        const std::string start = LeftOutStart(missing);
        const bool said = std::ranges::any_of(records, [&start](const LogRecord& record) {
            return record.mLevel == LogLevel::Warning && record.mSource == LogSource::Settlement &&
                   record.mMessage.starts_with(start);
        });
        if (!said) {
            mistakes.push_back(std::format(
                "The Amenity {} of Phase {} is due but has no {}, and the log doesn't say why",
                missing.mName, missing.mPhase + 1,
                missing.mWithoutBuilding ? "building" : "place"));
        }
    }
    return mistakes;
}

} // namespace CityGrammar::Detail
