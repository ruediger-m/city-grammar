#pragma once

#include "Facades/Facade.hpp"
#include "Geometry/Bounds.hpp"
#include "Geometry/Clipper.hpp"
#include "Geometry/Grid.hpp"
#include "Geometry/Polygon.hpp"
#include "Layout/Layout.hpp"
#include "Layout/Passages.hpp"
#include "Layout/StreetLand.hpp"
#include "Objects/GroundObjects.hpp"
#include "Rules/Colours.hpp"
#include "unit/Objects/GroundChecks.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <format>
#include <initializer_list>
#include <iterator>
#include <map>
#include <numeric>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <tuple>
#include <utility>
#include <vector>

// The tests' own checks of the river and the railway in 3D, apart from the library's code. They
// read the triangles only: which of them are the water, a slope, a bridge, a pier or the
// embankment follows from their colours and heights, by the ticket (#305). Nothing here needs
// gtest.

namespace LinesChecks {

using CityGrammar::Detail::FacadeMesh;
using CityGrammar::Detail::GridPoint;
using CityGrammar::Detail::Layout;
using CityGrammar::Detail::Ring;
using CityGrammar::Detail::Rings;

/// A corner of a triangle in metres from the zero point: to the east, to the north and up.
struct Corner {
    double mEast = 0.0;
    double mNorth = 0.0;
    double mUp = 0.0;
};

/// A triangle with the name of its colour and the normal of its first corner.
struct Triangle {
    std::array<Corner, 3> mCorners;
    std::string_view mColour;
    Corner mNormal;
};

using Triangles = std::vector<Triangle>;

/// Twice the vector area of a triangle: it points the way the triangle looks.
inline Corner TwiceVectorArea(const Triangle& triangle) {
    const auto& [a, b, c] = triangle.mCorners;
    const Corner ab{
        .mEast = b.mEast - a.mEast, .mNorth = b.mNorth - a.mNorth, .mUp = b.mUp - a.mUp};
    const Corner ac{
        .mEast = c.mEast - a.mEast, .mNorth = c.mNorth - a.mNorth, .mUp = c.mUp - a.mUp};
    return {.mEast = (ab.mNorth * ac.mUp) - (ab.mUp * ac.mNorth),
            .mNorth = (ab.mUp * ac.mEast) - (ab.mEast * ac.mUp),
            .mUp = (ab.mEast * ac.mNorth) - (ab.mNorth * ac.mEast)};
}

inline double LengthOf(const Corner& vector) {
    return std::sqrt((vector.mEast * vector.mEast) + (vector.mNorth * vector.mNorth) +
                     (vector.mUp * vector.mUp));
}

/// The area of a triangle, in square metres.
inline double AreaOf(const Triangle& triangle) {
    return LengthOf(TwiceVectorArea(triangle)) / 2.0;
}

/// The area of `triangles` together, in square metres.
inline double AreaOf(const Triangles& triangles) {
    double squareM = 0.0;
    for (const Triangle& triangle : triangles) {
        squareM += AreaOf(triangle);
    }
    return squareM;
}

/// The area of `triangles` together as seen from above, in square metres.
inline double AreaFromAbove(const Triangles& triangles) {
    double squareM = 0.0;
    for (const Triangle& triangle : triangles) {
        squareM += std::abs(TwiceVectorArea(triangle).mUp) / 2.0;
    }
    return squareM;
}

inline Triangles TrianglesOf(const FacadeMesh& mesh) {
    Triangles triangles;
    for (const auto& part : mesh.mParts) {
        for (std::size_t t = part.mFirstTriangle; t < part.mFirstTriangle + part.mTriangleCount;
             ++t) {
            Triangle triangle{.mCorners = {},
                              .mColour = CityGrammar::Detail::Colours()[part.mColour].mName,
                              .mNormal = {}};
            for (std::size_t k = 0; k < 3; ++k) {
                const auto& point = mesh.mPoints[mesh.mTriangles[t].at(k)];
                triangle.mCorners.at(k) = {.mEast = static_cast<double>(point.mPosition[0]),
                                           .mNorth = -static_cast<double>(point.mPosition[2]),
                                           .mUp = static_cast<double>(point.mPosition[1])};
            }
            const auto& normal = mesh.mPoints[mesh.mTriangles[t][0]].mNormal;
            triangle.mNormal = {.mEast = static_cast<double>(normal[0]),
                                .mNorth = -static_cast<double>(normal[2]),
                                .mUp = static_cast<double>(normal[1])};
            triangles.push_back(triangle);
        }
    }
    return triangles;
}

/// Two heights this near each other are the same, in metres.
inline constexpr double kSameHeightM = 1e-4;

inline bool SameHeight(double a, double b) {
    return std::abs(a - b) < kSameHeightM;
}

/// Whether every corner of `triangle` lies at one of `heights`.
inline bool LiesAt(const Triangle& triangle, std::span<const double> heights) {
    return std::ranges::all_of(triangle.mCorners, [&](const Corner& corner) {
        return std::ranges::any_of(heights,
                                   [&](double upM) { return SameHeight(corner.mUp, upM); });
    });
}

/// The triangles of `colour` whose corners all lie at one of `heights`.
inline Triangles At(const Triangles& triangles, std::string_view colour,
                    std::initializer_list<double> heights) {
    Triangles found;
    for (const Triangle& triangle : triangles) {
        if (triangle.mColour == colour &&
            LiesAt(triangle, std::span(heights.begin(), heights.size()))) {
            found.push_back(triangle);
        }
    }
    return found;
}

/// The triangles of `colour`.
inline Triangles Of(const Triangles& triangles, std::string_view colour) {
    Triangles found;
    std::ranges::copy_if(triangles, std::back_inserter(found),
                         [&](const Triangle& triangle) { return triangle.mColour == colour; });
    return found;
}

/// The area of `triangles` on the ground, each corner on the grid point nearest it.
inline Rings RingsOf(const Triangles& triangles) {
    Rings rings;
    for (const Triangle& triangle : triangles) {
        Ring ring;
        for (const Corner& corner : triangle.mCorners) {
            ring.push_back({.mEast = CityGrammar::Detail::MetresToGu(corner.mEast),
                            .mNorth = CityGrammar::Detail::MetresToGu(corner.mNorth)});
        }
        if (CityGrammar::Detail::TwiceSignedArea(std::span<const Ring>(&ring, 1)) <
            CityGrammar::Detail::Int128{0}) {
            std::ranges::reverse(ring);
        }
        rings.push_back(std::move(ring));
    }
    return rings;
}

inline double SquareMetresOf(const Rings& rings) {
    return CityGrammar::Detail::TwiceAreaToSquareMetres(
        CityGrammar::Detail::TwiceSignedArea(rings));
}

inline Rings Combined(CityGrammar::Detail::BooleanOperation operation, const Rings& a,
                      const Rings& b) {
    return CityGrammar::Detail::Boolean(operation, a, b).value_or(Rings{});
}

// ---------- Bodies ----------

using Key = std::array<std::int64_t, 3>;

/// A corner to a tenth of a millimetre, so that the same corner of two triangles is one key.
inline Key KeyOf(const Corner& corner) {
    return {std::llround(corner.mEast * 1e4), std::llround(corner.mNorth * 1e4),
            std::llround(corner.mUp * 1e4)};
}

/// A body: triangles that hang together at their corners, its volume above its lowest height, and
/// the rectangle and the heights it fills.
struct Body {
    Triangles mTriangles;
    double mVolumeCubicM = 0.0;
    Corner mLowest{.mEast = 1e9, .mNorth = 1e9, .mUp = 1e9};
    Corner mHighest{.mEast = -1e9, .mNorth = -1e9, .mUp = -1e9};
};

inline std::vector<Body> BodiesOf(const Triangles& triangles) {
    std::vector<std::size_t> parent(triangles.size());
    std::iota(parent.begin(), parent.end(), std::size_t{0});
    const auto root = [&](std::size_t at) {
        while (parent[at] != at) {
            parent[at] = parent[parent[at]];
            at = parent[at];
        }
        return at;
    };
    std::map<Key, std::size_t> firstWith;
    for (std::size_t t = 0; t < triangles.size(); ++t) {
        for (const Corner& corner : triangles[t].mCorners) {
            const auto [found, added] = firstWith.emplace(KeyOf(corner), t);
            if (!added) {
                parent[root(t)] = root(found->second);
            }
        }
    }
    std::map<std::size_t, Body> bodies;
    for (std::size_t t = 0; t < triangles.size(); ++t) {
        Body& body = bodies[root(t)];
        body.mTriangles.push_back(triangles[t]);
        for (const Corner& corner : triangles[t].mCorners) {
            body.mLowest = {.mEast = std::min(body.mLowest.mEast, corner.mEast),
                            .mNorth = std::min(body.mLowest.mNorth, corner.mNorth),
                            .mUp = std::min(body.mLowest.mUp, corner.mUp)};
            body.mHighest = {.mEast = std::max(body.mHighest.mEast, corner.mEast),
                             .mNorth = std::max(body.mHighest.mNorth, corner.mNorth),
                             .mUp = std::max(body.mHighest.mUp, corner.mUp)};
        }
    }
    std::vector<Body> result;
    for (auto& [first, body] : bodies) {
        for (const Triangle& triangle : body.mTriangles) {
            const auto& [a, b, c] = triangle.mCorners;
            body.mVolumeCubicM += (((a.mUp + b.mUp + c.mUp) / 3.0) - body.mLowest.mUp) *
                                  TwiceVectorArea(triangle).mUp / 2.0;
        }
        result.push_back(std::move(body));
    }
    return result;
}

/// What is wrong with `triangles` as bodies closed from outside, or nothing: each side of a
/// triangle is a side of others as often the other way round, but those with both ends at
/// `openAtM`, and each body has a volume above 0, so it looks outwards.
inline std::string BodyFault(const Triangles& triangles,
                             std::optional<double> openAtM = std::nullopt) {
    std::map<std::pair<Key, Key>, int> sides;
    for (const Triangle& triangle : triangles) {
        for (std::size_t k = 0; k < 3; ++k) {
            const Corner& from = triangle.mCorners.at(k);
            const Corner& to = triangle.mCorners.at((k + 1) % 3);
            if (openAtM.has_value() && SameHeight(from.mUp, *openAtM) &&
                SameHeight(to.mUp, *openAtM)) {
                continue;
            }
            ++sides[{KeyOf(from), KeyOf(to)}];
            --sides[{KeyOf(to), KeyOf(from)}];
        }
    }
    for (const auto& [side, count] : sides) {
        if (count != 0) {
            const auto text = [](const Key& key) {
                return std::format("({}, {}, {})", static_cast<double>(key[0]) / 1e4,
                                   static_cast<double>(key[1]) / 1e4,
                                   static_cast<double>(key[2]) / 1e4);
            };
            return std::format("the side from {} to {} is open", text(side.first),
                               text(side.second));
        }
    }
    for (const Body& body : BodiesOf(triangles)) {
        if (!(body.mVolumeCubicM > 0.0)) {
            return std::format("the body at {}, {} looks inwards", body.mLowest.mEast,
                               body.mLowest.mNorth);
        }
    }
    return "";
}

// ---------- The parts of the river and the railway ----------

/// The parts of the river, sorted by colours and heights.
struct RiverParts {
    /// At -3 m, in `water`.
    Triangles mWater;
    /// In `park`.
    Triangles mSlopes;
    /// Bridges: tops in `street` at 0, and `concrete` between -1 m and 0.
    Triangles mBridges;
    /// `concrete` between -3 m and -1 m.
    Triangles mPiers;
    /// The other `concrete`: quay walls and the ends of slopes.
    Triangles mWalls;
    /// What is none of these.
    Triangles mOthers;
};

inline RiverParts RiverPartsOf(const Triangles& triangles) {
    RiverParts parts;
    constexpr std::array<double, 1> kWater = {-3.0};
    constexpr std::array<double, 1> kTop = {0.0};
    constexpr std::array<double, 2> kBridge = {-1.0, 0.0};
    constexpr std::array<double, 2> kPier = {-3.0, -1.0};
    constexpr std::array<double, 1> kPierTop = {-1.0};
    // The top of a pier lies at the underside of its bridge, which looks down.
    const auto isPierTop = [&kPierTop](const Triangle& triangle) {
        return LiesAt(triangle, kPierTop) && triangle.mNormal.mUp > 0.0;
    };
    for (const Triangle& triangle : triangles) {
        if (triangle.mColour == "water" && LiesAt(triangle, kWater)) {
            parts.mWater.push_back(triangle);
        } else if (triangle.mColour == "park") {
            parts.mSlopes.push_back(triangle);
        } else if ((triangle.mColour == "street" && LiesAt(triangle, kTop)) ||
                   (triangle.mColour == "concrete" && LiesAt(triangle, kBridge) &&
                    !isPierTop(triangle))) {
            parts.mBridges.push_back(triangle);
        } else if (triangle.mColour == "concrete" && LiesAt(triangle, kPier)) {
            parts.mPiers.push_back(triangle);
        } else if (triangle.mColour == "concrete") {
            parts.mWalls.push_back(triangle);
        } else {
            parts.mOthers.push_back(triangle);
        }
    }
    return parts;
}

/// The parts of the railway, sorted by colours and heights.
struct RailwayParts {
    /// On the ground, in `gravel` at 0.
    Triangles mBed;
    /// The slopes, the top and the walls of the embankment.
    Triangles mEmbankment;
    /// Bridges 1 m thick: at 5.5 m, or at 0 on the ground.
    Triangles mBridges;
    /// From the water to the underside of a bridge.
    Triangles mPiers;
    /// In `dark_frame`.
    Triangles mRails;
    /// The platforms of a station: `concrete` between the bed or the top and 0.8 m above it, with
    /// a corner at the top of the platforms.
    Triangles mPlatforms;
    Triangles mOthers;
};

inline RailwayParts RailwayPartsOf(const Triangles& triangles, bool embankment) {
    RailwayParts parts;
    const double topM = embankment ? 5.5 : 0.0;
    const std::array<double, 2> bridge = {topM - 1.0, topM};
    const std::array<double, 2> pier = {-3.0, topM - 1.0};
    const std::array<double, 1> top = {topM};
    // The undersides of the bridges, turned over: the tops over them belong to the bridges, and
    // others at the same height to the embankment.
    std::map<std::array<Key, 3>, int> undersides;
    const auto keysOf = [](const Triangle& triangle, double upM) {
        std::array<Key, 3> keys{};
        for (std::size_t k = 0; k < 3; ++k) {
            Corner corner = triangle.mCorners.at(k);
            corner.mUp = upM;
            keys.at(k) = KeyOf(corner);
        }
        std::ranges::sort(keys);
        return keys;
    };
    const std::array<double, 1> bottom = {topM - 1.0};
    const std::array<double, 2> platform = {topM, topM + 0.8};
    const auto isPlatform = [&](const Triangle& triangle) {
        return triangle.mColour == "concrete" && LiesAt(triangle, platform) &&
               std::ranges::any_of(triangle.mCorners, [topM](const Corner& corner) {
                   return SameHeight(corner.mUp, topM + 0.8);
               });
    };
    for (const Triangle& triangle : triangles) {
        if (triangle.mColour == "concrete" && LiesAt(triangle, bottom) &&
            triangle.mNormal.mUp < 0) {
            ++undersides[keysOf(triangle, topM)];
        }
    }
    for (const Triangle& triangle : triangles) {
        const bool concrete = triangle.mColour == "concrete";
        const bool overUnderside =
            LiesAt(triangle, top) && undersides.contains(keysOf(triangle, topM));
        // The top of a pier lies at the underside of its bridge too, and looks up.
        const bool isUnderside = LiesAt(triangle, bottom) && triangle.mNormal.mUp < 0;
        if (triangle.mColour == "dark_frame") {
            parts.mRails.push_back(triangle);
        } else if (isPlatform(triangle)) {
            parts.mPlatforms.push_back(triangle);
        } else if (concrete && LiesAt(triangle, pier) && !isUnderside) {
            parts.mPiers.push_back(triangle);
        } else if ((overUnderside && (concrete || triangle.mColour == "gravel")) ||
                   (concrete && LiesAt(triangle, bridge))) {
            parts.mBridges.push_back(triangle);
        } else if (!embankment && triangle.mColour == "gravel" && LiesAt(triangle, top)) {
            parts.mBed.push_back(triangle);
        } else if (embankment && (concrete || triangle.mColour == "park" ||
                                  (triangle.mColour == "gravel" && LiesAt(triangle, top)))) {
            parts.mEmbankment.push_back(triangle);
        } else {
            parts.mOthers.push_back(triangle);
        }
    }
    return parts;
}

// ---------- A whole Layout ----------

/// What the check of a Layout measured, the worst over several when it is passed on.
struct Measured {
    /// The most that the flat areas of one height overlap, in square metres.
    double mOverlapSquareM = 0.0;
    /// The most that flat areas of one height lie over the cut, in square metres.
    double mOverCutSquareM = 0.0;
    /// How much the fields and the cut together differ from the rectangle of the fields, as a
    /// share of it.
    double mMissingShare = 0.0;
    /// The land of Districts and of streets and the Bank that nothing covers, in square metres.
    double mUncoveredSquareM = 0.0;
    std::size_t mStreetBridges = 0;
    std::size_t mPiers = 0;
    std::size_t mRailwayBridges = 0;
};

/// What the checks need of a Layout that its river and railway don't change.
struct WithoutLines {
    /// The rectangle of the fields.
    Ring mFields;
    /// Its land of streets, Corner land included.
    Rings mStreets;
    /// For each height above the streets, in millimetres, how much its areas there overlap, two at
    /// a time: the most of one pair and all pairs together, in square metres.
    std::map<std::int64_t, std::pair<double, double>> mOverlaps;
};

inline WithoutLines WithoutLinesOf(const Layout& layout) {
    WithoutLines result;
    if (CityGrammar::Detail::HasStreetLand(layout)) {
        result.mStreets = CityGrammar::Detail::StreetLandOf(layout).value_or(Rings{});
    }
    std::map<std::int64_t, std::vector<Rings>> areas;
    for (const auto& [layer, own] : GroundChecks::ExpectedLayers(layout)) {
        if (layer.mColour == "field") {
            result.mFields = own.front().front();
        } else if (layer.mUpMm > 0) {
            std::vector<Rings>& all = areas[layer.mUpMm];
            all.insert(all.end(), own.begin(), own.end());
        }
    }
    for (const auto& [upMm, own] : areas) {
        auto& [most, together] = result.mOverlaps[upMm];
        for (const double squareM : GroundChecks::PairOverlapsSquareMetres(own)) {
            most = std::max(most, squareM);
            together += squareM;
        }
    }
    return result;
}

/// What is wrong with the river, the railway and the ground of `objects`, those of `layout`, or
/// nothing, as the ticket asks of every Layout, with `own` its WithoutLinesOf. Adds what it
/// measured to `measured`.
inline std::string FaultOf(const Layout& layout, const WithoutLines& own,
                           const CityGrammar::Detail::GroundObjects& objects, Measured& measured) {
    using CityGrammar::Detail::BooleanOperation;
    constexpr double kMostSquareM = 1.0;
    constexpr double kMostShare = 0.001;
    // The library cuts slopes and the embankment in `double`s, to within 3 mm.
    constexpr double kBeyondM = 0.004;

    const bool embankment = CityGrammar::Detail::LookOfLines(layout).mEmbankment;
    const Triangles river = TrianglesOf(objects.mRiver);
    const Triangles railway = TrianglesOf(objects.mRailway);
    const RiverParts riverParts = RiverPartsOf(river);
    const RailwayParts railwayParts = RailwayPartsOf(railway, embankment);
    if (!riverParts.mOthers.empty() || !railwayParts.mOthers.empty()) {
        return "a triangle has a colour or a height that no part has";
    }

    // Everything lies within the fields, has an area, and has the normal of its triangle.
    const Ring& fields = own.mFields;
    const CityGrammar::Detail::Bounds bounds = CityGrammar::Detail::BoundsOf(fields);
    const auto metres = [](std::int64_t gu, std::int64_t zero) {
        return CityGrammar::Detail::GuToMetres(gu - zero);
    };
    const GridPoint& zero = objects.mZero;
    for (const Triangles* triangles : {&river, &railway}) {
        for (const Triangle& triangle : *triangles) {
            const Corner twice = TwiceVectorArea(triangle);
            const double length = LengthOf(twice);
            const Corner& at = triangle.mCorners[0];
            if (!(length >= 9e-7)) {
                return std::format("a triangle in {} at {}, {} has no area", triangle.mColour,
                                   at.mEast, at.mNorth);
            }
            const double along =
                ((twice.mEast * triangle.mNormal.mEast) + (twice.mNorth * triangle.mNormal.mNorth) +
                 (twice.mUp * triangle.mNormal.mUp)) /
                length;
            if (!(along > 0.9)) {
                return std::format("a triangle in {} at {}, {}, {} m², has another normal ({})",
                                   triangle.mColour, at.mEast, at.mNorth, length / 2.0, along);
            }
            for (const Corner& corner : triangle.mCorners) {
                if (corner.mEast < metres(bounds.mWest, zero.mEast) - kBeyondM ||
                    corner.mEast > metres(bounds.mEast, zero.mEast) + kBeyondM ||
                    corner.mNorth < metres(bounds.mSouth, zero.mNorth) - kBeyondM ||
                    corner.mNorth > metres(bounds.mNorth, zero.mNorth) + kBeyondM) {
                    return std::format("a triangle in {} reaches beyond the fields at {}, {}",
                                       triangle.mColour, corner.mEast, corner.mNorth);
                }
            }
        }
    }
    const auto looksUp = [](const Triangles& triangles) {
        return std::ranges::all_of(triangles, [](const Triangle& triangle) {
            return TwiceVectorArea(triangle).mUp > 0.0;
        });
    };
    if (!looksUp(riverParts.mWater) || !looksUp(riverParts.mSlopes) ||
        !looksUp(railwayParts.mBed) || !looksUp(Of(river, "street")) ||
        !looksUp(Of(railway, "gravel")) || !looksUp(Of(railway, "park"))) {
        return "water, a slope, the bed or a top doesn't look up";
    }

    // A slope reaches from the water to the Bank beside it, so that nobody looks through between
    // them.
    double lowestM = 0.0;
    double highestM = -3.0;
    for (const Triangle& triangle : riverParts.mSlopes) {
        for (const Corner& corner : triangle.mCorners) {
            lowestM = std::min(lowestM, corner.mUp);
            highestM = std::max(highestM, corner.mUp);
        }
    }
    if (!riverParts.mSlopes.empty() &&
        !(SameHeight(lowestM, -3.0) && SameHeight(highestM, -0.03))) {
        return std::format("the slopes reach from {} m to {} m", lowestM, highestM);
    }

    // The bodies.
    for (const auto& [name, triangles, openAtM] :
         {std::tuple{"bridge of a street", &riverParts.mBridges, std::optional<double>{}},
          std::tuple{"pier in the river", &riverParts.mPiers, std::optional<double>{}},
          std::tuple{"bridge of the railway", &railwayParts.mBridges, std::optional<double>{}},
          std::tuple{"pier of the railway", &railwayParts.mPiers, std::optional<double>{}},
          std::tuple{"embankment", &railwayParts.mEmbankment, std::optional<double>{0.0}},
          std::tuple{"platform", &railwayParts.mPlatforms,
                     std::optional<double>{embankment ? 5.5 : 0.0}}}) {
        if (const std::string fault = BodyFault(*triangles, openAtM); !fault.empty()) {
            return std::format("{}: {}", name, fault);
        }
    }
    measured.mStreetBridges += BodiesOf(riverParts.mBridges).size();
    measured.mPiers += BodiesOf(riverParts.mPiers).size() + BodiesOf(railwayParts.mPiers).size();
    measured.mRailwayBridges += BodiesOf(railwayParts.mBridges).size();

    // The flat areas, by their heights: those of the ground, the tops of bridges and the bed.
    const GroundChecks::GroundLayers layers = GroundChecks::LayersOf(objects.mGround, zero);
    if (!layers.mFault.empty()) {
        return "the ground: " + layers.mFault;
    }
    std::map<std::int64_t, Rings> flat;
    double fieldSquareM = 0.0;
    const auto fromZero = [&](Rings rings) {
        for (Ring& ring : rings) {
            for (GridPoint& point : ring) {
                point.mEast -= zero.mEast;
                point.mNorth -= zero.mNorth;
            }
        }
        return rings;
    };
    for (const auto& [layer, triangles] : layers.mTriangles) {
        const Rings rings = fromZero(GroundChecks::RingsOf(triangles));
        Rings& all = flat[layer.mUpMm];
        all.insert(all.end(), rings.begin(), rings.end());
        if (layer.mColour == "field") {
            fieldSquareM = GroundChecks::SquareMetresOf(triangles);
        }
    }
    Triangles tops = At(river, "street", {0.0});
    if (!embankment) {
        const Triangles bed = At(railway, "gravel", {0.0});
        tops.insert(tops.end(), bed.begin(), bed.end());
        for (const Triangle& triangle : At(railway, "concrete", {0.0})) {
            tops.push_back(triangle);
        }
    }
    const Rings topRings = RingsOf(tops);

    Rings cutRings = RingsOf(riverParts.mWater);
    const Rings slopeRings = RingsOf(riverParts.mSlopes);
    cutRings.insert(cutRings.end(), slopeRings.begin(), slopeRings.end());
    const Rings cut = Combined(BooleanOperation::Union, cutRings, {});
    std::map<std::int64_t, Rings> joined;
    for (auto& [upMm, rings] : flat) {
        // Before the bridges join their layer: those may lie over the cut.
        const double overCut = SquareMetresOf(Combined(BooleanOperation::Intersection, rings, cut));
        measured.mOverCutSquareM = std::max(measured.mOverCutSquareM, overCut);
        if (overCut > kMostSquareM) {
            return std::format("{} m² of the ground at {} mm lie over the cut", overCut, upMm);
        }
        if (upMm == 0) {
            rings.insert(rings.end(), topRings.begin(), topRings.end());
        }
        joined[upMm] = Combined(BooleanOperation::Union, rings, {});
        double overlap = SquareMetresOf(rings) - SquareMetresOf(joined[upMm]);
        if (upMm > 0) {
            // Only areas of the Layout itself lie here. Each pair of them may overlap by a sliver,
            // which rounding leaves between hundreds of gardens, and the cut adds nothing to that.
            const auto& [most, together] = own.mOverlaps.at(upMm);
            if (most > kMostSquareM) {
                return std::format("two areas at {} mm overlap by {} m²", upMm, most);
            }
            overlap -= together;
        }
        measured.mOverlapSquareM = std::max(measured.mOverlapSquareM, overlap);
        if (overlap > kMostSquareM) {
            return std::format("{} m² of the flat areas at {} mm overlap", overlap, upMm);
        }
    }
    // Slopes and water don't overlap either.
    const double cutOverlap = SquareMetresOf(cutRings) - SquareMetresOf(cut);
    measured.mOverlapSquareM = std::max(measured.mOverlapSquareM, cutOverlap);
    if (cutOverlap > kMostSquareM) {
        return std::format("{} m² of the water and the slopes overlap", cutOverlap);
    }

    const double wholeSquareM = SquareMetresOf({fields});
    const double missing =
        std::abs(fieldSquareM + SquareMetresOf(cut) - wholeSquareM) / wholeSquareM;
    measured.mMissingShare = std::max(measured.mMissingShare, missing);
    if (missing > kMostShare) {
        return std::format("the fields and the cut differ from the whole by {} %", missing * 100.0);
    }

    // Nothing is missing beside the cut in the layers of the Districts and the streets.
    const auto uncovered = [&](const Rings& land, std::int64_t upMm) {
        Rings covering = joined[upMm];
        if (upMm != 0) {
            covering.insert(covering.end(), cut.begin(), cut.end());
        }
        return SquareMetresOf(
            Combined(BooleanOperation::Difference,
                     Combined(BooleanOperation::Intersection, fromZero(land), fromZero({fields})),
                     covering));
    };
    Rings districts;
    for (const auto& district : layout.mDistricts) {
        districts.insert(districts.end(), district.mOutline.begin(), district.mOutline.end());
    }
    const Rings& streets = own.mStreets;
    Rings lines;
    if (layout.mRiver.has_value()) {
        lines = Combined(BooleanOperation::Difference, layout.mRiver->mLand, streets);
    }
    if (layout.mRailway.has_value()) {
        lines = Combined(BooleanOperation::Union, lines, layout.mRailway->mLand);
    }
    for (const auto& [name, squareM] :
         {std::pair{"Districts", uncovered(districts, -30)},
          std::pair{"lines", uncovered(lines, -30)}, std::pair{"streets", uncovered(streets, 0)}}) {
        measured.mUncoveredSquareM = std::max(measured.mUncoveredSquareM, squareM);
        if (squareM > kMostSquareM) {
            return std::format("{} m² of the land of the {} are missing", squareM, name);
        }
    }
    return "";
}

} // namespace LinesChecks
