#include "Growth/PhasePark.hpp"

#include "Basics/Assert.hpp"
#include "Geometry/Clipper.hpp"
#include "Geometry/Grid.hpp"
#include "Geometry/Polygon.hpp"
#include "Growth/CutInTwo.hpp"
#include "Growth/FillLand.hpp"
#include "Growth/ParkAndAxis.hpp"
#include "Growth/StreetsValues.hpp"
#include "Layout/Layout.hpp"
#include "Layout/StreetLand.hpp"
#include "Rules/RuleFile.hpp"

#include <cmath>
#include <cstddef>
#include <iterator>
#include <optional>
#include <span>
#include <utility>
#include <vector>

namespace CityGrammar::Detail {

namespace {

// Of `candidates`, the index of the one whose land in common with the park, as `common` works it
// out, is largest, the first of those as large, or none when none has land in common with it.
// std::nullopt as the outer value when Clipper2 failed, which on the grid is our bug.
template <class Candidates, class Common>
std::optional<std::optional<std::size_t>> SharingMost(const Candidates& candidates, Common common) {
    std::optional<std::size_t> best;
    double bestSquareM = 0.0;
    for (std::size_t i = 0; i < std::size(candidates); ++i) {
        const std::optional<Rings> shared = common(candidates[i]);
        if (!shared.has_value()) {
            return std::nullopt;
        }
        const double squareM = SignedSquareMetres(*shared);
        if (squareM > bestSquareM) {
            best = i;
            bestSquareM = squareM;
        }
    }
    return best;
}

} // namespace

std::optional<double> ParkWidthOf(const DistrictKind& kind, ValueReader& reader) {
    for (const AmenityDefinition& line : kind.mAmenities) {
        if (line.mKind != AmenityKind::Park || line.mWhere.mValue != AmenityWhere::OuterEdge ||
            line.mWidthM.empty()) {
            continue;
        }
        if (line.mWhen.has_value() && reader.Holds(line.mWhen->mValue) != true) {
            return std::nullopt;
        }
        const std::optional<double> widthM = reader.Calculate(line.mWidthM, "park.width");
        if (!widthM.has_value() || !std::isfinite(*widthM) || !(*widthM > 0.0) ||
            !MetresFitGrid(*widthM)) {
            return std::nullopt;
        }
        return widthM;
    }
    return std::nullopt;
}

std::optional<PhasePark> ChoosePark(std::span<const ParkSideLand> sides,
                                    std::span<const ParkKind> kinds, bool firstPhase) {
    std::optional<double> widthM;
    for (const ParkKind& kind : kinds) {
        if (kind.mWidthM.has_value()) {
            widthM = kind.mWidthM;
            break;
        }
    }
    if (!widthM.has_value()) {
        return std::nullopt;
    }
    // The pieces that can have the park, and where each comes from.
    std::vector<DistrictPiece> pieces;
    struct Origin {
        std::size_t mSide = 0;
        std::size_t mPiece = 0;
        std::size_t mKind = 0;
    };
    std::vector<Origin> origins;
    for (std::size_t side = 0; side < sides.size(); ++side) {
        const SharedLand& land = *sides[side].mLand;
        for (std::size_t piece = 0; piece < land.PieceCount(); ++piece) {
            const std::size_t kind = sides[side].mKindOf[land.KindOf(piece)];
            CITY_GRAMMAR_ASSERT(kind < kinds.size(), "the kind of a piece is one of the Phase");
            if (kind >= kinds.size() || !kinds[kind].mWidthM.has_value()) {
                continue;
            }
            DistrictPiece district = land.DistrictPieceOf(piece);
            if (firstPhase) {
                // The square at the Centre is no older District.
                for (BeyondEdge& beyond : district.mBeyondEachEdge) {
                    if (beyond == BeyondEdge::OlderDistrict) {
                        beyond = BeyondEdge::Other;
                    }
                }
            }
            pieces.push_back(std::move(district));
            origins.push_back({.mSide = side, .mPiece = piece, .mKind = kind});
        }
    }
    const std::optional<ParkSide> parkSide = ParkSideOf(pieces, *widthM);
    if (!parkSide.has_value()) {
        return std::nullopt;
    }
    const Origin& from = origins[parkSide->mPiece];
    std::optional<Park> park = ParkAndAxis(pieces, *widthM, kinds[from.mKind].mValues);
    CITY_GRAMMAR_ASSERT(park.has_value() && park->mSide == *parkSide,
                        "ParkAndAxis lays out the park along the edge that ParkSideOf picks");
    if (!park.has_value()) {
        return std::nullopt;
    }
    return PhasePark{.mSide = from.mSide,
                     .mFill = {.mPiece = from.mPiece, .mStreets = std::move(park->mStreets)},
                     .mEdge = parkSide->mEdge,
                     .mArea = std::move(park->mArea)};
}

std::optional<std::optional<std::pair<std::size_t, Rings>>>
ParkBlockOf(const Rings& area, std::span<const Street> streets, std::span<const District> districts,
            std::span<const std::pair<std::size_t, Rings>> green) {
    using Found = std::optional<std::pair<std::size_t, Rings>>;
    if (area.empty()) {
        return Found{};
    }
    const std::optional<std::optional<std::size_t>> mostDistrict =
        SharingMost(districts, [&area](const District& of) {
            return Boolean(BooleanOperation::Intersection, area, of.mOutline);
        });
    if (!mostDistrict.has_value()) {
        return std::nullopt;
    }
    const std::optional<std::size_t>& district = *mostDistrict;
    if (!district.has_value()) {
        return Found{};
    }
    const std::optional<Rings> streetLand = StreetLand(streets);
    if (!streetLand.has_value()) {
        return std::nullopt;
    }
    Rings taken = *streetLand;
    for (const auto& [of, rings] : green) {
        if (of == *district) {
            taken.insert(taken.end(), rings.begin(), rings.end());
        }
    }
    std::optional<std::vector<Rings>> pieces =
        BooleanAreas(BooleanOperation::Difference, districts[*district].mOutline, taken);
    if (!pieces.has_value()) {
        return std::nullopt;
    }
    const std::optional<std::optional<std::size_t>> mostPiece =
        SharingMost(*pieces, [&area](const Rings& piece) {
            return Boolean(BooleanOperation::Intersection, piece, area);
        });
    if (!mostPiece.has_value()) {
        return std::nullopt;
    }
    const std::optional<std::size_t>& best = *mostPiece;
    if (!best.has_value()) {
        return Found{};
    }
    return Found{std::pair(*district, std::move((*pieces)[*best]))};
}

} // namespace CityGrammar::Detail
