#include "Objects/AreaPieces.hpp"

#include "Geometry/Clipper.hpp"
#include "Geometry/Grid.hpp"
#include "Geometry/Polygon.hpp"

#include <cmath>
#include <cstddef>
#include <optional>
#include <span>
#include <vector>

namespace CityGrammar::Detail {

namespace {

// Whether `piece`, an outer ring and its holes, is narrower on average than kLeastPieceWidthM.
bool IsSliver(std::span<const Ring> piece) noexcept {
    double edgeM = 0.0;
    for (const Ring& ring : piece) {
        for (std::size_t i = 0; i < ring.size(); ++i) {
            const GridPoint& from = ring[i];
            const GridPoint& to = ring[(i + 1) % ring.size()];
            const double eastM = GuToMetres(to.mEast - from.mEast);
            const double northM = GuToMetres(to.mNorth - from.mNorth);
            edgeM += std::sqrt((eastM * eastM) + (northM * northM));
        }
    }
    return 2.0 * TwiceAreaToSquareMetres(TwiceSignedArea(piece)) < kLeastPieceWidthM * edgeM;
}

} // namespace

std::optional<std::vector<Rings>> PiecesOf(BooleanOperation operation,
                                           std::span<const Ring> subjects,
                                           std::span<const Ring> clips) noexcept {
    std::optional<std::vector<Rings>> pieces = BooleanAreas(operation, subjects, clips);
    if (pieces.has_value()) {
        std::erase_if(*pieces, [](const Rings& piece) { return IsSliver(piece); });
    }
    return pieces;
}

Rings Flattened(std::span<const Rings> pieces) {
    Rings rings;
    for (const Rings& piece : pieces) {
        rings.insert(rings.end(), piece.begin(), piece.end());
    }
    return rings;
}

} // namespace CityGrammar::Detail
