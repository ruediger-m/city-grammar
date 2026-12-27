#include "Roofs/RoofProfiles.hpp"

#include "Roofs/StraightSkeleton.hpp"

#include <span>
#include <vector>

namespace CityGrammar::Detail {

std::vector<EdgeProfile> MansardProfiles(std::span<const EdgeSide> sides) {
    std::vector<EdgeProfile> profiles;
    profiles.reserve(sides.size());
    for (const EdgeSide side : sides) {
        profiles.push_back(side == EdgeSide::SharedWall ? kWallFace : kMansardFace);
    }
    return profiles;
}

std::vector<EdgeProfile> SteepToStreetProfiles(std::span<const EdgeSide> sides) {
    std::vector<EdgeProfile> profiles;
    profiles.reserve(sides.size());
    for (const EdgeSide side : sides) {
        switch (side) {
        case EdgeSide::Street:
            profiles.push_back(kSteepStreetFace);
            break;
        case EdgeSide::SharedWall:
            profiles.push_back(kWallFace);
            break;
        case EdgeSide::Other:
            profiles.push_back(kSteepBackFace);
            break;
        }
    }
    return profiles;
}

} // namespace CityGrammar::Detail
