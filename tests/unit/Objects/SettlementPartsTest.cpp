#include "Buildings/BuildingMesh.hpp"
#include "Facades/Facade.hpp"
#include "Geometry/Grid.hpp"
#include "Layout/Layout.hpp"
#include "Objects/BuildingObjects.hpp"
#include "Objects/PartsOfBuildings.hpp"
#include "Rules/Facts.hpp"
#include "Settlement/SettlementAccess.hpp"
#include "fakes/FakeExecutors.hpp"
#include "unit/Objects/WholeDistricts.hpp"
#include "unit/SpaceVectors.hpp"

#include <CityGrammar/Executor.hpp>
#include <CityGrammar/Result.hpp>
#include <CityGrammar/RuleFiles.hpp>
#include <CityGrammar/Settlement.hpp>
#include <CityGrammar/SettlementSettings.hpp>

#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <ios>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <tuple>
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
using CityGrammar::Detail::GridPoint;
using CityGrammar::Detail::GuToMetres;
using CityGrammar::Detail::kMostPartBytes;
using CityGrammar::Detail::Layout;
using CityGrammar::Detail::LevelOfDetail;
using CityGrammar::Detail::MakePartsOfBuildings;
using CityGrammar::Detail::MeshPoint;
using CityGrammar::Detail::MetresToGu;
using CityGrammar::Detail::PartBytesOf;
using CityGrammar::Detail::PartOfBuildings;
using CityGrammar::Detail::SettlementAccess;
using CityGrammar::Detail::TrianglesOfBuilding;
using CityGrammar::Testing::ShuffledExecutor;
using SpaceVectors::CrossOf;
using SpaceVectors::DotOf;
using SpaceVectors::Minus;
using SpaceVectors::Space;
using SpaceVectors::SpaceOf;

namespace {

constexpr std::array kLevels = {LevelOfDetail::Full, LevelOfDetail::Simpler,
                                LevelOfDetail::WallsAndRoofs};

// How far a point of a part may lie from the object's own, turned and moved, in metres.
constexpr double kMostApartM = 0.001;
// How far the length of a normal may be from 1, and a turned normal from the object's.
constexpr double kNormalTolerance = 1e-5;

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

// A point of `part`, or with `direction` a direction, in metres from the grid's origin.
Space InPlace(const PartOfBuildings& part, const std::array<float, 3>& position,
              bool direction = false) {
    const Space space = SpaceOf(position);
    if (direction) {
        return space;
    }
    return {GuToMetres(part.mZero.mEast) + space[0], space[1],
            -GuToMetres(part.mZero.mNorth) + space[2]};
}

double LengthOf(const Space& vector) {
    return std::sqrt(DotOf(vector, vector));
}

// The colour of triangle `triangle` of `parts`, from the FacadePart that holds it.
std::optional<std::size_t> ColourOf(const std::vector<FacadePart>& parts, std::size_t triangle) {
    for (const FacadePart& one : parts) {
        if (triangle >= one.mFirstTriangle && triangle < one.mFirstTriangle + one.mTriangleCount) {
            return one.mColour;
        }
    }
    return std::nullopt;
}

// Checks `parts` of `objects` of `layout`, as the tests below say. Counts the triangles checked
// in `triangles` and those whose faces were checked to look outwards in `faces`.
void CheckParts(const Layout& layout, const std::vector<BuildingObject>& objects,
                const std::vector<PartOfBuildings>& parts, std::size_t& triangles,
                std::size_t& faces) {
    std::map<std::uint32_t, std::size_t> objectOf;
    for (std::size_t i = 0; i < objects.size(); ++i) {
        objectOf[objects[i].mFootprints.front()] = i;
    }
    // How many of each object's triangles of each colour the parts hold.
    std::map<std::pair<std::size_t, std::size_t>, std::size_t> held;
    const std::int64_t squareGu = MetresToGu(90.0);
    std::optional<std::tuple<std::uint32_t, std::int64_t, std::int64_t>> previous;
    for (const PartOfBuildings& part : parts) {
        const auto key = std::tuple(part.mDistrict, part.mSquareNorth, part.mSquareEast);
        if (previous.has_value()) {
            EXPECT_LE(*previous, key) << "the parts are in order";
        }
        previous = key;
        EXPECT_EQ(part.mZero.mEast,
                  layout.mCentre.mEast + (part.mSquareEast * squareGu) + (squareGu / 2));
        EXPECT_EQ(part.mZero.mNorth,
                  layout.mCentre.mNorth + (part.mSquareNorth * squareGu) + (squareGu / 2));
        std::vector<std::uint32_t> buildings;
        std::size_t next = 0;
        for (const BuildingTriangles& run : part.mRuns) {
            EXPECT_EQ(run.mFirstTriangle, next) << "the runs follow each other";
            EXPECT_GT(run.mTriangleCount, 0U);
            next = run.mFirstTriangle + run.mTriangleCount;
            if (std::ranges::find(buildings, run.mBuilding) == buildings.end()) {
                buildings.push_back(run.mBuilding);
            }
            ASSERT_TRUE(objectOf.contains(run.mBuilding));
            const BuildingObject& object = objects[objectOf.at(run.mBuilding)];
            // One District, and the zero point in the square.
            const auto& first = layout.mFootprints[object.mFootprints.front()];
            EXPECT_EQ(layout.mBlocks[layout.mLots[first.mLot].mBlock].mDistrict, part.mDistrict);
            const GridPoint corner{.mEast = part.mZero.mEast - (squareGu / 2),
                                   .mNorth = part.mZero.mNorth - (squareGu / 2)};
            EXPECT_GE(object.mZero.mEast, corner.mEast);
            EXPECT_LT(object.mZero.mEast, corner.mEast + squareGu);
            EXPECT_GE(object.mZero.mNorth, corner.mNorth);
            EXPECT_LT(object.mZero.mNorth, corner.mNorth + squareGu);
            // The run's colour, and the triangles of the object's part of that colour.
            const std::optional<std::size_t> colour =
                ColourOf(part.mMesh.mParts, run.mFirstTriangle);
            ASSERT_TRUE(colour.has_value());
            EXPECT_EQ(ColourOf(part.mMesh.mParts, next - 1), colour);
            const auto own = std::ranges::find(object.mMesh.mParts, *colour, &FacadePart::mColour);
            ASSERT_NE(own, object.mMesh.mParts.end());
            ASSERT_EQ(own->mTriangleCount, run.mTriangleCount);
            held[{objectOf.at(run.mBuilding), *colour}] += run.mTriangleCount;
            for (std::size_t t = 0; t < run.mTriangleCount; ++t) {
                const std::array<std::uint32_t, 3>& ours =
                    part.mMesh.mTriangles[run.mFirstTriangle + t];
                const std::array<std::uint32_t, 3>& theirs =
                    object.mMesh.mTriangles[own->mFirstTriangle + t];
                std::array<Space, 3> at{};
                std::array<Space, 3> was{};
                for (std::size_t k = 0; k < 3; ++k) {
                    const MeshPoint& point = part.mMesh.mPoints[ours[k]];
                    const MeshPoint& theirPoint = object.mMesh.mPoints[theirs[k]];
                    at[k] = InPlace(part, point.mPosition);
                    was[k] = WholeDistricts::InPlace(object, theirPoint.mPosition);
                    ASSERT_LE(LengthOf(Minus(at[k], was[k])), kMostApartM);
                    const Space normal = SpaceOf(point.mNormal);
                    EXPECT_NEAR(LengthOf(normal), 1.0, kNormalTolerance);
                    EXPECT_LE(LengthOf(Minus(normal, WholeDistricts::InPlace(
                                                         object, theirPoint.mNormal, true))),
                              kNormalTolerance);
                }
                // It looks the way the object's triangle looks: out of the side its normal says.
                const Space face = CrossOf(Minus(at[1], at[0]), Minus(at[2], at[0]));
                const Space wasFace = CrossOf(Minus(was[1], was[0]), Minus(was[2], was[0]));
                const Space normal = SpaceOf(part.mMesh.mPoints[ours[0]].mNormal);
                const double wasLooks = DotOf(
                    wasFace,
                    WholeDistricts::InPlace(object, object.mMesh.mPoints[theirs[0]].mNormal, true));
                // Triangles of less than a square centimetre may turn by rounding.
                if (wasLooks > 1e-4) {
                    EXPECT_GT(DotOf(face, normal), 0.0);
                    ++faces;
                }
                ++triangles;
            }
        }
        EXPECT_EQ(next, part.mMesh.mTriangles.size()) << "the runs cover every triangle";
        EXPECT_TRUE(buildings.size() == 1 || PartBytesOf(part.mMesh) <= kMostPartBytes)
            << PartBytesOf(part.mMesh) << " bytes in " << buildings.size() << " buildings";
    }
    // Every triangle of every object is in exactly one part.
    for (std::size_t i = 0; i < objects.size(); ++i) {
        for (const FacadePart& own : objects[i].mMesh.mParts) {
            const auto found = held.find({i, own.mColour});
            EXPECT_EQ(found == held.end() ? 0 : found->second, own.mTriangleCount)
                << "object " << i << ", colour " << own.mColour;
        }
    }
}

TEST(SettlementParts, HoldEveryTriangleOfEveryObjectOnceWithItsColourBuildingAndPlace) {
    ThreadPool pool(4);
    std::size_t triangles = 0;
    std::size_t faces = 0;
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
            ASSERT_NO_FATAL_FAILURE(CheckParts(layout, objects, *made, triangles, faces));
            parts += made->size();
        }
    }
    // The checks ran, on most triangles.
    EXPECT_GT(parts, 9U * 4U);
    EXPECT_GT(triangles, 300'000U);
    EXPECT_GT(faces, triangles * 9 / 10);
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
