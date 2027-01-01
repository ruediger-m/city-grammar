#include "Objects/Platforms.hpp"

#include "Basics/Assert.hpp"
#include "Facades/Facade.hpp"
#include "Facades/FaceMesh.hpp"
#include "Facades/Solids.hpp"
#include "Geometry/Grid.hpp"
#include "Layout/Passages.hpp"
#include "Objects/CutSheet.hpp"
#include "Objects/LineBeside.hpp"
#include "Objects/LinesObjects.hpp"
#include "Objects/SheetFaces.hpp"
#include "Rules/Colours.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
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

// How far along `line` the platforms begin and end, as PlatformStretch says.
std::pair<double, double> StretchAlong(const MeasuredLine& line, const GridPoint& first,
                                       const GridPoint& nearest) {
    CITY_GRAMMAR_ASSERT(line.mAlongM.back() > 0.0, "a railway's centre line has a length");
    const double middleM =
        AlongOfNearest(line, {.mEast = GuToMetres(nearest.mEast - first.mEast),
                              .mNorth = GuToMetres(nearest.mNorth - first.mNorth)});
    return {std::max(0.0, middleM - (kPlatformLongM / 2.0)),
            std::min(line.mAlongM.back(), middleM + (kPlatformLongM / 2.0))};
}

// How far the top of the embankment is widened `alongM` along the line, where the platforms reach
// from `fromM` to `toM`: 1 along them, 0 from kTopNarrowsM beyond their ends on.
double WideningAt(double alongM, double fromM, double toM) {
    if (alongM < fromM) {
        return std::max(0.0, 1.0 - ((fromM - alongM) / kTopNarrowsM));
    }
    if (alongM > toM) {
        return std::max(0.0, 1.0 - ((alongM - toM) / kTopNarrowsM));
    }
    return 1.0;
}

// The point `share` of the way from `from` to `to`, rounded to the grid: one of them at 0 and 1.
GridPoint Between(const GridPoint& from, const GridPoint& to, double share) {
    if (share == 0.0) {
        return from;
    }
    if (share == 1.0) {
        return to;
    }
    return {.mEast = from.mEast + MetresToGu(GuToMetres(to.mEast - from.mEast) * share),
            .mNorth = from.mNorth + MetresToGu(GuToMetres(to.mNorth - from.mNorth) * share)};
}

} // namespace

Path PlatformStretch(std::span<const GridPoint> centreLine, const GridPoint& nearest) {
    CITY_GRAMMAR_ASSERT(centreLine.size() >= 2, "a railway's centre line has two points");
    const GridPoint& first = centreLine.front();
    const MeasuredLine line = Measured(centreLine);
    const auto [fromM, toM] = StretchAlong(line, first, nearest);
    return PieceOf(line, first, fromM, toM);
}

std::vector<MeshFace> PlatformFaces(std::span<const GridPoint> centreLine, const GridPoint& nearest,
                                    double baseM, const GridPoint& zero, const PlatformLand& land) {
    const Path piece = PlatformStretch(centreLine, nearest);
    const std::size_t concrete = ColourIndex("concrete");
    const double topM = baseM + kPlatformHighM;
    StripBuilder strip(zero);
    const auto beside = [&piece, topM](double awayM) {
        return StripLine{.mPoints = LineBeside(piece, LineEnds::Open, awayM), .mUpM = topM};
    };
    strip.Add(beside(-kPlatformToM), beside(-kPlatformFromM), LineEnds::Open, concrete);
    strip.Add(beside(kPlatformFromM), beside(kPlatformToM), LineEnds::Open, concrete);
    Sheet sheet = strip.Take();
    CutAlong(sheet, land.mWithin, zero);
    CutAlong(sheet, land.mWithout, zero);

    std::vector<bool> kept;
    kept.reserve(sheet.mTriangles.size());
    for (const SheetTriangle& triangle : sheet.mTriangles) {
        kept.push_back((land.mWithin.empty() || LiesIn(sheet, triangle, land.mWithin, zero)) &&
                       !(!land.mWithout.empty() && LiesIn(sheet, triangle, land.mWithout, zero)));
    }
    std::vector<MeshFace> faces;
    for (std::size_t i = 0; i < sheet.mTriangles.size(); ++i) {
        if (kept[i]) {
            const std::array<std::uint32_t, 3>& corners = sheet.mTriangles[i].mCorners;
            AddSheetTriangle(faces, concrete, sheet.mPoints[corners[0]], sheet.mPoints[corners[1]],
                             sheet.mPoints[corners[2]]);
        }
    }
    for (const SheetSide& side : SidesOf(sheet, kept)) {
        AddSheetWall(faces, concrete, sheet.mPoints[side.mFrom], sheet.mPoints[side.mTo], baseM);
    }
    return faces;
}

FacadeMesh MakePlatforms(std::span<const GridPoint> centreLine, const GridPoint& nearest,
                         double baseM, const GridPoint& zero) {
    return MeshOf(PlatformFaces(centreLine, nearest, baseM, zero, {}));
}

EmbankmentTop EmbankmentTopOf(std::span<const GridPoint> centreLine, const GridPoint* nearest) {
    constexpr double kNarrowM = kEmbankmentTopWideM / 2.0;
    EmbankmentTop top;
    if (nearest == nullptr) {
        top.mLine.assign(centreLine.begin(), centreLine.end());
        top.mLeft = LineBeside(centreLine, LineEnds::Open, -kNarrowM);
        top.mRight = LineBeside(centreLine, LineEnds::Open, kNarrowM);
        return top;
    }
    CITY_GRAMMAR_ASSERT(centreLine.size() >= 2, "a railway's centre line has two points");
    const GridPoint& first = centreLine.front();
    const MeasuredLine line = Measured(centreLine);
    const auto [fromM, toM] = StretchAlong(line, first, *nearest);
    const double lengthM = line.mAlongM.back();
    const std::array<double, 4> marksM{std::max(0.0, fromM - kTopNarrowsM), fromM, toM,
                                       std::min(lengthM, toM + kTopNarrowsM)};
    const auto onGrid = [&first](const GroundPoint& point) {
        return GridPoint{.mEast = first.mEast + MetresToGu(point.mEast),
                         .mNorth = first.mNorth + MetresToGu(point.mNorth)};
    };
    // The line with the marks between its points, and the widening at each of its points.
    std::vector<double> widening;
    std::size_t mark = 0;
    for (std::size_t i = 0; i < centreLine.size(); ++i) {
        const double atM = line.mAlongM[i];
        for (; mark < marksM.size() && marksM.at(mark) < atM + kShortEdgeM; ++mark) {
            const double markM = marksM.at(mark);
            const bool nearPoint =
                markM > atM - kShortEdgeM || (i > 0 && markM < line.mAlongM[i - 1] + kShortEdgeM);
            const bool nearMark = mark > 0 && markM < marksM.at(mark - 1) + kShortEdgeM;
            if (!nearPoint && !nearMark) {
                top.mLine.push_back(onGrid(PointAt(line, markM)));
                widening.push_back(WideningAt(markM, fromM, toM));
            }
        }
        top.mLine.push_back(centreLine[i]);
        widening.push_back(WideningAt(atM, fromM, toM));
    }
    const Path narrowLeft = LineBeside(top.mLine, LineEnds::Open, -kNarrowM);
    const Path narrowRight = LineBeside(top.mLine, LineEnds::Open, kNarrowM);
    const Path wideLeft = LineBeside(top.mLine, LineEnds::Open, -kTopAtPlatformsWideM / 2.0);
    const Path wideRight = LineBeside(top.mLine, LineEnds::Open, kTopAtPlatformsWideM / 2.0);
    for (std::size_t i = 0; i < top.mLine.size(); ++i) {
        top.mLeft.push_back(Between(narrowLeft[i], wideLeft[i], widening[i]));
        top.mRight.push_back(Between(narrowRight[i], wideRight[i], widening[i]));
    }
    return top;
}

} // namespace CityGrammar::Detail
