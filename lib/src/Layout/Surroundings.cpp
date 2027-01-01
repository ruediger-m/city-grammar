#include "Layout/Surroundings.hpp"

#include "Basics/Stop.hpp"
#include "Geometry/Bounds.hpp"
#include "Geometry/Clipper.hpp"
#include "Geometry/Grid.hpp"
#include "Geometry/Int128.hpp"
#include "Geometry/Polygon.hpp"
#include "Layout/Layout.hpp"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <utility>
#include <vector>

namespace CityGrammar::Detail {

namespace {

// The strength of a place: kFullStrength less its distance over kFadeM, from the spec.
constexpr double kFullStrength = 1.12;
constexpr double kFadeM = 218.0;

// The distance a Layout without Districts gives every place: far enough that its strength is 0.
constexpr double kNoDistrictM = 1.0e9;

// The squared distance as a double, in square grid units: the whole quotient is exact, and the
// remainder adds less than 1.
double ToDouble(const SquaredDistance& distance) noexcept {
    const Division division = Divide(distance.mNumerator, distance.mDenominator);
    return ToDouble(division.mQuotient) +
           (ToDouble(division.mRemainder) / ToDouble(distance.mDenominator));
}

// The Districts of `layout`, joined.
std::optional<Rings> DistrictLand(const Layout& layout) {
    Rings land;
    for (const District& district : layout.mDistricts) {
        land.insert(land.end(), district.mOutline.begin(), district.mOutline.end());
    }
    if (land.empty()) {
        return Rings{};
    }
    return Boolean(BooleanOperation::Union, land, {});
}

// The land within distances of the Districts, grown step by step from them, so that the land
// within a distance is the same whichever distances were asked for before.
class Growing final {
public:
    explicit Growing(Rings districts) : mSteps{std::move(districts)} {}

    // The land within `distanceM`, or std::nullopt when Clipper2 fails.
    std::optional<Rings> Within(double distanceM) {
        const auto whole = static_cast<std::size_t>(std::floor(distanceM / kStreetBandM));
        while (mSteps.size() <= whole) {
            std::optional<Rings> next = Grow(mSteps.back(), kStreetBandM);
            if (!next.has_value()) {
                return std::nullopt;
            }
            mSteps.push_back(std::move(*next));
        }
        const double restM = distanceM - (static_cast<double>(whole) * kStreetBandM);
        const std::int64_t restGu = MetresToGu(restM);
        if (restGu <= 0) {
            return mSteps[whole];
        }
        return Grow(mSteps[whole], restM);
    }

private:
    static std::optional<Rings> Grow(const Rings& land, double byM) {
        if (land.empty()) {
            return Rings{};
        }
        return OffsetRings(land, MetresToGu(byM), OffsetJoin::Square);
    }

    // The land within 0, kStreetBandM, twice kStreetBandM and so on.
    std::vector<Rings> mSteps;
};

// Adds the points of `rings` to `points`.
void AddPoints(std::span<const Ring> rings, std::vector<GridPoint>& points) {
    for (const Ring& ring : rings) {
        points.insert(points.end(), ring.begin(), ring.end());
    }
}

} // namespace

double StrengthAt(double distanceM) noexcept {
    return std::clamp(kFullStrength - (distanceM / kFadeM), 0.0, 1.0);
}

double DistanceOfStrengthM(double strength) noexcept {
    return (kFullStrength - strength) * kFadeM;
}

double DistrictDistance::DistanceM(const GridPoint& point) const noexcept {
    std::optional<SquaredDistance> nearest;
    for (const District& district : mLayout.mDistricts) {
        for (const Ring& ring : district.mOutline) {
            for (std::size_t i = 0; i < ring.size(); ++i) {
                const SquaredDistance distance =
                    SquaredDistanceToSegment(point, ring[i], ring[(i + 1) % ring.size()]);
                if (!nearest.has_value() || distance < *nearest) {
                    nearest = distance;
                }
            }
        }
    }
    if (!nearest.has_value()) {
        return kNoDistrictM;
    }
    return GuToMetres(1) * std::sqrt(ToDouble(*nearest));
}

double DistrictDistance::StrengthOf(std::span<const Ring> area) const noexcept {
    const std::optional<GridPoint> centroid = Centroid(area);
    if (!centroid.has_value()) {
        return 0.0;
    }
    return StrengthAt(DistanceM(*centroid));
}

std::vector<double> StrengthsOfBlocks(const Layout& layout, const Surroundings& surroundings) {
    const DistrictDistance distance(layout);
    std::vector<double> strengths;
    strengths.reserve(surroundings.mBlocks.size());
    for (const SurroundingsBlock& block : surroundings.mBlocks) {
        strengths.push_back(distance.StrengthOf(block.mArea));
    }
    return strengths;
}

std::vector<double> StrengthsOfBuildings(const Layout& layout, const Surroundings& surroundings) {
    const DistrictDistance distance(layout);
    std::vector<double> strengths;
    strengths.reserve(surroundings.mBuildings.size());
    for (const SurroundingsBuilding& building : surroundings.mBuildings) {
        strengths.push_back(distance.StrengthOf(std::span(&building.mOutline, 1)));
    }
    return strengths;
}

std::optional<Bounds> DrawnBoundsOf(const Surroundings& surroundings,
                                    std::span<const double> blockStrengths,
                                    std::span<const double> buildingStrengths) {
    std::vector<GridPoint> points;
    for (std::size_t i = 0; i < surroundings.mBlocks.size(); ++i) {
        if (blockStrengths[i] > 0.0) {
            AddPoints(surroundings.mBlocks[i].mArea, points);
        }
    }
    for (std::size_t i = 0; i < surroundings.mBuildings.size(); ++i) {
        if (buildingStrengths[i] > 0.0) {
            AddPoints(std::span(&surroundings.mBuildings[i].mOutline, 1), points);
        }
    }
    if (points.empty()) {
        return std::nullopt;
    }
    return BoundsOf(points);
}

std::optional<Rings> SurroundingsStreetLand(const Layout& layout,
                                            const Surroundings& surroundings) {
    Rings widened;
    for (const SurroundingsStreet& street : surroundings.mStreets) {
        std::optional<Rings> land =
            WidenPaths(std::span(&street.mCentreLine, 1), street.mHalfWidthGu, OffsetJoin::Mitre,
                       PathCap::Butt);
        if (!land.has_value()) {
            return std::nullopt;
        }
        widened.insert(widened.end(), land->begin(), land->end());
    }
    if (widened.empty()) {
        return Rings{};
    }
    const std::optional<Rings> districts = DistrictLand(layout);
    if (!districts.has_value()) {
        return std::nullopt;
    }
    return Boolean(BooleanOperation::Difference, widened, *districts);
}

std::optional<Rings> WithinDistanceOfDistricts(const Layout& layout, double distanceM) {
    std::optional<Rings> districts = DistrictLand(layout);
    if (!districts.has_value()) {
        return std::nullopt;
    }
    return Growing(std::move(*districts)).Within(distanceM);
}

std::optional<std::vector<DistancePiece>> CutByDistance(const Layout& layout,
                                                        std::span<const Ring> land,
                                                        std::span<const double> cutsM,
                                                        const std::atomic<bool>* stop) {
    std::vector<DistancePiece> pieces;
    if (land.empty() || cutsM.empty() || IsStopped(stop)) {
        return pieces;
    }
    std::optional<Rings> districts = DistrictLand(layout);
    if (!districts.has_value()) {
        return std::nullopt;
    }
    Rings inside = *districts;
    Growing growing(std::move(*districts));
    double fromM = 0.0;
    for (const double toM : cutsM) {
        if (IsStopped(stop)) {
            return pieces;
        }
        std::optional<Rings> within = growing.Within(toM);
        if (!within.has_value()) {
            return std::nullopt;
        }
        std::optional<Rings> near = Boolean(BooleanOperation::Intersection, land, *within);
        if (!near.has_value()) {
            return std::nullopt;
        }
        std::optional<Rings> piece = Boolean(BooleanOperation::Difference, *near, inside);
        if (!piece.has_value()) {
            return std::nullopt;
        }
        if (!piece->empty()) {
            pieces.push_back({.mLand = std::move(*piece), .mFromM = fromM, .mToM = toM});
        }
        inside = std::move(*within);
        fromM = toM;
    }
    return pieces;
}

} // namespace CityGrammar::Detail
