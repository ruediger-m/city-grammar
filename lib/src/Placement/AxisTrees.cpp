#include "Placement/AxisTrees.hpp"

#include "Basics/Assert.hpp"
#include "Basics/Logging.hpp"
#include "Geometry/Grid.hpp"
#include "Growth/Directions.hpp"
#include "Layout/Layout.hpp"
#include "Layout/StreetLand.hpp"
#include "Placement/PlantTrees.hpp"
#include "Placement/TreePlanter.hpp"

#include <CityGrammar/Log.hpp>

#include <cstddef>
#include <cstdint>
#include <optional>
#include <vector>

namespace CityGrammar::Detail {

std::vector<GridPoint> AxisTreePlaces(const Path& centreLine) {
    CITY_GRAMMAR_ASSERT(centreLine.size() >= 2, "a centre line has two points");
    std::vector<GridPoint> places;
    double startM = 0.0;
    // The number of the next distance along the line, from 0 at kAxisTreeFirstM.
    std::size_t step = 0;
    const auto atM = [&step] {
        return kAxisTreeFirstM + (static_cast<double>(step) * kAxisTreeStepM);
    };
    for (std::size_t i = 0; i + 1 < centreLine.size(); ++i) {
        const PointM from = ToMetres(centreLine[i]);
        const PointM to = ToMetres(centreLine[i + 1]);
        const double lengthM = DistanceBetweenM(from, to);
        const Direction along = DirectionFrom(from, to);
        const Direction left = LeftOf(along);
        for (; atM() < startM + lengthM; ++step) {
            const PointM onLine = Moved(from, along, atM() - startM);
            for (const double asideM : kAxisTreeRowsM) {
                places.push_back(ToGrid(Moved(onLine, left, asideM)));
            }
        }
        startM += lengthM;
    }
    return places;
}

void PlantAxisTrees(Layout& layout, std::uint32_t district, std::uint64_t seed, LogSink* logSink) {
    CITY_GRAMMAR_ASSERT(district < layout.mDistricts.size(), "the District exists");
    const Rings& land = layout.mDistricts[district].mOutline;
    const std::int64_t fromBuildingGu = MetresToGu(kAxisTreeFromBuildingM);
    std::vector<Tree> trees;
    for (std::size_t s = 0; s < layout.mStreets.size(); ++s) {
        const Street& axis = layout.mStreets[s];
        if (!axis.mIsGreenAxis) {
            continue;
        }
        std::vector<Street> others;
        for (std::size_t o = 0; o < layout.mStreets.size(); ++o) {
            if (o != s) {
                others.push_back(layout.mStreets[o]);
            }
        }
        std::optional<Rings> streetLand = StreetLand(others);
        if (!streetLand.has_value()) {
            Log(logSink, LogLevel::Error, LogSource::Settlement,
                "The land of the streets could not be worked out, so the green axis {} gets no "
                "trees in District {}.",
                s, district);
            continue;
        }
        for (const CornerLand& corner : layout.mCornerLand) {
            streetLand->insert(streetLand->end(), corner.mArea.begin(), corner.mArea.end());
        }
        const TreeObstacles obstacles(layout, std::move(*streetLand));
        const TreePlanter planter(seed, TreeSite::GreenAxis, static_cast<std::uint32_t>(s),
                                  obstacles);
        const std::vector<GridPoint> places = AxisTreePlaces(axis.mCentreLine);
        for (std::size_t tree = 0; tree < places.size(); ++tree) {
            planter.Plant(trees, tree, places[tree], land, 0, fromBuildingGu);
        }
    }
    layout.mTrees.insert(layout.mTrees.end(), trees.begin(), trees.end());
}

} // namespace CityGrammar::Detail
