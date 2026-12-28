#pragma once

#include "Buildings/BuildingMesh.hpp"
#include "Geometry/Grid.hpp"
#include "Roofs/RoofProfiles.hpp"
#include "Rules/Facts.hpp"
#include "unit/Roofs/SkeletonOutlines.hpp"

#include <array>
#include <string>
#include <utility>
#include <vector>

// The buildings the ticket names, which the tests check and the OBJ tool writes side by side. The
// walls of each go from 0 m to the eaves at 3 m.
namespace ExampleBuildings {

using CityGrammar::Detail::Building;
using CityGrammar::Detail::EdgeSide;
using CityGrammar::Detail::GridPoint;
using CityGrammar::Detail::Ring;
using CityGrammar::Detail::RoofKind;
using SkeletonOutlines::At;
using SkeletonOutlines::Rectangle;

/// The five roofs.
inline constexpr std::array<RoofKind, 5> kRoofs{RoofKind::Flat, RoofKind::Gabled, RoofKind::Hipped,
                                                RoofKind::Mansard, RoofKind::SteepToStreet};

/// A building on an outline with walls from 0 m to 3 m, measured from the Settlement's origin.
inline Building Make(Ring outline, std::vector<EdgeSide> sides, RoofKind roof, double slope,
                     double parapetM = 0.0) {
    return {.mOutline = std::move(outline),
            .mSides = std::move(sides),
            .mWallBottomM = 0.0,
            .mEavesM = 3.0,
            .mRoof = roof,
            .mSlope = slope,
            .mParapetM = parapetM,
            .mZero = GridPoint{}};
}

/// Every edge free and away from the street.
inline std::vector<EdgeSide> Free(std::size_t count) {
    return std::vector<EdgeSide>(count, EdgeSide::Other);
}

/// The first edge at the street and the others free.
inline std::vector<EdgeSide> StreetFirst(std::size_t count) {
    std::vector<EdgeSide> sides{EdgeSide::Street};
    sides.resize(count, EdgeSide::Other);
    return sides;
}

/// A row house: the street to the south, shared walls to the east and west, a yard to the north.
inline const std::vector<EdgeSide> kRowHouse{EdgeSide::Street, EdgeSide::SharedWall,
                                             EdgeSide::Other, EdgeSide::SharedWall};

/// The corner house: an L whose outer sides, south and west, are at the street, and whose arms
/// end in shared walls.
inline Ring CornerHouseOutline() {
    return SkeletonOutlines::LShape(10, 10);
}

inline const std::vector<EdgeSide> kCornerHouseSides{EdgeSide::Street,     EdgeSide::SharedWall,
                                                     EdgeSide::Other,      EdgeSide::Other,
                                                     EdgeSide::SharedWall, EdgeSide::Street};

/// The L, T, U and H shapes of the skeleton's corpus, each with its first edge at the street.
inline std::vector<std::pair<std::string, Ring>> CorpusShapes() {
    return {{"L", SkeletonOutlines::LShape(10, 10)},
            {"T", SkeletonOutlines::TShape(10, 20)},
            {"U", SkeletonOutlines::UShape(10, 10)},
            {"H", SkeletonOutlines::HShape(8, 8)}};
}

/// Every building the ticket names, each with a name.
inline std::vector<std::pair<std::string, Building>> All() {
    std::vector<std::pair<std::string, Building>> all{
        {"gabled 10 x 8", Make(Rectangle(0, 0, 10, 8), Free(4), RoofKind::Gabled, 1.05)},
        {"hipped 12 x 10", Make(Rectangle(0, 0, 12, 10), Free(4), RoofKind::Hipped, 0.9)},
        {"hipped 30 x 20", Make(Rectangle(0, 0, 30, 20), Free(4), RoofKind::Hipped, 0.8)},
        {"gabled with a shared wall",
         Make(Rectangle(0, 0, 9, 12),
              {EdgeSide::Street, EdgeSide::SharedWall, EdgeSide::Other, EdgeSide::Other},
              RoofKind::Gabled, 0.75)},
        {"three corners", Make({At(0, 0), At(12, 0), At(0, 9)}, Free(3), RoofKind::Gabled, 1.0)},
        {"flat 10 x 8", Make(Rectangle(0, 0, 10, 8), Free(4), RoofKind::Flat, 1.0, 0.45)},
        {"flat 0.5 m wide", Make(Rectangle(0, 0, 10, 0.5), Free(4), RoofKind::Flat, 1.0, 0.45)},
        {"mansard", Make(Rectangle(0, 0, 18, 12.5), kRowHouse, RoofKind::Mansard, 1.0)},
        {"steep to the street",
         Make(Rectangle(0, 0, 18, 12.5), kRowHouse, RoofKind::SteepToStreet, 1.0)},
    };
    for (const RoofKind roof : kRoofs) {
        all.emplace_back(std::string("corner house, ") + CityGrammar::Detail::NameOf(roof),
                         Make(CornerHouseOutline(), kCornerHouseSides, roof, 0.9, 0.6));
    }
    for (const auto& [name, outline] : CorpusShapes()) {
        for (const RoofKind roof : kRoofs) {
            all.emplace_back(name + ", " + CityGrammar::Detail::NameOf(roof),
                             Make(outline, StreetFirst(outline.size()), roof, 0.9, 0.6));
        }
    }
    return all;
}

} // namespace ExampleBuildings
