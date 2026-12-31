#include "Buildings/BuildingMesh.hpp"
#include "Facades/Facade.hpp"
#include "Geometry/Grid.hpp"
#include "Layout/Layout.hpp"
#include "Objects/BuildingObjects.hpp"
#include "Objects/PartsOfBuildings.hpp"
#include "Rules/Facts.hpp"
#include "Settlement/SettlementAccess.hpp"
#include "fakes/FakeExecutors.hpp"
#include "unit/Objects/PartChecks.hpp"

#include <CityGrammar/Executor.hpp>
#include <CityGrammar/Result.hpp>
#include <CityGrammar/RuleFiles.hpp>
#include <CityGrammar/Settlement.hpp>
#include <CityGrammar/SettlementSettings.hpp>

#include <gtest/gtest.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <ios>
#include <map>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

// The parts of buildings of whole Settlements of the Rule Files that ship: a village of 150 and a
// grown and a planned old town centre of 130, each in every level of detail.

using CityGrammar::Result;
using CityGrammar::Settlement;
using CityGrammar::ThreadPool;
using CityGrammar::Detail::BuildingObject;
using CityGrammar::Detail::BuildingOfTriangle;
using CityGrammar::Detail::BuildingTriangles;
using CityGrammar::Detail::FacadePart;
using CityGrammar::Detail::Layout;
using CityGrammar::Detail::LevelOfDetail;
using CityGrammar::Detail::MakePartsOfBuildings;
using CityGrammar::Detail::MeshPoint;
using CityGrammar::Detail::PartOfBuildings;
using CityGrammar::Detail::SettlementAccess;
using CityGrammar::Detail::TrianglesOfBuilding;
using CityGrammar::Testing::ShuffledExecutor;

namespace {

constexpr std::array kLevels = {LevelOfDetail::Full, LevelOfDetail::Simpler,
                                LevelOfDetail::WallsAndRoofs};

// One of the Settlements: its District Kind and the Main Buildings it asks for.
struct Case {
    std::string_view mDistrictKind;
    std::int64_t mMainBuildings = 0;
};

constexpr std::array<Case, 3> kCases = {
    Case{.mDistrictKind = "village", .mMainBuildings = 150},
    Case{.mDistrictKind = "grown_town", .mMainBuildings = 130},
    Case{.mDistrictKind = "planned_town", .mMainBuildings = 130}};

// The Settlement of `theCase`, with the seed 1 and the Rule Files that ship.
const Settlement& SettlementOf(const Case& theCase) {
    static std::map<std::string_view, Settlement> sMade;
    const auto found = sMade.find(theCase.mDistrictKind);
    if (found != sMade.end()) {
        return found->second;
    }
    std::vector<std::string_view> texts;
    for (const CityGrammar::BuiltInRuleFile& file : CityGrammar::BuiltInRuleFiles()) {
        texts.push_back(file.mText);
    }
    const CityGrammar::SettlementSettings settings{
        .mSeed = 1,
        .mBorough = false,
        .mRegion = CityGrammar::Region::CentreAndSouth,
        .mPhases = {
            CityGrammar::PhaseSettings{.mEra = "Pre-industrial",
                                       .mMainBuildings = theCase.mMainBuildings,
                                       .mDistrictKind = std::string(theCase.mDistrictKind)}}};
    ThreadPool pool(4);
    Result<Settlement> settlement = CityGrammar::MakeSettlement(settings, texts, &pool, nullptr);
    if (!settlement.has_value()) {
        ADD_FAILURE() << settlement.error().mMessage;
        std::abort();
    }
    return sMade.emplace(theCase.mDistrictKind, std::move(settlement).value()).first->second;
}

// The objects of `settlement` in `detail`.
std::vector<BuildingObject> ObjectsOf(const Settlement& settlement, LevelOfDetail detail,
                                      CityGrammar::Executor* executor) {
    const CityGrammar::Detail::SettlementOrigin& origin = SettlementAccess::OriginOf(settlement);
    Result<std::vector<BuildingObject>> objects =
        CityGrammar::Detail::MakeBuildingObjects(SettlementAccess::LayoutOf(settlement),
                                                 {.mFiles = origin.mRuleFiles,
                                                  .mSeed = origin.mSettings.mSeed,
                                                  .mRegion = origin.mSettings.mRegion,
                                                  .mDetail = detail},
                                                 executor, nullptr);
    EXPECT_TRUE(objects.has_value());
    return objects.has_value() ? std::move(objects).value() : std::vector<BuildingObject>{};
}

TEST(SettlementParts, HoldEveryTriangleOfEveryObjectOnceWithItsColourBuildingAndPlace) {
    ThreadPool pool(4);
    PartChecks::Checked checked;
    std::size_t parts = 0;
    for (const Case& theCase : kCases) {
        const Settlement& settlement = SettlementOf(theCase);
        const Layout& layout = SettlementAccess::LayoutOf(settlement);
        for (const LevelOfDetail detail : kLevels) {
            SCOPED_TRACE(std::string(theCase.mDistrictKind) + ", level " +
                         std::to_string(static_cast<int>(detail)));
            const std::vector<BuildingObject> objects = ObjectsOf(settlement, detail, &pool);
            ASSERT_FALSE(objects.empty());
            const Result<std::vector<PartOfBuildings>> made =
                MakePartsOfBuildings(layout, objects, &pool);
            ASSERT_TRUE(made.has_value());
            EXPECT_EQ(PartChecks::FaultOf(layout, objects, *made, checked), "");
            parts += made->size();
        }
    }
    // The checks ran, on most triangles.
    EXPECT_GT(parts, 9U * 4U);
    EXPECT_GT(checked.mTriangles, 300'000U);
    EXPECT_GT(checked.mFaces, checked.mTriangles * 9 / 10);
}

TEST(SettlementParts, FindTheBuildingOfEachTriangleAndTheTrianglesOfEachBuildingAlike) {
    ThreadPool pool(4);
    std::size_t checked = 0;
    for (const Case& theCase : kCases) {
        const Settlement& settlement = SettlementOf(theCase);
        const std::vector<BuildingObject> objects =
            ObjectsOf(settlement, LevelOfDetail::Full, &pool);
        const Result<std::vector<PartOfBuildings>> parts =
            MakePartsOfBuildings(SettlementAccess::LayoutOf(settlement), objects, &pool);
        ASSERT_TRUE(parts.has_value());
        for (const PartOfBuildings& part : *parts) {
            std::map<std::uint32_t, std::vector<bool>> marked;
            for (const BuildingTriangles& run : part.mRuns) {
                if (marked.contains(run.mBuilding)) {
                    continue;
                }
                std::vector<bool>& mine = marked[run.mBuilding];
                mine.assign(part.mMesh.mTriangles.size(), false);
                for (const BuildingTriangles& range : TrianglesOfBuilding(part, run.mBuilding)) {
                    EXPECT_EQ(range.mBuilding, run.mBuilding);
                    for (std::size_t t = range.mFirstTriangle;
                         t < range.mFirstTriangle + range.mTriangleCount; ++t) {
                        mine[t] = true;
                    }
                }
            }
            for (std::size_t t = 0; t < part.mMesh.mTriangles.size(); ++t) {
                const std::uint32_t building = BuildingOfTriangle(part, t);
                for (const auto& [other, mine] : marked) {
                    EXPECT_EQ(mine[t], other == building) << t;
                }
                ++checked;
            }
        }
    }
    EXPECT_GT(checked, 100'000U);
}

// A word of `hash` after `value`, by FNV-1a over its 8 bytes.
void Mix(std::uint64_t& hash, std::uint64_t value) {
    for (int byte = 0; byte < 8; ++byte) {
        hash ^= (value >> (8 * byte)) & 0xFFU;
        hash *= 0x100000001B3U;
    }
}

// What the parts are made of, but the positions and normals: what the Layout and the number of
// each object's triangles decide, exactly.
std::uint64_t HashOf(const std::vector<PartOfBuildings>& parts) {
    std::uint64_t hash = 0xCBF29CE484222325U;
    for (const PartOfBuildings& part : parts) {
        Mix(hash, part.mDistrict);
        Mix(hash, static_cast<std::uint64_t>(part.mSquareEast));
        Mix(hash, static_cast<std::uint64_t>(part.mSquareNorth));
        Mix(hash, part.mMesh.mPoints.size());
        for (const FacadePart& one : part.mMesh.mParts) {
            Mix(hash, one.mColour);
            Mix(hash, one.mFirstPoint);
            Mix(hash, one.mPointCount);
            Mix(hash, one.mFirstTriangle);
            Mix(hash, one.mTriangleCount);
        }
        for (const std::array<std::uint32_t, 3>& triangle : part.mMesh.mTriangles) {
            for (const std::uint32_t index : triangle) {
                Mix(hash, index);
            }
        }
        for (const BuildingTriangles& run : part.mRuns) {
            Mix(hash, run.mBuilding);
            Mix(hash, run.mFirstTriangle);
            Mix(hash, run.mTriangleCount);
        }
    }
    return hash;
}

// Whether `a` and `b` are the same, byte for byte.
bool SameBytes(const std::vector<PartOfBuildings>& a, const std::vector<PartOfBuildings>& b) {
    if (a.size() != b.size() || HashOf(a) != HashOf(b)) {
        return false;
    }
    for (std::size_t i = 0; i < a.size(); ++i) {
        const std::vector<MeshPoint>& one = a[i].mMesh.mPoints;
        const std::vector<MeshPoint>& other = b[i].mMesh.mPoints;
        if (a[i].mZero != b[i].mZero || one.size() != other.size() ||
            std::memcmp(one.data(), other.data(), one.size() * sizeof(MeshPoint)) != 0) {
            return false;
        }
    }
    return true;
}

TEST(SettlementParts, AreTheSameOnOneThreadAndOnSeveralAndOnEverySystem) {
    const Settlement& settlement = SettlementOf(kCases[0]);
    const Layout& layout = SettlementAccess::LayoutOf(settlement);
    ThreadPool pool(8);
    const std::vector<BuildingObject> objects = ObjectsOf(settlement, LevelOfDetail::Full, &pool);
    const Result<std::vector<PartOfBuildings>> alone =
        MakePartsOfBuildings(layout, objects, nullptr);
    const Result<std::vector<PartOfBuildings>> several =
        MakePartsOfBuildings(layout, objects, &pool);
    ShuffledExecutor shuffled;
    const Result<std::vector<PartOfBuildings>> inAnyOrder =
        MakePartsOfBuildings(layout, objects, &shuffled);
    ASSERT_TRUE(alone.has_value() && several.has_value() && inAnyOrder.has_value());
    EXPECT_TRUE(SameBytes(*alone, *several));
    EXPECT_TRUE(SameBytes(*alone, *inAnyOrder));
    // Pinned on Linux; Debug and Release, and Windows, must give the same. Positions are left out,
    // because meshes only have to match to about a millimetre on every system (ADR 0001).
    EXPECT_EQ(HashOf(*alone), 0xDC43ED364B7E1579U) << std::hex << HashOf(*alone);
}

} // namespace
