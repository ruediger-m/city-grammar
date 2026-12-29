#pragma once

#include "Facades/Facade.hpp"
#include "Rules/Colours.hpp"
#include "Rules/Facts.hpp"

#include <CityGrammar/Result.hpp>

#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <format>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

// Checks of the look of buildings made whole by the rules of a Rule File that ships: the faces of
// a colour seen from the south, windows in each storey, doors, and shares of rolls.
namespace LookChecks {

using CityGrammar::Detail::FacadeMesh;
using CityGrammar::Detail::FacadePart;
using CityGrammar::Detail::FactValues;
using CityGrammar::Detail::LevelOfDetail;

/// Every level of detail, the most detailed first.
inline constexpr std::array kLevels{LevelOfDetail::Full, LevelOfDetail::Simpler,
                                    LevelOfDetail::WallsAndRoofs};

/// The mesh in `mesh` of the building called `name`, or none after its mistake, which fails the
/// test.
inline std::optional<FacadeMesh> MeshOrFailure(CityGrammar::Result<FacadeMesh> mesh,
                                               std::string_view name) {
    if (!mesh.has_value()) {
        ADD_FAILURE() << name << ": " << mesh.error().mMessage;
        return std::nullopt;
    }
    return std::move(mesh).value();
}

/// The index in Colours() of the colour `name`, or 0 when there is none.
inline std::size_t Colour(std::string_view name) {
    return CityGrammar::Detail::FindColour(name).value_or(0);
}

/// The name of the colour with the index `colour` in Colours().
inline std::string_view NameOf(std::size_t colour) {
    return CityGrammar::Detail::Colours()[colour].mName;
}

/// Whether `mesh` has a part of the colour `name`.
inline bool HasColour(const FacadeMesh& mesh, std::string_view name) {
    return std::ranges::any_of(mesh.mParts, [colour = Colour(name)](const FacadePart& part) {
        return part.mColour == colour;
    });
}

/// A flat face of a mesh seen from the front: from its left to its right and its bottom to its
/// top, in metres, x and y of its positions.
struct Seen {
    double mLeftM = 0.0;
    double mRightM = 0.0;
    double mBottomM = 0.0;
    double mTopM = 0.0;
};

/// The faces of `colour` in `mesh` that look south, each the triangles that share points, as every
/// flat face has points of its own.
inline std::vector<Seen> SouthFacesOf(const FacadeMesh& mesh, std::size_t colour) {
    std::vector<Seen> faces;
    for (const FacadePart& part : mesh.mParts) {
        if (part.mColour != colour) {
            continue;
        }
        std::map<std::uint32_t, std::size_t> faceOfPoint;
        for (std::size_t t = part.mFirstTriangle; t < part.mFirstTriangle + part.mTriangleCount;
             ++t) {
            const auto& triangle = mesh.mTriangles[t];
            if (mesh.mPoints[triangle[0]].mNormal[2] < 0.99F) {
                continue;
            }
            std::optional<std::size_t> face;
            for (const std::uint32_t index : triangle) {
                if (const auto found = faceOfPoint.find(index); found != faceOfPoint.end()) {
                    face = found->second;
                }
            }
            if (!face.has_value()) {
                face = faces.size();
                faces.push_back({1e9, -1e9, 1e9, -1e9});
            }
            for (const std::uint32_t index : triangle) {
                faceOfPoint[index] = *face;
                const auto& position = mesh.mPoints[index].mPosition;
                Seen& seen = faces[*face];
                seen.mLeftM = std::min(seen.mLeftM, static_cast<double>(position[0]));
                seen.mRightM = std::max(seen.mRightM, static_cast<double>(position[0]));
                seen.mBottomM = std::min(seen.mBottomM, static_cast<double>(position[1]));
                seen.mTopM = std::max(seen.mTopM, static_cast<double>(position[1]));
            }
        }
    }
    return faces;
}

/// The number that the fact `name` of `facts` holds.
inline double Fact(const FactValues& facts, std::string_view name) {
    return std::get<double>(facts.Get(name));
}

/// The number of windows in each storey of the wall that looks south, from the ground floor up, as
/// the panes of the level `simpler` show them: one pane for each window or shop window there.
/// `facts` are those of the building's heights, and its eaves are `eavesM` above the ground.
inline std::vector<int> WindowsPerStorey(const FacadeMesh& simpler, const FactValues& facts,
                                         double eavesM) {
    const auto storeys = static_cast<std::size_t>(Fact(facts, "building.storeys"));
    const double groundTopM =
        Fact(facts, "building.base_height") + Fact(facts, "building.ground_floor_height");
    const double storeyM = Fact(facts, "building.storey_height");
    std::vector<int> counts(storeys, 0);
    for (const Seen& pane : SouthFacesOf(simpler, Colour("glass"))) {
        const double middleM = (pane.mBottomM + pane.mTopM) / 2.0;
        if (middleM > eavesM) {
            continue;
        }
        const std::size_t storey =
            middleM < groundTopM
                ? 0
                : 1 + static_cast<std::size_t>(std::floor((middleM - groundTopM) / storeyM));
        ++counts.at(std::min(storey, storeys - 1));
    }
    return counts;
}

/// The doors and gateways of the wall that looks south: the width of each, in metres, as the
/// level `simpler` shows them.
inline std::vector<double> DoorWidthsM(const FacadeMesh& simpler) {
    std::vector<double> widthsM;
    for (const Seen& door : SouthFacesOf(simpler, Colour("door"))) {
        widthsM.push_back(std::round((door.mRightM - door.mLeftM) * 100.0) / 100.0);
    }
    return widthsM;
}

/// Expects `count` of `total` to be `percent` to 4 percentage points.
inline void ExpectShare(std::size_t count, std::size_t total, double percent,
                        const std::string& what) {
    const double share = 100.0 * static_cast<double>(count) / static_cast<double>(total);
    EXPECT_NEAR(share, percent, 4.0) << what << ": " << count << " of " << total;
}

/// The shares of the colours of `counts`, of `total`, by the table of the ticket: `table` holds
/// each colour's weight, and no other colour may turn up.
inline void ExpectColours(const std::map<std::size_t, std::size_t>& counts, std::size_t total,
                          const std::map<std::string, double>& table, const std::string& what) {
    double weights = 0.0;
    for (const auto& [name, weight] : table) {
        weights += weight;
    }
    for (const auto& [name, weight] : table) {
        const auto found = counts.find(Colour(name));
        ExpectShare(found == counts.end() ? 0 : found->second, total, 100.0 * weight / weights,
                    std::format("{}, {}", what, name));
    }
    for (const auto& [colour, count] : counts) {
        EXPECT_TRUE(table.contains(std::string(NameOf(colour))))
            << what << ": " << NameOf(colour) << " " << count << " times";
    }
}

} // namespace LookChecks
