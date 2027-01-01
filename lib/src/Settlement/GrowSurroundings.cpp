#include "Settlement/GrowSurroundings.hpp"

#include "Basics/Logging.hpp"
#include "Basics/Stop.hpp"
#include "Blocks/BlockCorners.hpp"
#include "Blocks/Blocks.hpp"
#include "Geometry/Clipper.hpp"
#include "Geometry/Grid.hpp"
#include "Geometry/Int128.hpp"
#include "Geometry/Rings.hpp"
#include "Growth/LaterPhase.hpp"
#include "Growth/Phases.hpp"
#include "Layout/Layout.hpp"
#include "Layout/LotsFacts.hpp"
#include "Layout/Surroundings.hpp"
#include "Lots/Lots.hpp"
#include "Placement/DistrictPlacement.hpp"
#include "Placement/LotAmenities.hpp"
#include "Placement/PhaseAmenities.hpp"
#include "Placement/PhaseEstimate.hpp"
#include "Placement/Placement.hpp"
#include "Rules/Facts.hpp"
#include "Rules/RuleFile.hpp"

#include <CityGrammar/Executor.hpp>
#include <CityGrammar/Log.hpp>
#include <CityGrammar/Result.hpp>
#include <CityGrammar/RuleFiles.hpp>
#include <CityGrammar/SettlementSettings.hpp>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <numbers>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace CityGrammar::Detail {

namespace {

// The name of the built-in Rule File of the Gründerzeit, without its ending.
constexpr std::string_view kGruenderzeitFile = "gruenderzeit";

// The District Kinds of the Surroundings, as the built-in Rule File of the Gründerzeit names them.
constexpr std::string_view kTenements = "tenements";
constexpr std::string_view kRows = "rows";

// The built-in Rule Files, read, and the index of that of the Gründerzeit among them.
struct BuiltInFiles {
    std::vector<RuleFile> mFiles;
    std::size_t mGruenderzeit = 0;
};

// The built-in Rule Files never fail to read: a test reads each of them.
Result<BuiltInFiles> ReadBuiltInFiles() {
    std::vector<std::string_view> texts;
    std::optional<std::size_t> gruenderzeit;
    for (const BuiltInRuleFile& file : BuiltInRuleFiles()) {
        if (file.mFileName == kGruenderzeitFile) {
            gruenderzeit = texts.size();
        }
        texts.push_back(file.mText);
    }
    CITY_GRAMMAR_ASSERT(gruenderzeit.has_value(), "The Gründerzeit ships as a Rule File");
    Result<std::vector<RuleFile>> files = ReadRuleFiles(texts);
    if (!files.has_value()) {
        return Unexpected(std::move(files).error());
    }
    return BuiltInFiles{.mFiles = std::move(files).value(), .mGruenderzeit = *gruenderzeit};
}

// The area of all Districts of `layout` together, in square metres; std::nullopt when Clipper2
// fails, which is our bug.
std::optional<double> DistrictsSquareM(const Layout& layout) {
    Rings outlines;
    for (const District& district : layout.mDistricts) {
        outlines.insert(outlines.end(), district.mOutline.begin(), district.mOutline.end());
    }
    const std::optional<Rings> joined = Boolean(BooleanOperation::Union, outlines, {});
    if (!joined.has_value()) {
        return std::nullopt;
    }
    Int128 twiceArea = 0;
    for (const Ring& ring : *joined) {
        twiceArea = twiceArea + TwiceSignedArea(ring);
    }
    return TwiceAreaToSquareMetres(twiceArea);
}

// The Phase of the Surroundings, after the Phases of `layout`, with `files` the built-in Rule Files
// read.
ResolvedPhase SurroundingsPhase(const Layout& layout, const BuiltInFiles& files,
                                const SettlementSettings& settings, std::int64_t mainBuildings) {
    const RuleFile& file = files.mFiles[files.mGruenderzeit];
    const DistrictKind* tenements = DistrictKindNamed(file, kTenements);
    const DistrictKind* rows = DistrictKindNamed(file, kRows);
    CITY_GRAMMAR_ASSERT(tenements != nullptr && rows != nullptr,
                        "The Gründerzeit that ships has tenements and rows");
    std::vector<double> shares(file.mDistrictKinds.size(), 0.0);
    shares[DistrictKindIndex(file, *tenements)] = kSurroundingsTenementsShare;
    shares[DistrictKindIndex(file, *rows)] = 1.0 - kSurroundingsTenementsShare;
    std::int64_t before = 0;
    for (const Phase& phase : layout.mPhases) {
        before += phase.mMainBuildingsAsked;
    }
    return {.mEra = file.mEra,
            .mRuleFile = files.mGruenderzeit,
            .mDistrictKind = DistrictKindIndex(file, *tenements),
            .mShares = std::move(shares),
            .mRank = Rank::BigCity,
            .mMainBuildings = mainBuildings,
            .mSettlementMainBuildings = before + mainBuildings,
            .mRegion = settings.mRegion,
            .mGrowsAsLater = false};
}

// Whether a Block that the Amenity `amenity` takes whole is open land rather than built on.
bool IsOpenLand(AmenityKind amenity) noexcept {
    switch (amenity) {
    case AmenityKind::Green:
    case AmenityKind::MarketSquare:
    case AmenityKind::Square:
    case AmenityKind::Park:
    case AmenityKind::Playground:
    case AmenityKind::RainBasin:
    case AmenityKind::Cemetery:
        return true;
    // These have a building on their land.
    case AmenityKind::Church:
    case AmenityKind::TownHall:
    case AmenityKind::School:
    case AmenityKind::Kindergarten:
    case AmenityKind::MarketHall:
    case AmenityKind::Court:
    case AmenityKind::Station:
        return false;
    }
    return false;
}

// Runs the steps of a later Phase, from Growth to Placement, for `phase`, the Phase after the last
// of `layout`, into `layout`, and returns the indices of the Districts it added.
Result<std::vector<std::uint32_t>> GrowPhase(Layout& layout, const ResolvedPhase& phase,
                                             std::span<const RuleFile> files,
                                             const SettlementSettings& settings, Executor* executor,
                                             LogSink* logSink, const std::atomic<bool>* stop) {
    const RuleFile& file = files[phase.mRuleFile];
    const std::uint64_t seed = settings.mSeed;
    const auto index = static_cast<std::uint32_t>(layout.mPhases.size());
    const std::size_t oldDistricts = layout.mDistricts.size();
    Result<LaterPhaseChoice> grown = GrowLaterPhase(
        layout, phase, files, settings, &EstimatePhaseMainBuildings, executor, logSink, stop);
    if (!grown.has_value()) {
        return Unexpected(std::move(grown).error());
    }
    if (IsStopped(stop)) {
        return Unexpected(StoppedError());
    }
    std::vector<std::uint32_t> districts;
    for (std::size_t d = oldDistricts; d < layout.mDistricts.size(); ++d) {
        districts.push_back(static_cast<std::uint32_t>(d));
    }
    for (const std::uint32_t district : districts) {
        AddBlocks(layout, district, logSink);
    }
    // The Amenities take their Blocks before any corner is cut, as in every later Phase.
    AddPhaseAmenities(layout, index, files, settings, logSink);
    for (const std::uint32_t district : districts) {
        CutBlockCorners(layout, district, seed, logSink);
    }
    if (IsStopped(stop)) {
        return Unexpected(StoppedError());
    }
    const PhaseFacts facts{.mRank = std::string(RankWord(phase.mRank)),
                           .mRegion = std::string(RegionWord(phase.mRegion)),
                           .mMainBuildings = static_cast<double>(phase.mMainBuildings),
                           .mSettlementMainBuildings =
                               static_cast<double>(phase.mSettlementMainBuildings)};
    for (const std::uint32_t district : districts) {
        Result<void> lots = AddLots(layout, district, file, seed, facts, executor, logSink, stop);
        if (!lots.has_value()) {
            return Unexpected(std::move(lots).error());
        }
    }
    AddLotAmenities(layout, index, files, settings, logSink);
    if (IsStopped(stop)) {
        return Unexpected(StoppedError());
    }
    const PlacementSettings placement{.mSeed = seed,
                                      .mPhase = index,
                                      .mPhaseFacts = facts,
                                      .mCentre = layout.mCentre,
                                      .mBlockSides = {}};
    for (const std::uint32_t district : districts) {
        Result<void> placed = PlaceDistrict(layout, district, files, placement, executor, stop);
        if (!placed.has_value()) {
            return Unexpected(std::move(placed).error());
        }
    }
    // Trees and what stands on open land are not drawn in the Surroundings, so they are left out.
    if (IsStopped(stop)) {
        return Unexpected(StoppedError());
    }
    return districts;
}

// The land of the river and the railway of `layout`, joined; empty without them.
Rings LinesLand(const Layout& layout) {
    Rings land;
    if (layout.mRiver.has_value()) {
        land.insert(land.end(), layout.mRiver->mLand.begin(), layout.mRiver->mLand.end());
    }
    if (layout.mRailway.has_value()) {
        land.insert(land.end(), layout.mRailway->mLand.begin(), layout.mRailway->mLand.end());
    }
    return land;
}

// What the Phase of `grown` whose Districts are `districts` added after the first `oldStreets`
// streets, `oldBlocks` Blocks and `oldFootprints` Footprints, without the land of the river and
// the railway of `grown`. std::nullopt when Clipper2 fails, which is our bug.
std::optional<Surroundings> WhatWasAdded(const Layout& grown,
                                         std::span<const std::uint32_t> districts,
                                         std::size_t oldStreets, std::size_t oldBlocks,
                                         std::size_t oldFootprints) {
    Surroundings surroundings;
    Rings outlines;
    for (const std::uint32_t district : districts) {
        const Rings& outline = grown.mDistricts[district].mOutline;
        outlines.insert(outlines.end(), outline.begin(), outline.end());
    }
    std::optional<Rings> land = Boolean(BooleanOperation::Union, outlines, {});
    if (!land.has_value()) {
        return std::nullopt;
    }
    MakeCanonical(*land);
    surroundings.mLand = std::move(*land);
    for (std::size_t s = oldStreets; s < grown.mStreets.size(); ++s) {
        const Street& street = grown.mStreets[s];
        surroundings.mStreets.push_back(
            {.mCentreLine = street.mCentreLine, .mHalfWidthGu = street.mHalfWidthGu});
    }
    const Rings lines = LinesLand(grown);
    for (std::size_t b = oldBlocks; b < grown.mBlocks.size(); ++b) {
        const Block& block = grown.mBlocks[b];
        if (block.mArea.empty()) {
            continue;
        }
        const bool open = block.mAmenity.has_value() && IsOpenLand(*block.mAmenity);
        if (lines.empty()) {
            surroundings.mBlocks.push_back({.mArea = block.mArea, .mOpenLand = open});
            continue;
        }
        std::optional<std::vector<Rings>> pieces =
            BooleanAreas(BooleanOperation::Difference, block.mArea, lines);
        if (!pieces.has_value()) {
            return std::nullopt;
        }
        for (Rings& piece : *pieces) {
            TidyArea(piece);
            if (!piece.empty()) {
                surroundings.mBlocks.push_back({.mArea = std::move(piece), .mOpenLand = open});
            }
        }
    }
    for (std::size_t f = oldFootprints; f < grown.mFootprints.size(); ++f) {
        const Footprint& footprint = grown.mFootprints[f];
        if (footprint.mPart != BuildingPart::MainBuilding || footprint.mOutline.empty()) {
            continue;
        }
        if (!lines.empty()) {
            const std::optional<Rings> within =
                Boolean(BooleanOperation::Intersection, std::span(&footprint.mOutline, 1), lines);
            if (!within.has_value()) {
                return std::nullopt;
            }
            if (!within->empty()) {
                continue;
            }
        }
        surroundings.mBuildings.push_back(
            {.mOutline = footprint.mOutline, .mStoreys = footprint.mStoreys});
    }
    return surroundings;
}

// The error for a failure of Clipper2, which is our bug: ErrorCode::OutOfRange, as the steps of
// Growth return when it fails.
Error ClipperFailed() {
    return Error{.mCode = ErrorCode::OutOfRange,
                 .mMessage = "Growing the Surroundings failed where Clipper2 joins or cuts land"};
}

} // namespace

std::int64_t SurroundingsMainBuildings(double districtsSquareM) noexcept {
    const double radiusM = std::sqrt(std::max(districtsSquareM, 0.0) / std::numbers::pi);
    const double outerM = radiusM + kSurroundingsDepthM;
    const double ringSquareM = std::numbers::pi * ((outerM * outerM) - (radiusM * radiusM));
    const double asked =
        std::floor((ringSquareM / 10'000.0 * kSurroundingsMainBuildingsPerHectare) + 0.5);
    return std::max(static_cast<std::int64_t>(asked), kFewestMainBuildings);
}

Result<Surroundings> GrowSurroundings(const Layout& borough, const SettlementSettings& settings,
                                      Executor* executor, LogSink* logSink,
                                      const std::atomic<bool>* stop) noexcept {
    const Stopwatch stopwatch(Wants(logSink, LogLevel::Info));
    if (IsStopped(stop)) {
        return Unexpected(StoppedError());
    }
    Result<BuiltInFiles> files = ReadBuiltInFiles();
    if (!files.has_value()) {
        return Unexpected(std::move(files).error());
    }
    const std::optional<double> districtsSquareM = DistrictsSquareM(borough);
    if (!districtsSquareM.has_value()) {
        Log(logSink, LogLevel::Error, LogSource::Settlement,
            "Clipper2 failed to join the Districts of the Borough.");
        return Unexpected(ClipperFailed());
    }
    const ResolvedPhase phase = SurroundingsPhase(borough, files.value(), settings,
                                                  SurroundingsMainBuildings(*districtsSquareM));
    // The Borough's own Layout never changes: the Phase grows into a copy.
    Layout grown = borough;
    Result<std::vector<std::uint32_t>> districts =
        GrowPhase(grown, phase, files.value().mFiles, settings, executor, logSink, stop);
    if (!districts.has_value()) {
        return Unexpected(std::move(districts).error());
    }
    std::optional<Surroundings> surroundings =
        WhatWasAdded(grown, districts.value(), borough.mStreets.size(), borough.mBlocks.size(),
                     borough.mFootprints.size());
    if (!surroundings.has_value()) {
        Log(logSink, LogLevel::Error, LogSource::Settlement,
            "Clipper2 failed to cut the Surroundings of the Borough.");
        return Unexpected(ClipperFailed());
    }
    if (IsStopped(stop)) {
        return Unexpected(StoppedError());
    }
    Log(logSink, LogLevel::Info, LogSource::Settlement,
        "Grew the Surroundings of the Borough: {} Blocks and {} buildings, of {} Main Buildings "
        "asked for, in {:.0f} ms.",
        surroundings->mBlocks.size(), surroundings->mBuildings.size(), phase.mMainBuildings,
        stopwatch.ElapsedMs());
    return std::move(*surroundings);
}

} // namespace CityGrammar::Detail
