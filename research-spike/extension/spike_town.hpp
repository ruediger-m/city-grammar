#pragma once

#include <godot_cpp/classes/mesh_instance3d.hpp>

// The bridge between the plain C++ library and Godot.
class SpikeTown : public godot::MeshInstance3D {
    GDCLASS(SpikeTown, godot::MeshInstance3D)

public:
    int64_t build(int64_t count, int64_t seed);  // returns the number of triangles

protected:
    static void _bind_methods();
};
