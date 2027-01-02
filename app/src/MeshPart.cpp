#include "MeshPart.hpp"

#include <CityGrammar/Buildings.hpp>
#include <CityGrammar/Colour.hpp>
#include <CityGrammar/Mesh.hpp>
#include <CityGrammar/Plan.hpp>

#include <godot_cpp/classes/array_mesh.hpp>
#include <godot_cpp/classes/mesh.hpp>
#include <godot_cpp/core/class_db.hpp>
#include <godot_cpp/variant/array.hpp>
#include <godot_cpp/variant/color.hpp>
#include <godot_cpp/variant/variant.hpp>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <span>
#include <utility>

namespace CityGrammar::App {

void MeshPart::Fill(const Point& zero, std::span<const MeshPoint> points,
                    std::span<const std::array<std::uint32_t, 3>> triangles,
                    std::span<const ColourTriangles> runs, std::span<const MeshColour> colours) {
    mPlace = godot::Vector3(static_cast<float>(zero.mEast), 0.0F, static_cast<float>(-zero.mNorth));
    const auto count = static_cast<std::int64_t>(points.size());
    mPoints.resize(count);
    mNormals.resize(count);
    mColours.resize(count);
    mCorners.resize(static_cast<std::int64_t>(triangles.size() * 3));
    godot::Vector3* const pointsInto = mPoints.ptrw();
    godot::Vector3* const normalsInto = mNormals.ptrw();
    for (std::size_t i = 0; i < points.size(); ++i) {
        const MeshPoint& point = points[i];
        pointsInto[i] = godot::Vector3(point.mPosition[0], point.mPosition[1], point.mPosition[2]);
        normalsInto[i] = godot::Vector3(point.mNormal[0], point.mNormal[1], point.mNormal[2]);
    }
    godot::Color* const coloursInto = mColours.ptrw();
    for (const ColourTriangles& run : runs) {
        const Rgb8 rgb = colours[run.mColour].mRgb;
        const godot::Color colour = godot::Color::from_rgba8(rgb.mRed, rgb.mGreen, rgb.mBlue);
        std::fill_n(coloursInto + run.mFirstPoint, run.mPointCount, colour);
    }
    std::int32_t* const cornersInto = mCorners.ptrw();
    for (std::size_t i = 0; i < triangles.size(); ++i) {
        // Godot shows the side from which a triangle runs clockwise, the library the other one.
        cornersInto[3 * i] = static_cast<std::int32_t>(triangles[i][0]);
        cornersInto[(3 * i) + 1] = static_cast<std::int32_t>(triangles[i][2]);
        cornersInto[(3 * i) + 2] = static_cast<std::int32_t>(triangles[i][1]);
    }
    if (count > 0) {
        mBox.position = mPlace + pointsInto[0];
        for (std::int64_t i = 1; i < count; ++i) {
            mBox.expand_to(mPlace + pointsInto[i]);
        }
    }
}

godot::Vector3 MeshPart::Place() const {
    return mPlace;
}

godot::AABB MeshPart::Box() const {
    return mBox;
}

godot::Ref<godot::ArrayMesh> MeshPart::TakeMesh() {
    godot::Array arrays;
    arrays.resize(godot::Mesh::ARRAY_MAX);
    arrays[godot::Mesh::ARRAY_VERTEX] = mPoints;
    arrays[godot::Mesh::ARRAY_NORMAL] = mNormals;
    arrays[godot::Mesh::ARRAY_COLOR] = mColours;
    arrays[godot::Mesh::ARRAY_INDEX] = mCorners;
    godot::Ref<godot::ArrayMesh> mesh;
    mesh.instantiate();
    mesh->add_surface_from_arrays(godot::Mesh::PRIMITIVE_TRIANGLES, arrays);
    mNormals.clear();
    mColours.clear();
    return mesh;
}

double MeshPart::DistanceTo(const godot::Vector3& from, const godot::Vector3& ray) const {
    double nearest = std::numeric_limits<double>::infinity();
    if (!mBox.has_point(from) && !mBox.intersects_ray(from, ray)) {
        return nearest;
    }
    const godot::Vector3 start = from - mPlace;
    const godot::Vector3* const points = mPoints.ptr();
    const std::int32_t* const corners = mCorners.ptr();
    for (std::int64_t i = 0; i + 2 < mCorners.size(); i += 3) {
        // The method of Möller and Trumbore.
        const godot::Vector3& corner = points[corners[i]];
        const godot::Vector3 side = points[corners[i + 1]] - corner;
        const godot::Vector3 otherSide = points[corners[i + 2]] - corner;
        const godot::Vector3 across = ray.cross(otherSide);
        const double facing = side.dot(across);
        // Clockwise as seen from the camera, so the front is where this is below 0.
        if (facing > -1e-9) {
            continue;
        }
        const godot::Vector3 toStart = start - corner;
        const double share = toStart.dot(across) / facing;
        const godot::Vector3 up = toStart.cross(side);
        const double otherShare = ray.dot(up) / facing;
        if (share < 0.0 || otherShare < 0.0 || share + otherShare > 1.0) {
            continue;
        }
        const double distance = otherSide.dot(up) / facing;
        if (distance > 0.0) {
            nearest = std::min(nearest, distance);
        }
    }
    return nearest;
}

double MeshPart::Farthest(const godot::Vector3& way) const {
    double farthest = -std::numeric_limits<double>::infinity();
    const godot::Vector3* const points = mPoints.ptr();
    for (std::int64_t i = 0; i < mPoints.size(); ++i) {
        farthest = std::max<double>(farthest, way.dot(points[i]));
    }
    return farthest + way.dot(mPlace);
}

void MeshPart::_bind_methods() {
    godot::ClassDB::bind_method(godot::D_METHOD("place"), &MeshPart::Place);
    godot::ClassDB::bind_method(godot::D_METHOD("box"), &MeshPart::Box);
    godot::ClassDB::bind_method(godot::D_METHOD("take_mesh"), &MeshPart::TakeMesh);
    godot::ClassDB::bind_method(godot::D_METHOD("distance_to", "from", "ray"),
                                &MeshPart::DistanceTo);
    godot::ClassDB::bind_method(godot::D_METHOD("farthest", "way"), &MeshPart::Farthest);
}

} // namespace CityGrammar::App
