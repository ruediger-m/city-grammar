#include "spike_town.hpp"

#include <godot_cpp/classes/array_mesh.hpp>
#include <godot_cpp/classes/standard_material3d.hpp>
#include <godot_cpp/core/class_db.hpp>
#include <godot_cpp/variant/packed_color_array.hpp>
#include <godot_cpp/variant/packed_vector3_array.hpp>

#include "spike/town.hpp"

using namespace godot;

int64_t SpikeTown::build(int64_t count, int64_t seed) {
    const spike::TriangleMesh source =
        spike::make_mesh(spike::make_houses(static_cast<int>(count), static_cast<uint32_t>(seed)));
    const int64_t size = static_cast<int64_t>(source.positions.size());

    PackedVector3Array positions, normals;
    PackedColorArray colours;
    positions.resize(size);
    normals.resize(size);
    colours.resize(size);
    for (int64_t i = 0; i < size; ++i) {
        const auto& p = source.positions[static_cast<size_t>(i)];
        const auto& n = source.normals[static_cast<size_t>(i)];
        const auto& c = source.colours[static_cast<size_t>(i)];
        positions.set(i, Vector3(p.x, p.y, p.z));
        normals.set(i, Vector3(n.x, n.y, n.z));
        colours.set(i, Color(c.x, c.y, c.z));
    }

    Array arrays;
    arrays.resize(Mesh::ARRAY_MAX);
    arrays[Mesh::ARRAY_VERTEX] = positions;
    arrays[Mesh::ARRAY_NORMAL] = normals;
    arrays[Mesh::ARRAY_COLOR] = colours;

    Ref<ArrayMesh> mesh;
    mesh.instantiate();
    mesh->add_surface_from_arrays(Mesh::PRIMITIVE_TRIANGLES, arrays);
    Ref<StandardMaterial3D> material;
    material.instantiate();
    material->set_flag(BaseMaterial3D::FLAG_ALBEDO_FROM_VERTEX_COLOR, true);
    material->set_flag(BaseMaterial3D::FLAG_SRGB_VERTEX_COLOR, true);
    material->set_roughness(0.9f);
    mesh->surface_set_material(0, material);
    set_mesh(mesh);
    return size / 3;
}

void SpikeTown::_bind_methods() {
    ClassDB::bind_method(D_METHOD("build", "count", "seed"), &SpikeTown::build);
}
