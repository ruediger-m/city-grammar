#include "Placement/AmenityLots.hpp"

#include "Geometry/Clipper.hpp"
#include "Geometry/Polygon.hpp"
#include "Geometry/Rings.hpp"
#include "Growth/CentreLand.hpp"
#include "Placement/Amenities.hpp"

#include <span>
#include <utility>

namespace CityGrammar::Detail {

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

std::optional<Rings> LotAtEdge(const Rings& land, const LotFrame& frame, double leftM,
                               double rightM, double lengthM, double leastSquareM) {
    // Counter-clockwise, as `across` and `back` turn as east and north do.
    const Ring rectangle = {frame.ToGrid(leftM, -kTownHallBeyondEdgeM),
                            frame.ToGrid(rightM, -kTownHallBeyondEdgeM),
                            frame.ToGrid(rightM, lengthM), frame.ToGrid(leftM, lengthM)};
    std::optional<Rings> lot = Largest(
        BooleanAreas(BooleanOperation::Intersection, land, std::span<const Ring>(&rectangle, 1)));
    if (!lot.has_value()) {
        return std::nullopt;
    }
    if (!lot->empty() && TwiceAreaToSquareMetres(TwiceSignedArea(*lot)) < leastSquareM) {
        lot->clear();
    }
    return lot;
}

} // namespace CityGrammar::Detail
