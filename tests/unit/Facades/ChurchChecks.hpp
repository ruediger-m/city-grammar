#pragma once

#include "Facades/Church.hpp"
#include "Facades/Facade.hpp"
#include "Facades/Solids.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <utility>
#include <vector>

// The tests' own checks of the bodies of a church, apart from the library's code: closed but at
// the bottom, facing outwards, and where they lie.
namespace ChurchChecks {

using CityGrammar::Detail::ChurchBody;
using CityGrammar::Detail::ChurchPart;
using CityGrammar::Detail::SolidFace;
using CityGrammar::Detail::SpacePoint;

/// `mesh`, such as a turret's, as one body, each triangle a face of its own, with its positions
/// turned from x east, y up and z south to east, north and up.
inline ChurchBody BodyOfMesh(const CityGrammar::Detail::FacadeMesh& mesh) {
    ChurchBody body;
    for (const auto& triangle : mesh.mTriangles) {
        SolidFace face;
        for (const std::uint32_t index : triangle) {
            const auto& position = mesh.mPoints[index].mPosition;
            face.mPoints.push_back({static_cast<double>(position[0]),
                                    -static_cast<double>(position[2]),
                                    static_cast<double>(position[1])});
        }
        face.mTriangles = {{0, 1, 2}};
        body.mFaces.push_back(std::move(face));
    }
    return body;
}

/// The box around bodies, in metres east, north and up.
struct Bounds {
    double mWest = 1e300;
    double mEast = -1e300;
    double mSouth = 1e300;
    double mNorth = -1e300;
    double mBottom = 1e300;
    double mTop = -1e300;

    void Add(const SpacePoint& point) {
        mWest = std::min(mWest, point.mEast);
        mEast = std::max(mEast, point.mEast);
        mSouth = std::min(mSouth, point.mNorth);
        mNorth = std::max(mNorth, point.mNorth);
        mBottom = std::min(mBottom, point.mUp);
        mTop = std::max(mTop, point.mUp);
    }
};

inline Bounds BoundsOf(const ChurchBody& body) {
    Bounds bounds;
    for (const SolidFace& face : body.mFaces) {
        for (const SpacePoint& point : face.mPoints) {
            bounds.Add(point);
        }
    }
    return bounds;
}

/// The bounds of the faces of `colour` in `body`.
inline Bounds BoundsOf(const ChurchBody& body, std::size_t colour) {
    Bounds bounds;
    for (const SolidFace& face : body.mFaces) {
        if (face.mColour == colour) {
            for (const SpacePoint& point : face.mPoints) {
                bounds.Add(point);
            }
        }
    }
    return bounds;
}

/// The bodies that are `part`, and with `on` stand on that.
inline std::vector<ChurchBody> BodiesOf(const std::vector<ChurchBody>& bodies, ChurchPart part,
                                        std::optional<ChurchPart> on = std::nullopt) {
    std::vector<ChurchBody> found;
    for (const ChurchBody& body : bodies) {
        if (body.mPart == part && (!on.has_value() || body.mOn == *on)) {
            found.push_back(body);
        }
    }
    return found;
}

/// The colours of a body's faces, each once, in order.
inline std::vector<std::size_t> ColoursOf(const ChurchBody& body) {
    std::vector<std::size_t> colours;
    for (const SolidFace& face : body.mFaces) {
        colours.push_back(face.mColour);
    }
    std::ranges::sort(colours);
    colours.erase(std::ranges::unique(colours).begin(), colours.end());
    return colours;
}

using Key = std::array<std::int64_t, 3>;

// A position to a micrometre, so that one computed twice the same way is one key.
inline Key KeyOf(const SpacePoint& point) {
    return {std::llround(point.mEast * 1e6), std::llround(point.mNorth * 1e6),
            std::llround(point.mUp * 1e6)};
}

/// What is wrong with a closed body, or nothing:
/// - a side of a triangle that no other triangle has the other way round, unless it is level, at
///   the lowest height of the body, and its triangle lies above it: the open bottom;
/// - a volume, with the bottom closed, that isn't above 0, so that the faces look inwards.
inline std::string ClosedFaultOf(const ChurchBody& body) {
    std::map<std::pair<Key, Key>, int> sides;
    for (const SolidFace& face : body.mFaces) {
        for (const auto& triangle : face.mTriangles) {
            for (std::size_t k = 0; k < 3; ++k) {
                sides[{KeyOf(face.mPoints[triangle[k]]),
                       KeyOf(face.mPoints[triangle[(k + 1) % 3]])}] += 1;
            }
        }
    }
    const double bottom = BoundsOf(body).mBottom;
    double sixVolume = 0.0;
    for (const SolidFace& face : body.mFaces) {
        for (const auto& triangle : face.mTriangles) {
            std::array<SpacePoint, 3> corners{};
            for (std::size_t k = 0; k < 3; ++k) {
                corners.at(k) = face.mPoints[triangle[k]];
                corners.at(k).mUp -= bottom;
            }
            const auto& [a, b, c] = corners;
            sixVolume += (a.mEast * ((b.mNorth * c.mUp) - (b.mUp * c.mNorth))) -
                         (a.mNorth * ((b.mEast * c.mUp) - (b.mUp * c.mEast))) +
                         (a.mUp * ((b.mEast * c.mNorth) - (b.mNorth * c.mEast)));
            for (std::size_t k = 0; k < 3; ++k) {
                const SpacePoint& from = face.mPoints[triangle[k]];
                const SpacePoint& to = face.mPoints[triangle[(k + 1) % 3]];
                const SpacePoint& other = face.mPoints[triangle[(k + 2) % 3]];
                const int there = sides[{KeyOf(from), KeyOf(to)}];
                const int back = sides[{KeyOf(to), KeyOf(from)}];
                if (there == back) {
                    continue;
                }
                const bool openBottom = back == 0 && std::abs(from.mUp - bottom) < 1e-6 &&
                                        std::abs(to.mUp - bottom) < 1e-6 && other.mUp > bottom;
                if (!openBottom) {
                    return "a side at " + std::to_string(from.mEast) + ", " +
                           std::to_string(from.mNorth) + ", " + std::to_string(from.mUp) +
                           " has no partner";
                }
            }
        }
    }
    if (!(sixVolume > 0.0)) {
        return "the body looks inwards";
    }
    return "";
}

} // namespace ChurchChecks
