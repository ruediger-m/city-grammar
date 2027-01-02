#pragma once

#include <CityGrammar/Buildings.hpp>
#include <CityGrammar/Mesh.hpp>
#include <CityGrammar/Plan.hpp>

#include <godot_cpp/classes/array_mesh.hpp>
#include <godot_cpp/classes/ref.hpp>
#include <godot_cpp/classes/ref_counted.hpp>
#include <godot_cpp/variant/aabb.hpp>
#include <godot_cpp/variant/packed_color_array.hpp>
#include <godot_cpp/variant/packed_int32_array.hpp>
#include <godot_cpp/variant/packed_vector3_array.hpp>
#include <godot_cpp/variant/vector3.hpp>

#include <array>
#include <cstdint>
#include <span>

namespace CityGrammar::App {

/// One mesh of the 3D view: a Part of buildings or a Part of the ground. It is filled on the thread
/// that makes the Settlement, and becomes a mesh of Godot on the main thread, when the view asks
/// for it. Afterwards it still knows its triangles, to find what is under the cursor.
class MeshPart final : public godot::RefCounted {
    GDCLASS(MeshPart, godot::RefCounted)

public:
    /// Takes over a Part: its zero point, points and triangles, and the colour of each run.
    void Fill(const Point& zero, std::span<const MeshPoint> points,
              std::span<const std::array<std::uint32_t, 3>> triangles,
              std::span<const ColourTriangles> runs, std::span<const MeshColour> colours);

    /// Its zero point in the 3D view, where the mesh goes: x to the east, y up and z to the south.
    [[nodiscard]] godot::Vector3 Place() const;

    /// The box around its triangles in the 3D view.
    [[nodiscard]] godot::AABB Box() const;

    /// Its mesh, with a colour at each point. It is handed to the graphics card here, which takes
    /// a few milliseconds, and only once: call it a single time.
    [[nodiscard]] godot::Ref<godot::ArrayMesh> TakeMesh();

    /// How far along `ray`, of unit length, from `from` the first triangle is that faces there,
    /// in metres, or infinity without one.
    [[nodiscard]] double DistanceTo(const godot::Vector3& from, const godot::Vector3& ray) const;

    /// How far it reaches in the direction `way`: the largest dot product of `way` with any of its
    /// points, or minus infinity without one.
    [[nodiscard]] double Farthest(const godot::Vector3& way) const;

protected:
    static void _bind_methods();

private:
    godot::Vector3 mPlace;
    godot::AABB mBox;
    godot::PackedVector3Array mPoints;
    godot::PackedInt32Array mCorners;
    // Empty once the mesh is made.
    godot::PackedVector3Array mNormals;
    godot::PackedColorArray mColours;
};

} // namespace CityGrammar::App
