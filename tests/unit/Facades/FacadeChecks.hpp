#pragma once

#include "Basics/Hash.hpp"
#include "Facades/Facade.hpp"
#include "Rules/Colours.hpp"
#include "Rules/RuleFile.hpp"
#include "unit/Facades/ExampleWalls.hpp"

#include <CityGrammar/Result.hpp>

#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <format>
#include <optional>
#include <string>
#include <string_view>

// The tests' own check of a facade's mesh, apart from the library's code: its parts, triangles
// that have an area, normals of unit length, and triangles that face the way of their normal. And
// what the tests of facades, gables and roofs share to get there: reading their rules, and
// comparing a mesh with one turned and moved.
namespace FacadeChecks {

using CityGrammar::Result;
using CityGrammar::Detail::FacadeMesh;
using CityGrammar::Detail::FacadePart;
using CityGrammar::Detail::ReadRuleFile;
using CityGrammar::Detail::RuleFile;

/// Reads a Rule File with `buildings`, failing the test on a mistake.
inline std::optional<RuleFile> ReadBuildings(std::string_view buildings,
                                             std::string_view choices = {}) {
    const Result<RuleFile> read = ReadRuleFile(ExampleWalls::RuleFileText(buildings, choices));
    if (!read.has_value()) {
        ADD_FAILURE() << read.error().mMessage << " at " << read.error().mLine << ":"
                      << read.error().mColumn << ", " << read.error().mKeyPath;
        return std::nullopt;
    }
    return read.value();
}

/// `mesh`, every position turned by the rotation whose first column is (cos, sin) on the ground,
/// east and north, and moved by (eastM, northM).
inline FacadeMesh Turned(const FacadeMesh& mesh, double cos, double sin, double eastM,
                         double northM) {
    FacadeMesh turned = mesh;
    for (auto& point : turned.mPoints) {
        for (std::array<float, 3>* vector : {&point.mPosition, &point.mNormal}) {
            const double east = static_cast<double>((*vector)[0]);
            const double north = -static_cast<double>((*vector)[2]);
            const bool position = vector == &point.mPosition;
            const double newEast = (cos * east) - (sin * north) + (position ? eastM : 0.0);
            const double newNorth = (sin * east) + (cos * north) + (position ? northM : 0.0);
            (*vector)[0] = static_cast<float>(newEast);
            (*vector)[2] = static_cast<float>(-newNorth);
        }
    }
    return turned;
}

/// The largest distance between the positions or normals of two meshes of the same shape, or 1e9
/// when their shapes differ.
inline double Distance(const FacadeMesh& first, const FacadeMesh& second) {
    if (first.mPoints.size() != second.mPoints.size() || first.mTriangles != second.mTriangles) {
        return 1e9;
    }
    double most = 0.0;
    for (std::size_t i = 0; i < first.mPoints.size(); ++i) {
        for (std::size_t axis = 0; axis < 3; ++axis) {
            most =
                std::max(most, std::fabs(static_cast<double>(first.mPoints[i].mPosition[axis]) -
                                         static_cast<double>(second.mPoints[i].mPosition[axis])));
            most = std::max(most, std::fabs(static_cast<double>(first.mPoints[i].mNormal[axis]) -
                                            static_cast<double>(second.mPoints[i].mNormal[axis])));
        }
    }
    return most;
}

/// How far the length of a normal may be from 1.
constexpr double kUnitTolerance = 1e-5;

/// What is wrong with a facade's mesh, the first fault found, or nothing:
/// - parts that don't cover the points and triangles in order, one after the other, or whose
///   colours aren't in the order of Colours(), each once;
/// - a triangle with an index outside its part's points;
/// - a triangle without an area, as its `float` positions give it;
/// - a normal that isn't of unit length, or a triangle that isn't counter-clockwise around it.
inline std::string FaultOf(const FacadeMesh& mesh) {
    std::size_t points = 0;
    std::size_t triangles = 0;
    for (std::size_t p = 0; p < mesh.mParts.size(); ++p) {
        const FacadePart& part = mesh.mParts[p];
        if (part.mFirstPoint != points || part.mFirstTriangle != triangles ||
            part.mPointCount == 0 || part.mTriangleCount == 0) {
            return "part " + std::to_string(p) + " doesn't follow the one before it";
        }
        if (part.mColour >= CityGrammar::Detail::Colours().size() ||
            (p > 0 && part.mColour <= mesh.mParts[p - 1].mColour)) {
            return "part " + std::to_string(p) + " has a colour out of order";
        }
        points += part.mPointCount;
        triangles += part.mTriangleCount;
        for (std::size_t t = part.mFirstTriangle; t < triangles; ++t) {
            for (const std::uint32_t index : mesh.mTriangles[t]) {
                if (index < part.mFirstPoint || index >= points) {
                    return "triangle " + std::to_string(t) + " has an index outside its part";
                }
            }
        }
    }
    if (points != mesh.mPoints.size() || triangles != mesh.mTriangles.size()) {
        return "the parts don't cover every point and triangle";
    }
    for (std::size_t t = 0; t < mesh.mTriangles.size(); ++t) {
        const auto& triangle = mesh.mTriangles[t];
        std::array<std::array<double, 3>, 3> corners{};
        for (std::size_t k = 0; k < 3; ++k) {
            for (std::size_t axis = 0; axis < 3; ++axis) {
                corners[k][axis] = static_cast<double>(mesh.mPoints[triangle[k]].mPosition[axis]);
            }
        }
        std::array<double, 3> ab{};
        std::array<double, 3> ac{};
        for (std::size_t axis = 0; axis < 3; ++axis) {
            ab[axis] = corners[1][axis] - corners[0][axis];
            ac[axis] = corners[2][axis] - corners[0][axis];
        }
        const std::array<double, 3> face = {(ab[1] * ac[2]) - (ab[2] * ac[1]),
                                            (ab[2] * ac[0]) - (ab[0] * ac[2]),
                                            (ab[0] * ac[1]) - (ab[1] * ac[0])};
        const double twiceArea =
            std::sqrt((face[0] * face[0]) + (face[1] * face[1]) + (face[2] * face[2]));
        if (!(twiceArea > 0.0)) {
            return "triangle " + std::to_string(t) + " has no area";
        }
        for (const std::uint32_t index : triangle) {
            const auto& n = mesh.mPoints[index].mNormal;
            const double x = static_cast<double>(n[0]);
            const double y = static_cast<double>(n[1]);
            const double z = static_cast<double>(n[2]);
            if (std::fabs(std::sqrt((x * x) + (y * y) + (z * z)) - 1.0) > kUnitTolerance) {
                return "triangle " + std::to_string(t) + " has a normal that isn't 1 long";
            }
            // The face's own normal, against the point's: they agree to within rounding.
            if (!(((x * face[0]) + (y * face[1]) + (z * face[2])) > 0.9 * twiceArea)) {
                return "triangle " + std::to_string(t) + " doesn't face the way of its normal";
            }
        }
    }
    return "";
}

/// The mesh's positions to a millimetre, its triangles and its parts, as one number: the same on
/// every system, where meshes have to match to about a millimetre (ADR 0001).
inline std::uint64_t HashToMillimetre(const FacadeMesh& mesh) {
    std::string text;
    for (const auto& point : mesh.mPoints) {
        for (const float value : point.mPosition) {
            text += std::format("{},", std::llround(static_cast<double>(value) * 1000.0));
        }
    }
    for (const auto& triangle : mesh.mTriangles) {
        text += std::format("{},{},{};", triangle[0], triangle[1], triangle[2]);
    }
    for (const FacadePart& part : mesh.mParts) {
        text += std::format("{},{},{},{},{};", part.mColour, part.mFirstPoint, part.mPointCount,
                            part.mFirstTriangle, part.mTriangleCount);
    }
    return CityGrammar::Detail::HashText(text);
}

} // namespace FacadeChecks
