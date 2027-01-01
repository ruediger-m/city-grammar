#include "Objects/Platforms.hpp"

#include "Basics/Assert.hpp"
#include "Facades/Facade.hpp"
#include "Facades/Solids.hpp"
#include "Geometry/Grid.hpp"
#include "Layout/Passages.hpp"
#include "Objects/LineBeside.hpp"
#include "Objects/LinesObjects.hpp"
#include "Rules/Colours.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <optional>
#include <span>
#include <utility>
#include <vector>

namespace CityGrammar::Detail {

namespace {

// How far the outer edge of the outer rail of a track lies from the centre line, in metres, by the
// railway's own sizes: the inner edge of a platform keeps clear of it.
constexpr double kOuterRailM = (kTracksApartM / 2.0) + (kRailsApartM / 2.0) + (kRailWideM / 2.0);
static_assert(kPlatformFromM > kOuterRailM);

// The centre line in metres from its first point, which keeps the numbers small, and how far
// along it each point lies.
struct MeasuredLine {
    std::vector<GroundPoint> mPoints;
    std::vector<double> mAlongM;
};

MeasuredLine Measured(std::span<const GridPoint> line) {
    MeasuredLine measured;
    const GridPoint& first = line.front();
    double alongM = 0.0;
    for (std::size_t i = 0; i < line.size(); ++i) {
        const GroundPoint point{.mEast = GuToMetres(line[i].mEast - first.mEast),
                                .mNorth = GuToMetres(line[i].mNorth - first.mNorth)};
        if (i > 0) {
            const GroundPoint step = Minus(point, measured.mPoints.back());
            alongM += std::sqrt(Dot(step, step));
        }
        measured.mPoints.push_back(point);
        measured.mAlongM.push_back(alongM);
    }
    return measured;
}

// How far along `line` its point nearest to `point` lies, in metres: the first of equally near
// ones.
double AlongOfNearest(const MeasuredLine& line, const GroundPoint& point) {
    double bestM = 0.0;
    std::optional<double> bestSquared;
    for (std::size_t i = 0; i + 1 < line.mPoints.size(); ++i) {
        const GroundPoint& from = line.mPoints[i];
        const GroundPoint edge = Minus(line.mPoints[i + 1], from);
        const double squared = Dot(edge, edge);
        const double share =
            squared > 0.0 ? std::clamp(Dot(Minus(point, from), edge) / squared, 0.0, 1.0) : 0.0;
        const GroundPoint foot{.mEast = from.mEast + (edge.mEast * share),
                               .mNorth = from.mNorth + (edge.mNorth * share)};
        const GroundPoint away = Minus(point, foot);
        const double awaySquared = Dot(away, away);
        if (!bestSquared.has_value() || awaySquared < *bestSquared) {
            bestSquared = awaySquared;
            bestM = line.mAlongM[i] + ((line.mAlongM[i + 1] - line.mAlongM[i]) * share);
        }
    }
    return bestM;
}

// The point `alongM` along `line`, which reaches that far.
GroundPoint PointAt(const MeasuredLine& line, double alongM) {
    std::size_t i = 0;
    while (i + 2 < line.mPoints.size() && line.mAlongM[i + 1] < alongM) {
        ++i;
    }
    const double lengthM = line.mAlongM[i + 1] - line.mAlongM[i];
    const double share = lengthM > 0.0 ? (alongM - line.mAlongM[i]) / lengthM : 0.0;
    const GroundPoint edge = Minus(line.mPoints[i + 1], line.mPoints[i]);
    return {.mEast = line.mPoints[i].mEast + (edge.mEast * share),
            .mNorth = line.mPoints[i].mNorth + (edge.mNorth * share)};
}

// The piece of `line`, whose first point is `first`, from `fromM` to `toM` along it, on the grid:
// its ends, and the points of `line` between them that lie more than kShortEdgeM from both.
Path PieceOf(const MeasuredLine& line, const GridPoint& first, double fromM, double toM) {
    const auto onGrid = [&first](const GroundPoint& point) {
        return GridPoint{.mEast = first.mEast + MetresToGu(point.mEast),
                         .mNorth = first.mNorth + MetresToGu(point.mNorth)};
    };
    Path piece{onGrid(PointAt(line, fromM))};
    for (std::size_t i = 0; i < line.mPoints.size(); ++i) {
        if (line.mAlongM[i] > fromM + kShortEdgeM && line.mAlongM[i] < toM - kShortEdgeM) {
            piece.push_back(onGrid(line.mPoints[i]));
        }
    }
    piece.push_back(onGrid(PointAt(line, toM)));
    return piece;
}

// Adds the face of `colour` over `corners`, counter-clockwise as seen from outside, to `faces`,
// unless too little of it is left.
void AddFace(std::size_t colour, const std::vector<SpacePoint>& corners,
             std::vector<SolidFace>& faces) {
    if (std::optional<SolidFace> face = FlatFace(colour, corners)) {
        faces.push_back(std::move(*face));
    }
}

// Adds the platform between the lines `left` and `right`, the second to the right of the first as
// seen along them, from `bottomM` to `topM`, to `faces`: its top, its two sides and its two ends.
void AddPlatform(const Path& left, const Path& right, const GridPoint& zero, double bottomM,
                 double topM, std::size_t colour, std::vector<SolidFace>& faces) {
    const auto at = [&zero](const GridPoint& point, double upM) {
        return SpacePoint{.mEast = GuToMetres(point.mEast - zero.mEast),
                          .mNorth = GuToMetres(point.mNorth - zero.mNorth),
                          .mUp = upM};
    };
    const std::size_t last = left.size() - 1;
    for (std::size_t i = 0; i < last; ++i) {
        AddFace(
            colour,
            {at(left[i], topM), at(right[i], topM), at(right[i + 1], topM), at(left[i + 1], topM)},
            faces);
    }
    for (std::size_t i = 0; i < last; ++i) {
        AddFace(colour,
                {at(right[i], bottomM), at(right[i + 1], bottomM), at(right[i + 1], topM),
                 at(right[i], topM)},
                faces);
        AddFace(colour,
                {at(left[i + 1], bottomM), at(left[i], bottomM), at(left[i], topM),
                 at(left[i + 1], topM)},
                faces);
    }
    AddFace(colour,
            {at(left[0], bottomM), at(right[0], bottomM), at(right[0], topM), at(left[0], topM)},
            faces);
    AddFace(colour,
            {at(right[last], bottomM), at(left[last], bottomM), at(left[last], topM),
             at(right[last], topM)},
            faces);
}

} // namespace

Path PlatformStretch(std::span<const GridPoint> centreLine, const GridPoint& nearest) {
    CITY_GRAMMAR_ASSERT(centreLine.size() >= 2, "a railway's centre line has two points");
    const GridPoint& first = centreLine.front();
    const MeasuredLine line = Measured(centreLine);
    CITY_GRAMMAR_ASSERT(line.mAlongM.back() > 0.0, "a railway's centre line has a length");
    const double middleM =
        AlongOfNearest(line, {.mEast = GuToMetres(nearest.mEast - first.mEast),
                              .mNorth = GuToMetres(nearest.mNorth - first.mNorth)});
    const double fromM = std::max(0.0, middleM - (kPlatformLongM / 2.0));
    const double toM = std::min(line.mAlongM.back(), middleM + (kPlatformLongM / 2.0));
    return PieceOf(line, first, fromM, toM);
}

FacadeMesh MakePlatforms(std::span<const GridPoint> centreLine, const GridPoint& nearest,
                         double baseM, const GridPoint& zero) {
    const Path piece = PlatformStretch(centreLine, nearest);

    const std::size_t concrete = ColourIndex("concrete");
    const double topM = baseM + kPlatformHighM;
    std::vector<SolidFace> faces;
    AddPlatform(LineBeside(piece, LineEnds::Open, -kPlatformToM),
                LineBeside(piece, LineEnds::Open, -kPlatformFromM), zero, baseM, topM, concrete,
                faces);
    AddPlatform(LineBeside(piece, LineEnds::Open, kPlatformFromM),
                LineBeside(piece, LineEnds::Open, kPlatformToM), zero, baseM, topM, concrete,
                faces);
    return MeshOfFaces(faces);
}

} // namespace CityGrammar::Detail
