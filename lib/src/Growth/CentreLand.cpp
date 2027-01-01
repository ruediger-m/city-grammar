#include "Growth/CentreLand.hpp"

#include "Geometry/Clipper.hpp"
#include "Geometry/Grid.hpp"
#include "Geometry/Int128.hpp"
#include "Geometry/Polygon.hpp"
#include "Geometry/Rings.hpp"
#include "Growth/CentreForms.hpp"
#include "Growth/Directions.hpp"
#include "Growth/Growth.hpp"
#include "Layout/Layout.hpp"
#include "Layout/LayoutCheck.hpp"
#include "Layout/StreetLand.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <optional>
#include <span>
#include <vector>

namespace CityGrammar::Detail {

namespace {

// How much the corners of a churchyard lie nearer or further than its oval, at most.
constexpr double kChurchyardCornerLeast = 0.9;
constexpr double kChurchyardCornerSpread = 0.2;
// Which share of its first half axes surely lies inside the ring of a churchyard: a little less
// than the middle of an edge between two corners as near as they come, 0.9 times the cosine of 15
// degrees, which is 0.869.
constexpr double kChurchyardSurelyInside = 0.8;
// How far a churchyard beside the streets turns from east, at most, as a part of its left-hand
// direction.
constexpr double kChurchyardTurn = 0.125;
// How close the churchyard's area comes to the `area` of the `church`, and how often its size is
// worked out again to come so close.
constexpr double kChurchyardAreaShare = 0.002;
constexpr std::size_t kChurchyardFits = 8;

} // namespace

Int128 TwiceAreaSquareGu(const Rings& area) {
    return TwiceSignedArea(std::span<const Ring>(area));
}

std::optional<Rings> Largest(std::optional<std::vector<Rings>> pieces) {
    if (!pieces) {
        return std::nullopt;
    }
    Rings* largest = nullptr;
    for (Rings& piece : *pieces) {
        if (largest == nullptr || TwiceAreaSquareGu(*largest) < TwiceAreaSquareGu(piece)) {
            largest = &piece;
        }
    }
    if (largest == nullptr) {
        return Rings{};
    }
    Rings area = std::move(*largest);
    TidyArea(area);
    return area;
}

Ring Oval(const PointM& centre, const Direction& along,
          const std::function<double(std::size_t)>& halfLengthM,
          const std::function<double(std::size_t)>& halfWidthM) {
    const Direction across = LeftOf(along);
    Ring ring;
    for (std::size_t corner = 0; corner < kOvalCorners; ++corner) {
        const Direction round =
            DirectionRoundCircle(corner * kDirectionsRoundCircle / kOvalCorners);
        ring.push_back(ToGrid(Moved(Moved(centre, along, round.mEast * halfLengthM(corner)), across,
                                    round.mNorth * halfWidthM(corner))));
    }
    return ring;
}

Churchyard::Churchyard(std::uint64_t seed, std::size_t phase, double areaSquareM,
                       double longForWide)
    : mSeed(seed), mPhase(phase), mAreaSquareM(areaSquareM), mLongForWide(longForWide),
      // An oval of 12 corners round an ellipse has 3 times the product of its half axes as its
      // area.
      mHalfWidthM(std::sqrt(areaSquareM / (3.0 * longForWide))) {}

Ring Churchyard::RingAt(const PointM& centre, const Direction& along, double scale) const {
    const auto factorOf = [this](std::size_t corner) {
        return kChurchyardCornerLeast +
               (kChurchyardCornerSpread *
                RollOf(mSeed, mPhase, GrowthRoll::ChurchyardCorner, corner));
    };
    return Oval(
        centre, along,
        [&](std::size_t corner) { return mHalfWidthM * mLongForWide * scale * factorOf(corner); },
        [&](std::size_t corner) { return mHalfWidthM * scale * factorOf(corner); });
}

bool Churchyard::SurelyCrossedBy(std::span<const PointM> line, const PointM& centre,
                                 const Direction& along) const {
    const Direction across = LeftOf(along);
    // In the frame of the churchyard, its length shrunk to its width, its oval is a circle.
    const auto inFrame = [&](const PointM& point) {
        const double east = point.mEastM - centre.mEastM;
        const double north = point.mNorthM - centre.mNorthM;
        return PointM{.mEastM = ((east * along.mEast) + (north * along.mNorth)) / mLongForWide,
                      .mNorthM = (east * across.mEast) + (north * across.mNorth)};
    };
    const double radiusM = mHalfWidthM * kChurchyardSurelyInside;
    const PointM middle{};
    for (std::size_t i = 0; i + 1 < line.size(); ++i) {
        const PointM nearest = NearestOnSegment(middle, inFrame(line[i]), inFrame(line[i + 1]));
        if (DistanceBetweenM(middle, nearest) < radiusM) {
            return true;
        }
    }
    return false;
}

std::optional<Rings> Churchyard::Fit(const PointM& centre, const Direction& along,
                                     const std::function<std::optional<Rings>(const Ring&)>& cut,
                                     double* scale) const {
    double tried = 1.0;
    std::optional<Rings> fitted;
    for (std::size_t attempt = 0; attempt < kChurchyardFits; ++attempt) {
        if (scale != nullptr) {
            *scale = tried;
        }
        fitted = cut(RingAt(centre, along, tried));
        if (!fitted || fitted->empty()) {
            return fitted;
        }
        const double areaSquareM = TwiceAreaToSquareMetres(TwiceAreaSquareGu(*fitted));
        const double share = mAreaSquareM / areaSquareM;
        if (std::abs(share - 1.0) < kChurchyardAreaShare) {
            break;
        }
        tried *= std::sqrt(share);
    }
    return fitted;
}

std::optional<bool> BlocksFit(std::span<const Street> streets, const Rings& outline,
                              std::span<const Rings* const> amenities) {
    std::optional<Rings> taken = StreetLand(streets);
    if (!taken) {
        return std::nullopt;
    }
    for (const Rings* amenity : amenities) {
        if (!amenity->empty()) {
            taken = Boolean(BooleanOperation::Union, *taken, *amenity);
            if (!taken) {
                return std::nullopt;
            }
        }
    }
    const std::optional<std::vector<Rings>> blocks =
        BooleanAreas(BooleanOperation::Difference, outline, *taken);
    if (!blocks) {
        return std::nullopt;
    }
    return std::ranges::none_of(*blocks, [](const Rings& block) { return IsBlockTooLarge(block); });
}

std::optional<Rings> CloseOutline(const Rings& covered) {
    const std::int64_t closingGu = MetresToGu(kOutlineClosingM);
    const std::optional<Rings> grown = OffsetRings(covered, closingGu, OffsetJoin::Mitre);
    if (!grown) {
        return std::nullopt;
    }
    const std::optional<Rings> closed = OffsetRings(*grown, -closingGu, OffsetJoin::Mitre);
    if (!closed) {
        return std::nullopt;
    }
    return Largest(BooleanAreas(BooleanOperation::Union, *closed, {}));
}

std::optional<bool> KeepsClear(const Ring& ring, const Rings& streetLand) {
    const std::optional<Rings> common =
        Boolean(BooleanOperation::Intersection, std::span<const Ring>(&ring, 1), streetLand);
    if (!common) {
        return std::nullopt;
    }
    return common->empty();
}

std::optional<Rings> ChurchyardBeside(const CentreSketch& sketch, const Churchyard& churchyard,
                                      const Rings& streetLand, std::uint64_t seed,
                                      std::size_t phase) {
    const Direction along =
        Turn(Direction{},
             (RollOf(seed, phase, GrowthRoll::ChurchyardDirection) - 0.5) * 2.0 * kChurchyardTurn);
    const PointM from = ToMetres(sketch.mCentre);
    std::vector<std::vector<PointM>> centreLines;
    for (const SketchedStreet& street : sketch.mStreets) {
        centreLines.push_back(InMetres(street.mCentreLine));
    }
    for (std::size_t step = 0; step < kChurchyardSteps; ++step) {
        for (const Direction& direction : sketch.mChurchDirections) {
            const PointM centre =
                Moved(from, direction, static_cast<double>(step) * kChurchyardStepM);
            // Most places near the Centre lie right across a street. Seeing that here spares
            // Clipper2 about half of the time that Growth of a large village took (#307).
            if (std::ranges::any_of(centreLines, [&](const std::vector<PointM>& line) {
                    return churchyard.SurelyCrossedBy(line, centre, along);
                })) {
                continue;
            }
            const std::optional<bool> clear =
                KeepsClear(churchyard.RingAt(centre, along, 1.0), streetLand);
            if (!clear) {
                return std::nullopt;
            }
            if (!*clear) {
                continue;
            }
            const PointM placed =
                step == 0
                    ? centre
                    : Moved(from, direction, static_cast<double>(step - 1) * kChurchyardStepM);
            return churchyard.Fit(placed, along, [&](const Ring& ring) {
                return Largest(BooleanAreas(BooleanOperation::Difference,
                                            std::span<const Ring>(&ring, 1), streetLand));
            });
        }
    }
    return Rings{};
}

} // namespace CityGrammar::Detail
