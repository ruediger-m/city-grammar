#pragma once

#include "Buildings/BuildingMesh.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <format>
#include <ostream>
#include <span>
#include <string>

// Writes meshes side by side from west to east into one OBJ file, to look at in any 3D viewer. The
// tools beside the tests use it, never the library.
namespace ObjTools {

/// A name as an OBJ object's or group's: letters and digits, the rest underscores.
inline std::string ObjectName(const std::string& name) {
    std::string object = name;
    std::replace_if(
        object.begin(), object.end(),
        [](char c) {
            return !((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9'));
        },
        '_');
    return object;
}

/// Writes objects one after another, each moved east past the last one with a gap.
///
/// An object starts with Object, which needs how far its points reach west and east. Then come
/// its points with Points, and the triangles between them with Group, as often as it has pieces.
/// A Group's indices count from the first point of the last Points.
class ObjWriter {
public:
    ObjWriter(std::ostream& file, float gapM) : mFile(file), mGapM(gapM) {}

    /// Widens `lowXM` and `highXM`, metres east, to take in every point's position.
    static void Reach(std::span<const CityGrammar::Detail::MeshPoint> points, float& lowXM,
                      float& highXM) {
        for (const CityGrammar::Detail::MeshPoint& point : points) {
            lowXM = std::min(lowXM, point.mPosition[0]);
            highXM = std::max(highXM, point.mPosition[0]);
        }
    }

    /// Starts an object whose points reach from `lowXM` to `highXM` east.
    void Object(const std::string& name, float lowXM, float highXM) {
        mName = ObjectName(name);
        mShiftM = mEastM - lowXM;
        mEastM += (highXM - lowXM) + mGapM;
        mFile << std::format("o {}\n", mName);
    }

    /// Writes points of the object, with their normals.
    void Points(std::span<const CityGrammar::Detail::MeshPoint> points) {
        mFirst = mWritten;
        for (const CityGrammar::Detail::MeshPoint& point : points) {
            mFile << std::format("v {} {} {}\nvn {} {} {}\n", point.mPosition[0] + mShiftM,
                                 point.mPosition[1], point.mPosition[2], point.mNormal[0],
                                 point.mNormal[1], point.mNormal[2]);
        }
        mWritten += points.size();
    }

    /// Writes a group of triangles, named after the object and the piece.
    void Group(const std::string& piece, std::span<const std::array<std::uint32_t, 3>> triangles) {
        mFile << std::format("g {}_{}\n", mName, ObjectName(piece));
        for (const auto& triangle : triangles) {
            // OBJ counts from 1, over the whole file.
            mFile << std::format("f {0}//{0} {1}//{1} {2}//{2}\n", mFirst + triangle[0] + 1,
                                 mFirst + triangle[1] + 1, mFirst + triangle[2] + 1);
        }
    }

private:
    std::ostream& mFile;
    float mGapM;
    std::string mName;
    float mEastM = 0.0F;
    float mShiftM = 0.0F;
    std::size_t mWritten = 0;
    std::size_t mFirst = 0;
};

} // namespace ObjTools
