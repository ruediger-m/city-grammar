// Says how long one call of FindWhatIsHere takes on a Layout of at least 5,000 Main Buildings: it
// lays the bent nets of tests/unit/Layout/EraNets.hpp, with the Lots and buildings of the three
// Eras, side by side in one Layout until it has that many, asks at 10,000 random points of it, and
// prints the time of one call on average and at most. Not a test: run it by hand, best with the
// preset `linux`, which builds with optimisation.
//
//     out/build/linux/tests/city-grammar-what-is-here-speed

#include "Basics/Hash.hpp"
#include "Geometry/Grid.hpp"
#include "Layout/Layout.hpp"
#include "Layout/WhatIsHere.hpp"
#include "Rules/RuleFile.hpp"
#include "unit/Layout/EraNets.hpp"

#include <CityGrammar/Executor.hpp>

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <format>
#include <iostream>
#include <optional>
#include <stdexcept>
#include <string>
#include <vector>

namespace {

using CityGrammar::Detail::GridPoint;
using CityGrammar::Detail::Layout;
using CityGrammar::Detail::MetresToGu;
using CityGrammar::Detail::Rings;

constexpr std::size_t kMainBuildings = 5'000;
constexpr std::uint64_t kPoints = 10'000;
// How far apart the nets lie, more than the 360 m of one.
constexpr double kSpacingM = 400.0;
constexpr std::int64_t kNetsInARow = 8;

void Move(GridPoint& point, const GridPoint& by) {
    point.mEast += by.mEast;
    point.mNorth += by.mNorth;
}

void Move(Rings& rings, const GridPoint& by) {
    for (auto& ring : rings) {
        for (GridPoint& point : ring) {
            Move(point, by);
        }
    }
}

// Adds `net`, moved by `by`, to `into`, with its indices shifted to follow those already there.
void Append(Layout& into, Layout net, const GridPoint& by) {
    const auto districts = static_cast<std::uint32_t>(into.mDistricts.size());
    const auto blocks = static_cast<std::uint32_t>(into.mBlocks.size());
    const auto lots = static_cast<std::uint32_t>(into.mLots.size());
    const auto footprints = static_cast<std::uint32_t>(into.mFootprints.size());
    const auto phases = static_cast<std::uint32_t>(into.mPhases.size());
    into.mPhases.insert(into.mPhases.end(), net.mPhases.begin(), net.mPhases.end());
    for (auto& district : net.mDistricts) {
        Move(district.mOutline, by);
        district.mPhase += phases;
        into.mDistricts.push_back(std::move(district));
    }
    for (auto& street : net.mStreets) {
        for (GridPoint& point : street.mCentreLine) {
            Move(point, by);
        }
        into.mStreets.push_back(std::move(street));
    }
    for (auto& block : net.mBlocks) {
        Move(block.mArea, by);
        block.mDistrict += districts;
        into.mBlocks.push_back(std::move(block));
    }
    for (auto& lot : net.mLots) {
        Move(lot.mArea, by);
        lot.mBlock += blocks;
        if (lot.mPartner) {
            *lot.mPartner += lots;
        }
        into.mLots.push_back(std::move(lot));
    }
    for (auto& footprint : net.mFootprints) {
        for (GridPoint& point : footprint.mOutline) {
            Move(point, by);
        }
        footprint.mLot += lots;
        if (footprint.mMainBuilding) {
            *footprint.mMainBuilding += footprints;
        }
        into.mFootprints.push_back(std::move(footprint));
    }
    for (auto& land : net.mOpenLand) {
        Move(land.mArea, by);
        land.mBlock += blocks;
        if (land.mLot) {
            *land.mLot += lots;
        }
        into.mOpenLand.push_back(std::move(land));
    }
}

std::size_t MainBuildings(const Layout& layout) {
    return static_cast<std::size_t>(
        std::ranges::count(layout.mFootprints, CityGrammar::Detail::BuildingPart::MainBuilding,
                           &CityGrammar::Detail::Footprint::mPart));
}

// Nets of the three Eras in turn, side by side, until there are kMainBuildings Main Buildings.
Layout Big() {
    std::vector<CityGrammar::Detail::RuleFile> files;
    for (const EraNets::EraKind& eraKind : EraNets::kEraKinds) {
        std::optional<CityGrammar::Detail::RuleFile> file =
            EraNets::Read(EraNets::ShippedText(eraKind.mEra));
        if (!file) {
            throw std::runtime_error(std::format("Can't read the Rule File of {}", eraKind.mEra));
        }
        files.push_back(std::move(*file));
    }
    CityGrammar::ThreadPool pool(4);
    Layout big;
    for (std::int64_t index = 0; MainBuildings(big) < kMainBuildings; ++index) {
        const auto era = static_cast<std::size_t>(index) % EraNets::kEraKinds.size();
        const std::uint64_t net = 1 + (static_cast<std::uint64_t>(index) / 3);
        std::optional<Layout> made = EraNets::Make(EraNets::kEraKinds[era], files[era], net, &pool);
        if (!made) {
            throw std::runtime_error(
                std::format("Can't build net {} of {}", net, EraNets::kEraKinds[era].mKind));
        }
        const std::int64_t column = index % kNetsInARow;
        const std::int64_t row = index / kNetsInARow;
        const GridPoint by{.mEast = MetresToGu(kSpacingM * static_cast<double>(column)),
                           .mNorth = MetresToGu(kSpacingM * static_cast<double>(row))};
        Append(big, std::move(*made), by);
    }
    return big;
}

} // namespace

int main() {
    try {
        const Layout layout = Big();
        std::int64_t eastGu = 0;
        std::int64_t northGu = 0;
        for (const auto& district : layout.mDistricts) {
            for (const GridPoint& point : district.mOutline.front()) {
                eastGu = std::max(eastGu, point.mEast);
                northGu = std::max(northGu, point.mNorth);
            }
        }
        std::size_t found = 0;
        double totalS = 0.0;
        double longestS = 0.0;
        for (std::uint64_t i = 0; i < kPoints; ++i) {
            const auto draw = [&](std::uint64_t axis, std::int64_t limitGu) {
                const std::uint64_t hash = CityGrammar::Detail::Hash(
                    EraNets::kSeed, CityGrammar::Detail::StreamId::Choice, i, axis);
                return static_cast<std::int64_t>(CityGrammar::Detail::ToUnitDouble(hash) *
                                                 static_cast<double>(limitGu));
            };
            const GridPoint point{.mEast = draw(0, eastGu), .mNorth = draw(1, northGu)};
            const auto start = std::chrono::steady_clock::now();
            const CityGrammar::Detail::WhatIsHere here =
                CityGrammar::Detail::FindWhatIsHere(layout, point);
            const auto end = std::chrono::steady_clock::now();
            const double elapsedS = std::chrono::duration<double>(end - start).count();
            totalS += elapsedS;
            longestS = std::max(longestS, elapsedS);
            found += here.mBuilding.has_value() ? 1U : 0U;
        }
        std::cout << std::format(
            "{} Main Buildings, {} Footprints, {} Lots, {} Blocks, {} streets: one call {:.3f} ms "
            "on average, {:.3f} ms at most; {} of {} points in a building\n",
            MainBuildings(layout), layout.mFootprints.size(), layout.mLots.size(),
            layout.mBlocks.size(), layout.mStreets.size(),
            1000.0 * totalS / static_cast<double>(kPoints), 1000.0 * longestS, found, kPoints);
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    } catch (...) {
        std::cerr << "Unknown error\n";
        return 1;
    }
}
