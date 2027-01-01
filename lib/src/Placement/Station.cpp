#include "Placement/Station.hpp"

#include "Basics/Assert.hpp"
#include "Facades/Station.hpp"
#include "Geometry/Grid.hpp"
#include "Geometry/Int128.hpp"
#include "Geometry/Rings.hpp"
#include "Growth/Directions.hpp"
#include "Growth/StationPlace.hpp"
#include "Layout/Layout.hpp"
#include "Placement/PlantTrees.hpp"
#include "Placement/TreePlanter.hpp"
#include "Rules/Facts.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <utility>
#include <vector>

namespace CityGrammar::Detail {

namespace {

// The frame of the place: along the railway and away from it, from its middle, in metres.
class PlaceFrame {
public:
    explicit PlaceFrame(const StationPlace& place)
        : mOrigin(ToMetres(place.mMiddle)), mAlong(place.mAlong), mAway(place.mAway) {}

    // The point `alongM` along the railway and `awayM` away from it, rounded to the grid.
    [[nodiscard]] GridPoint At(double alongM, double awayM) const noexcept {
        return ToGrid(Moved(Moved(mOrigin, mAlong, alongM), mAway, awayM));
    }

    // How far `point` lies away from the railway.
    [[nodiscard]] double AwayM(const GridPoint& point) const noexcept {
        const PointM at = ToMetres(point);
        return ((at.mEastM - mOrigin.mEastM) * mAway.mEast) +
               ((at.mNorthM - mOrigin.mNorthM) * mAway.mNorth);
    }

    // The rectangle from `fromAlongM` to `toAlongM` along the railway and from `nearM` to `farM`
    // away from it, as an area in canonical form.
    [[nodiscard]] Rings Rectangle(double fromAlongM, double toAlongM, double nearM,
                                  double farM) const {
        Ring ring{At(fromAlongM, nearM), At(toAlongM, nearM), At(toAlongM, farM),
                  At(fromAlongM, farM)};
        // Away is a quarter turn counter-clockwise from along, so this runs counter-clockwise;
        // turned round should a place ever say otherwise.
        if (TwiceSignedArea(ring).Sign() < 0) {
            std::ranges::reverse(ring);
        }
        Rings area{std::move(ring)};
        MakeCanonicalArea(area);
        return area;
    }

private:
    PointM mOrigin;
    Direction mAlong;
    Direction mAway;
};

// The station's building on Lot `lot`, of `place`, and which of its edges is the front.
std::pair<Footprint, std::uint32_t> StationFootprint(const StationPlace& place, std::uint32_t lot) {
    Rings outline{place.mBuilding};
    MakeCanonical(outline);
    CITY_GRAMMAR_ASSERT(outline.size() == 1 && outline.front().size() == place.mBuilding.size(),
                        "The building of a station has four corners");
    Footprint building{.mLot = lot,
                       .mOutline = std::move(outline.front()),
                       .mStoreys = static_cast<std::int32_t>(kStationStoreys),
                       .mEavesHeightGu =
                           MetresToGu(kStationBaseM + kStationGroundFloorM + kStationStoreyM),
                       .mRoofType = RoofType::Hipped,
                       .mPart = BuildingPart::MainBuilding,
                       .mRoofPitch = kStationSlope,
                       .mBaseHeightGu = MetresToGu(kStationBaseM),
                       .mGroundFloorHeightGu = MetresToGu(kStationGroundFloorM),
                       .mStoreyHeightGu = MetresToGu(kStationStoreyM)};
    const std::size_t corners = building.mOutline.size();
    std::uint32_t front = 0;
    for (std::size_t i = 0; i < corners; ++i) {
        if (building.mOutline[i] == place.mFront[0] &&
            building.mOutline[(i + 1) % corners] == place.mFront[1]) {
            front = static_cast<std::uint32_t>(i);
        }
    }
    CITY_GRAMMAR_ASSERT(building.mOutline[front] == place.mFront[0],
                        "The front of a station is an edge of its building");
    building.mSharedWalls.assign(corners, false);
    building.mFaces.assign(corners, WallFace::Courtyard);
    building.mFaces[front] = WallFace::Street;
    building.mNeighbourEavesGu.assign(corners, std::nullopt);
    return {std::move(building), front};
}

} // namespace

void TakeOverStation(Layout& layout, const StationPlace& place, StationSquare square,
                     std::uint32_t district, std::uint64_t seed) {
    CITY_GRAMMAR_ASSERT(district < layout.mDistricts.size(), "The station's District exists");
    if (layout.mStation.has_value()) {
        return;
    }
    const PlaceFrame frame(place);
    const bool large = square == StationSquare::Large;
    const auto block = static_cast<std::uint32_t>(layout.mBlocks.size());
    const auto lot = static_cast<std::uint32_t>(layout.mLots.size());
    layout.mBlocks.push_back(
        {.mDistrict = district, .mArea = place.mSquare, .mAmenity = AmenityKind::Station});
    layout.mLots.push_back(
        {.mBlock = block, .mArea = place.mSquare, .mAmenity = AmenityKind::Station});
    auto [building, front] = StationFootprint(place, lot);
    // The greens begin in front of the building, which lies further from the railway where its land
    // comes nearer behind it.
    const double frontM = std::max(frame.AwayM(place.mFront[0]), frame.AwayM(place.mFront[1]));
    layout.mFootprints.push_back(std::move(building));

    if (large) {
        const double nearM = std::max(kStationGreenNearM, frontM + kStationGreenBeforeBuildingM);
        for (const auto& [fromM, toM] : {std::pair(-kStationGreenToM, -kStationGreenFromM),
                                         std::pair(kStationGreenFromM, kStationGreenToM)}) {
            layout.mOpenLand.push_back(
                {.mKind = OpenLandKind::Green,
                 .mBlock = block,
                 .mLot = lot,
                 .mArea = frame.Rectangle(fromM, toM, nearM, kStationGreenFarM)});
        }
    }

    const std::span<const double> rowM =
        large ? std::span<const double>(kLargeStationTreesM) : kSmallStationTreesM;
    const double depthM = large ? kLargeStationSquareDepthM : kSmallStationSquareDepthM;
    std::vector<double> alongM;
    for (auto distance = rowM.rbegin(); distance != rowM.rend(); ++distance) {
        alongM.push_back(-*distance);
    }
    alongM.insert(alongM.end(), rowM.begin(), rowM.end());
    const TreeObstacles obstacles(layout, Rings{});
    const TreePlanter planter(seed, TreeSite::Station, block, obstacles);
    for (std::size_t tree = 0; tree < alongM.size(); ++tree) {
        planter.Plant(layout.mTrees, tree, frame.At(alongM[tree], depthM - kStationTreesInsideM),
                      place.mSquare, MetresToGu(kStationTreeFromEdgeM),
                      MetresToGu(kStationTreeFromBuildingM));
    }

    layout.mStation = Station{.mLot = lot, .mFront = front, .mMiddle = place.mMiddle};
}

} // namespace CityGrammar::Detail
