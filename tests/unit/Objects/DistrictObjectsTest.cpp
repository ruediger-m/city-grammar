#include "Facades/BuildingAdditions.hpp"
#include "Facades/Facade.hpp"
#include "Layout/Layout.hpp"
#include "Objects/BuildingObjects.hpp"
#include "Rules/RuleFile.hpp"
#include "fakes/RecordingLogSink.hpp"
#include "unit/Facades/FacadeChecks.hpp"
#include "unit/Objects/ObjectChecks.hpp"
#include "unit/Objects/WholeDistricts.hpp"

#include <CityGrammar/Executor.hpp>
#include <CityGrammar/Result.hpp>

#include <gtest/gtest.h>

#include <algorithm>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

// The buildings of whole Districts of the Rule Files that ship in 3D: bent nets 1 to 5 of each
// District Kind that has Lots, made by MakeBuildingObjects in every level.

using CityGrammar::Result;
using CityGrammar::ThreadPool;
using CityGrammar::Detail::BuildingObject;
using CityGrammar::Detail::Layout;
using CityGrammar::Detail::LevelOfDetail;
using CityGrammar::Detail::RuleFile;
using CityGrammar::Testing::RecordingLogSink;
using ObjectChecks::Objects;

namespace {

constexpr std::array kLevels = {LevelOfDetail::Full, LevelOfDetail::Simpler,
                                LevelOfDetail::WallsAndRoofs};

// The shipped Rule File of the Era of `kind`.
std::optional<RuleFile> FileOf(std::string_view kind) {
    const std::optional<std::string_view> era = WholeDistricts::EraOf(kind);
    return era.has_value() ? WholeDistricts::ShippedFile(*era) : std::nullopt;
}

// How far any point of a building may lie from its outline, seen from above, in metres: eaves end
// at most kMostMitreReach times as far from a corner as they are wide, and the slab of a balcony
// reaches kSlabDepthM out of its wall.
constexpr double kMostReachM =
    std::max(CityGrammar::Detail::kMostMitreReach * ObjectChecks::kWidestShippedEavesM,
             CityGrammar::Detail::kSlabDepthM);

// Checks nets 1 to 5 as Districts of `kind`: every Footprint is in exactly one object, the Main
// Building first, or alone when it belongs to none; in every level, each building has only good
// triangles and reaches at most kMostReachM from its outline; in the levels Full and Simpler the
// eaves have no hole at a corner with edges of a grid unit or two, as CornerFaultOf checks, at
// `leastCorners` such corners or more in all: the District Kinds that give none have none, and no
// short edge loses its eaves, as EdgeFaultOf checks, at `leastEdges` such edges or more in all; in
// the level WallsAndRoofs each is closed from outside, and its walls stand on its outline to 1 cm
// once its zero point and turn are taken back.
void CheckNets(std::string_view kind, std::size_t leastCorners = 0, std::size_t leastEdges = 0) {
    const std::optional<RuleFile> file = FileOf(kind);
    ASSERT_TRUE(file.has_value());
    ThreadPool pool(4);
    std::size_t checked = 0;
    std::size_t corners = 0;
    std::size_t edges = 0;
    for (std::uint64_t net = 1; net <= 5; ++net) {
        const std::optional<Layout> layout = WholeDistricts::Built(kind, net, *file, &pool);
        ASSERT_TRUE(layout.has_value()) << kind << ", net " << net;
        for (const LevelOfDetail detail : kLevels) {
            const Result<std::vector<BuildingObject>> objects =
                Objects(*layout, std::span(&*file, 1), detail, &pool);
            ASSERT_TRUE(objects.has_value()) << objects.error().mMessage;
            std::vector<int> times(layout->mFootprints.size(), 0);
            for (const BuildingObject& object : *objects) {
                ASSERT_FALSE(object.mFootprints.empty());
                // Or a building that belongs to no Main Building, alone.
                const CityGrammar::Detail::Footprint& first =
                    layout->mFootprints[object.mFootprints.front()];
                EXPECT_TRUE(first.mPart == CityGrammar::Detail::BuildingPart::MainBuilding ||
                            (object.mFootprints.size() == 1 && !first.mMainBuilding.has_value()))
                    << kind << ", net " << net << ", building " << object.mFootprints.front();
                for (const std::uint32_t footprint : object.mFootprints) {
                    ++times.at(footprint);
                }
                EXPECT_EQ(FacadeChecks::FaultOf(object.mMesh), "")
                    << kind << ", net " << net << ", building " << object.mFootprints.front();
                EXPECT_EQ(ObjectChecks::ReachFaultOf(*layout, object, kMostReachM), "")
                    << kind << ", net " << net << ", building " << object.mFootprints.front();
                if (detail != LevelOfDetail::WallsAndRoofs) {
                    EXPECT_EQ(ObjectChecks::CornerFaultOf(*layout, object, corners), "")
                        << kind << ", net " << net << ", building " << object.mFootprints.front();
                    EXPECT_EQ(ObjectChecks::EdgeFaultOf(*layout, object, edges), "")
                        << kind << ", net " << net << ", building " << object.mFootprints.front();
                }
                if (detail == LevelOfDetail::WallsAndRoofs) {
                    EXPECT_EQ(ObjectChecks::ClosedFaultOf(object.mMesh), "")
                        << kind << ", net " << net << ", building " << object.mFootprints.front();
                    EXPECT_EQ(ObjectChecks::WallsFaultOf(*layout, object, 0.01), "")
                        << kind << ", net " << net;
                    ++checked;
                }
            }
            for (std::size_t i = 0; i < times.size(); ++i) {
                EXPECT_EQ(times[i], 1) << kind << ", net " << net << ", Footprint " << i;
            }
        }
    }
    EXPECT_GT(checked, 100U);
    EXPECT_GE(corners, leastCorners);
    EXPECT_GE(edges, leastEdges);
}

} // namespace

TEST(DistrictObjects, MakesEveryBuildingOfVillagesClosed) {
    CheckNets("village", 0, 10);
}

// Grown towns have the most gabled houses of 5 to 8 corners with edges that are almost parallel,
// where eaves could end far from their corner or cut a triangle that rounding turns over in the
// levels Full and Simpler, such as Footprint 150 of net 3, or lose the eaves of a short edge, such
// as Footprint 289 of net 4.
TEST(DistrictObjects, GrownTownEavesHaveOnlyGoodTriangles) {
    CheckNets("grown_town", 500, 1000);
}

TEST(DistrictObjects, MakesEveryBuildingOfTenementsClosed) {
    CheckNets("tenements", 100, 20);
}

TEST(DistrictObjects, MakesEveryBuildingOfRowsClosed) {
    CheckNets("rows", 1, 300);
}

TEST(DistrictObjects, MakesEveryBuildingOfVillasClosed) {
    CheckNets("villas");
}

TEST(DistrictObjects, MakesEveryBuildingOfApartmentsClosed) {
    CheckNets("apartments");
}

TEST(DistrictObjects, MakesEveryBuildingOfTheInnerCityClosed) {
    CheckNets("inner_city");
}

TEST(DistrictObjects, GivesTheSameObjectsWithOneAndEightThreads) {
    for (const std::string_view kind : {"grown_town", "tenements"}) {
        const std::optional<RuleFile> file = FileOf(kind);
        ASSERT_TRUE(file.has_value());
        ThreadPool one(1);
        ThreadPool eight(8);
        const std::optional<Layout> layout = WholeDistricts::Built(kind, 2, *file, &eight);
        ASSERT_TRUE(layout.has_value());
        const Result<std::vector<BuildingObject>> first =
            Objects(*layout, std::span(&*file, 1), LevelOfDetail::Full, &one);
        const Result<std::vector<BuildingObject>> second =
            Objects(*layout, std::span(&*file, 1), LevelOfDetail::Full, &eight);
        ASSERT_TRUE(first.has_value());
        ASSERT_TRUE(second.has_value());
        ASSERT_EQ(first->size(), second->size());
        for (std::size_t i = 0; i < first->size(); ++i) {
            const BuildingObject& a = (*first)[i];
            const BuildingObject& b = (*second)[i];
            EXPECT_EQ(a.mFootprints, b.mFootprints);
            EXPECT_EQ(a.mZero, b.mZero);
            EXPECT_EQ(a.mFacing.mEast, b.mFacing.mEast);
            EXPECT_EQ(a.mFacing.mNorth, b.mFacing.mNorth);
            EXPECT_EQ(FacadeChecks::Distance(a.mMesh, b.mMesh), 0.0) << kind << ", object " << i;
        }
    }
}

TEST(DistrictObjects, LogsHowManyRoofsWereSimplerOnlyWhenSomeWere) {
    for (const auto& [kind, net] : {std::pair{std::string_view("grown_town"), std::uint64_t{1}},
                                    std::pair{std::string_view("villas"), std::uint64_t{1}}}) {
        const std::optional<RuleFile> file = FileOf(kind);
        ASSERT_TRUE(file.has_value());
        const std::optional<Layout> layout = WholeDistricts::Built(kind, net, *file, nullptr);
        ASSERT_TRUE(layout.has_value());
        RecordingLogSink sink;
        ASSERT_TRUE(
            Objects(*layout, std::span(&*file, 1), LevelOfDetail::WallsAndRoofs, nullptr, &sink)
                .has_value());
        // grown_town on net 1 has 2 simpler roofs, villas none: see the pull request's numbers.
        if (kind == "grown_town") {
            ASSERT_EQ(sink.Records().size(), 1U);
            EXPECT_EQ(sink.Records()[0].mMessage.substr(0, 2), "2 ");
        } else {
            EXPECT_TRUE(sink.Records().empty());
        }
    }
}

// After an edit, MakeBuildings takes over the buildings of the Districts that didn't change, so the
// line about simpler roofs counts only those of the Districts it is asked to make (#385).
TEST(DistrictObjects, MakesAndCountsOnlyTheBuildingsOfTheDistrictsItIsAskedFor) {
    const std::optional<RuleFile> file = FileOf("grown_town");
    ASSERT_TRUE(file.has_value());
    const std::optional<Layout> layout = WholeDistricts::Built("grown_town", 1, *file, nullptr);
    ASSERT_TRUE(layout.has_value());
    const Result<std::vector<BuildingObject>> all =
        Objects(*layout, std::span(&*file, 1), LevelOfDetail::WallsAndRoofs);
    ASSERT_TRUE(all.has_value());
    ASSERT_FALSE(all->empty());
    for (const bool make : {true, false}) {
        SCOPED_TRACE(make);
        const std::vector<bool> districts(layout->mDistricts.size(), make);
        RecordingLogSink sink;
        const Result<std::vector<BuildingObject>> made =
            Objects(*layout, std::span(&*file, 1), LevelOfDetail::WallsAndRoofs, nullptr, &sink,
                    WholeDistricts::kSeed, &districts);
        ASSERT_TRUE(made.has_value());
        if (make) {
            // All of them, as without flags: 2 simpler roofs, as in
            // LogsHowManyRoofsWereSimplerOnlyWhenSomeWere.
            ASSERT_EQ(made->size(), all->size());
            for (std::size_t i = 0; i < all->size(); ++i) {
                EXPECT_EQ((*made)[i].mFootprints, (*all)[i].mFootprints);
            }
            ASSERT_EQ(sink.Records().size(), 1U);
            EXPECT_EQ(sink.Records()[0].mMessage.substr(0, 2), "2 ");
        } else {
            EXPECT_TRUE(made->empty());
            EXPECT_TRUE(sink.Records().empty());
        }
    }
}

TEST(DistrictObjects, NamesADistrictWhoseEraOrDistrictKindNoFileHas) {
    const std::optional<RuleFile> file = FileOf("tenements");
    ASSERT_TRUE(file.has_value());
    std::optional<Layout> layout = WholeDistricts::Built("tenements", 1, *file, nullptr);
    ASSERT_TRUE(layout.has_value());
    ASSERT_FALSE(layout->mFootprints.empty());
    const RuleFile other = *FileOf("village");
    const Result<std::vector<BuildingObject>> noEra =
        Objects(*layout, std::span(&other, 1), LevelOfDetail::WallsAndRoofs);
    ASSERT_FALSE(noEra.has_value());
    EXPECT_EQ(noEra.error().mCode, CityGrammar::ErrorCode::OutOfRange);
    EXPECT_NE(noEra.error().mMessage.find("Gründerzeit"), std::string::npos)
        << noEra.error().mMessage;
    layout->mDistricts[0].mDistrictKind = "harbour";
    const Result<std::vector<BuildingObject>> noKind =
        Objects(*layout, std::span(&*file, 1), LevelOfDetail::WallsAndRoofs);
    ASSERT_FALSE(noKind.has_value());
    EXPECT_EQ(noKind.error().mCode, CityGrammar::ErrorCode::OutOfRange);
    EXPECT_NE(noKind.error().mMessage.find("harbour"), std::string::npos)
        << noKind.error().mMessage;
}

TEST(DistrictObjects, StopsWhenTheFlagIsSet) {
    const std::optional<RuleFile> file = FileOf("village");
    ASSERT_TRUE(file.has_value());
    const std::optional<Layout> layout = WholeDistricts::Built("village", 1, *file, nullptr);
    ASSERT_TRUE(layout.has_value());
    ASSERT_FALSE(layout->mFootprints.empty());
    const std::atomic<bool> stop = true;
    const Result<std::vector<BuildingObject>> objects =
        CityGrammar::Detail::MakeBuildingObjects(*layout,
                                                 {.mFiles = std::span(&*file, 1),
                                                  .mSeed = WholeDistricts::kSeed,
                                                  .mRegion = CityGrammar::Region::North,
                                                  .mDetail = LevelOfDetail::WallsAndRoofs},
                                                 nullptr, nullptr, &stop);
    ASSERT_FALSE(objects.has_value());
    EXPECT_EQ(objects.error().mCode, CityGrammar::ErrorCode::Stopped);
}
