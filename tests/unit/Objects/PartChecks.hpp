#pragma once

#include "Buildings/BuildingMesh.hpp"
#include "Facades/Facade.hpp"
#include "Geometry/Grid.hpp"
#include "Layout/Layout.hpp"
#include "Objects/BuildingObjects.hpp"
#include "Objects/PartsOfBuildings.hpp"
#include "unit/Objects/WholeDistricts.hpp"
#include "unit/SpaceVectors.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

// What the tests of the parts of buildings check on what MakePartsOfBuildings makes: that every
// triangle of every object is in exactly one part, with its colour, its building and its place on
// the ground, and that the parts keep to their District, their square and their size.
namespace PartChecks {

using CityGrammar::Detail::BuildingObject;
using CityGrammar::Detail::BuildingTriangles;
using CityGrammar::Detail::FacadePart;
using CityGrammar::Detail::GridPoint;
using CityGrammar::Detail::Layout;
using CityGrammar::Detail::MeshPoint;
using CityGrammar::Detail::PartOfBuildings;
using SpaceVectors::CrossOf;
using SpaceVectors::DotOf;
using SpaceVectors::Minus;
using SpaceVectors::Space;
using SpaceVectors::SpaceOf;

/// How far a point of a part may lie from the object's own, turned and moved, in metres.
inline constexpr double kMostApartM = 0.001;
/// How far the length of a normal may be from 1, and a turned normal from the object's.
inline constexpr double kNormalTolerance = 1e-5;
/// Twice the area, along its normal, below which an object's triangle may turn by rounding, so
/// whether it still looks outwards isn't checked: about half a square centimetre.
inline constexpr double kTwiceLeastFaceSquareM = 1e-4;

/// How many triangles FaultOf checked, and of those how many it checked to look outwards.
struct Checked {
    std::size_t mTriangles = 0;
    std::size_t mFaces = 0;
};

/// A point of `part`, or with `direction` a direction, in metres from the grid's origin: x to the
/// east, y up and z to the south.
inline Space InPlace(const PartOfBuildings& part, const std::array<float, 3>& position,
                     bool direction = false) {
    const Space space = SpaceOf(position);
    if (direction) {
        return space;
    }
    return {CityGrammar::Detail::GuToMetres(part.mZero.mEast) + space[0], space[1],
            -CityGrammar::Detail::GuToMetres(part.mZero.mNorth) + space[2]};
}

/// The length of `vector`.
inline double LengthOf(const Space& vector) {
    return std::sqrt(DotOf(vector, vector));
}

/// The colour of triangle `triangle` of a mesh with `parts`, from the FacadePart that holds it.
inline std::optional<std::size_t> ColourOf(const std::vector<FacadePart>& parts,
                                           std::size_t triangle) {
    for (const FacadePart& one : parts) {
        if (triangle >= one.mFirstTriangle && triangle < one.mFirstTriangle + one.mTriangleCount) {
            return one.mColour;
        }
    }
    return std::nullopt;
}

/// What is wrong with `parts`, those of `objects` of `layout`, or "" when nothing is: the first
/// fault it finds. Counts what it checked in `checked`.
inline std::string FaultOf(const Layout& layout, const std::vector<BuildingObject>& objects,
                           const std::vector<PartOfBuildings>& parts, Checked& checked) {
    std::map<std::uint32_t, std::size_t> objectOf;
    for (std::size_t i = 0; i < objects.size(); ++i) {
        objectOf[objects[i].mFootprints.front()] = i;
    }
    // How many of each object's triangles of each colour the parts hold.
    std::map<std::pair<std::size_t, std::size_t>, std::size_t> held;
    const std::int64_t squareGu =
        CityGrammar::Detail::MetresToGu(CityGrammar::Detail::kPartSquareM);
    std::optional<std::tuple<std::uint32_t, std::int64_t, std::int64_t>> previous;
    for (std::size_t p = 0; p < parts.size(); ++p) {
        const PartOfBuildings& part = parts[p];
        const std::string where = "part " + std::to_string(p) + ": ";
        const auto key = std::tuple(part.mDistrict, part.mSquareNorth, part.mSquareEast);
        if (previous.has_value() && key < *previous) {
            return where + "out of order";
        }
        previous = key;
        if (part.mZero.mEast !=
                layout.mCentre.mEast + (part.mSquareEast * squareGu) + (squareGu / 2) ||
            part.mZero.mNorth !=
                layout.mCentre.mNorth + (part.mSquareNorth * squareGu) + (squareGu / 2)) {
            return where + "its zero point isn't the middle of its square";
        }
        std::vector<std::uint32_t> buildings;
        std::size_t next = 0;
        for (const BuildingTriangles& run : part.mRuns) {
            const std::string at = where + "building " + std::to_string(run.mBuilding) + ": ";
            if (run.mFirstTriangle != next || run.mTriangleCount == 0) {
                return at + "the runs don't follow each other";
            }
            next = run.mFirstTriangle + run.mTriangleCount;
            if (next > part.mMesh.mTriangles.size()) {
                return at + "a run goes past the last triangle";
            }
            if (std::ranges::find(buildings, run.mBuilding) == buildings.end()) {
                buildings.push_back(run.mBuilding);
            }
            if (!objectOf.contains(run.mBuilding)) {
                return at + "no object";
            }
            const BuildingObject& object = objects[objectOf.at(run.mBuilding)];
            const auto& first = layout.mFootprints[object.mFootprints.front()];
            if (layout.mBlocks[layout.mLots[first.mLot].mBlock].mDistrict != part.mDistrict) {
                return at + "of another District";
            }
            const GridPoint corner{.mEast = part.mZero.mEast - (squareGu / 2),
                                   .mNorth = part.mZero.mNorth - (squareGu / 2)};
            if (object.mZero.mEast < corner.mEast ||
                object.mZero.mEast >= corner.mEast + squareGu ||
                object.mZero.mNorth < corner.mNorth ||
                object.mZero.mNorth >= corner.mNorth + squareGu) {
                return at + "its zero point is outside the square";
            }
            // The run's colour, and the triangles of the object's FacadePart of that colour.
            const std::optional<std::size_t> colour =
                ColourOf(part.mMesh.mParts, run.mFirstTriangle);
            if (!colour.has_value() || ColourOf(part.mMesh.mParts, next - 1) != colour) {
                return at + "a run of more than one colour";
            }
            const auto own = std::ranges::find(object.mMesh.mParts, *colour, &FacadePart::mColour);
            if (own == object.mMesh.mParts.end() || own->mTriangleCount != run.mTriangleCount) {
                return at + "not the triangles of the object's colour " + std::to_string(*colour);
            }
            held[{objectOf.at(run.mBuilding), *colour}] += run.mTriangleCount;
            for (std::size_t t = 0; t < run.mTriangleCount; ++t) {
                const std::string ofTriangle =
                    at + "triangle " + std::to_string(run.mFirstTriangle + t) + ": ";
                const std::array<std::uint32_t, 3>& ours =
                    part.mMesh.mTriangles[run.mFirstTriangle + t];
                const std::array<std::uint32_t, 3>& theirs =
                    object.mMesh.mTriangles[own->mFirstTriangle + t];
                std::array<Space, 3> now{};
                std::array<Space, 3> was{};
                for (std::size_t k = 0; k < 3; ++k) {
                    const MeshPoint& point = part.mMesh.mPoints[ours[k]];
                    const MeshPoint& theirPoint = object.mMesh.mPoints[theirs[k]];
                    now[k] = InPlace(part, point.mPosition);
                    was[k] = WholeDistricts::InPlace(object, theirPoint.mPosition);
                    if (LengthOf(Minus(now[k], was[k])) > kMostApartM) {
                        return ofTriangle + "a point away from the object's";
                    }
                    const Space normal = SpaceOf(point.mNormal);
                    if (std::abs(LengthOf(normal) - 1.0) > kNormalTolerance) {
                        return ofTriangle + "a normal not of length 1";
                    }
                    if (LengthOf(Minus(normal, WholeDistricts::InPlace(object, theirPoint.mNormal,
                                                                       true))) > kNormalTolerance) {
                        return ofTriangle + "a normal turned from the object's";
                    }
                }
                // It looks the way the object's triangle looks: out of the side its normal says.
                const Space face = CrossOf(Minus(now[1], now[0]), Minus(now[2], now[0]));
                const Space wasFace = CrossOf(Minus(was[1], was[0]), Minus(was[2], was[0]));
                const Space normal = SpaceOf(part.mMesh.mPoints[ours[0]].mNormal);
                const double wasLooks = DotOf(
                    wasFace,
                    WholeDistricts::InPlace(object, object.mMesh.mPoints[theirs[0]].mNormal, true));
                if (wasLooks > kTwiceLeastFaceSquareM) {
                    if (!(DotOf(face, normal) > 0.0)) {
                        return ofTriangle + "it looks inwards";
                    }
                    ++checked.mFaces;
                }
                ++checked.mTriangles;
            }
        }
        if (next != part.mMesh.mTriangles.size()) {
            return where + "the runs don't cover every triangle";
        }
        const std::uint64_t bytes = CityGrammar::Detail::PartBytesOf(part.mMesh);
        if (buildings.size() > 1 && bytes > CityGrammar::Detail::kMostPartBytes) {
            return where + std::to_string(bytes) + " bytes in " + std::to_string(buildings.size()) +
                   " buildings";
        }
    }
    // Every triangle of every object is in exactly one part.
    for (std::size_t i = 0; i < objects.size(); ++i) {
        for (const FacadePart& own : objects[i].mMesh.mParts) {
            const auto found = held.find({i, own.mColour});
            if ((found == held.end() ? 0 : found->second) != own.mTriangleCount) {
                return "object " + std::to_string(i) + ", colour " + std::to_string(own.mColour) +
                       ": not every triangle in exactly one part";
            }
        }
    }
    return "";
}

} // namespace PartChecks
