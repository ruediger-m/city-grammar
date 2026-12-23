#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include "spike/town.hpp"

TEST_CASE("houses become a closed mesh with one normal and colour per corner") {
    const auto houses = spike::make_houses(200, 7);
    REQUIRE(houses.size() == 200);

    const auto mesh = spike::make_mesh(houses);
    CHECK(mesh.positions.size() % 3 == 0);
    CHECK(mesh.positions.size() > 200 * 30);
    CHECK(mesh.normals.size() == mesh.positions.size());
    CHECK(mesh.colours.size() == mesh.positions.size());

    // The same seed gives the same town. Compare the printed checksum between compilers by hand.
    CHECK(spike::checksum(mesh) == spike::checksum(spike::make_mesh(spike::make_houses(200, 7))));
    CHECK(spike::checksum(mesh) != spike::checksum(spike::make_mesh(spike::make_houses(200, 8))));
    MESSAGE("mesh checksum for seed 7: ", spike::checksum(mesh));
}
