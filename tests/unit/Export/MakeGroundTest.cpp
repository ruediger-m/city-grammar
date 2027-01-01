#include "Facades/Facade.hpp"
#include "Geometry/Grid.hpp"
#include "Layout/Layout.hpp"
#include "Objects/GroundObjects.hpp"
#include "Objects/PartsOfBuildings.hpp"
#include "Settlement/SettlementAccess.hpp"
#include "fakes/FakeExecutors.hpp"
#include "unit/Objects/LinesLayouts.hpp"
#include "unit/Settlement/HostSettlements.hpp"

#include <CityGrammar/Buildings.hpp>
#include <CityGrammar/Executor.hpp>
#include <CityGrammar/Export.hpp>
#include <CityGrammar/Ground.hpp>
#include <CityGrammar/Mesh.hpp>
#include <CityGrammar/Plan.hpp>
#include <CityGrammar/Progress.hpp>
#include <CityGrammar/Result.hpp>
#include <CityGrammar/Settlement.hpp>
#include <CityGrammar/SettlementSettings.hpp>

#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <format>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

// Everything of whole Settlements in 3D that isn't a building, for a host, by MakeGround: that its
// Parts of the ground have the triangles of the library's meshes, which groups changed since the
// last result, and how it tells progress and stops (#362).

using CityGrammar::ColourTriangles;
using CityGrammar::ErrorCode;
using CityGrammar::GroundOfSettlement;
using CityGrammar::GroupOfGround;
using CityGrammar::MakeGround;
using CityGrammar::MeshPoint;
using CityGrammar::PartOfGround;
using CityGrammar::Point;
using CityGrammar::Progress;
using CityGrammar::ProgressRef;
using CityGrammar::Result;
using CityGrammar::Settlement;
using CityGrammar::Step;
using CityGrammar::ThreadPool;
using CityGrammar::TreeModelMesh;
using CityGrammar::TreeOfSettlement;
using CityGrammar::Detail::FacadeMesh;
using CityGrammar::Detail::FacadePart;
using CityGrammar::Detail::GroundObjects;
using CityGrammar::Detail::GuToMetres;
using CityGrammar::Detail::kMostPartBytes;
using CityGrammar::Detail::Layout;
using CityGrammar::Detail::MetresToGu;
using CityGrammar::Detail::SettlementAccess;
using CityGrammar::Testing::ShuffledExecutor;
using Clock = std::chrono::steady_clock;

namespace {

// How soon stopped work comes back after the flag is set: 0.1 s, as the ticket (#362) says.
constexpr std::chrono::milliseconds kStopWithin{100};
// How often a test measures that time before it counts as too long: a busy computer may hold up any
// one run, but a stop that is really slow is slow every time.
constexpr int kStopTries = 3;

ThreadPool& Pool() {
    static ThreadPool sPool(4);
    return sPool;
}

// The Settlement of `settings`, made with the Rule Files that ship; ends the test program when it
// can't be made.
std::unique_ptr<const Settlement> MakeOne(const CityGrammar::SettlementSettings& settings) {
    Result<Settlement> made =
        CityGrammar::MakeSettlement(settings, HostSettlements::ShippedTexts(), &Pool(), nullptr);
    if (!made.has_value()) {
        ADD_FAILURE() << made.error().mMessage;
        std::abort();
    }
    return std::make_unique<const Settlement>(std::move(made).value());
}

// The Settlement of a village and `gruenderzeit` Phases of the Gründerzeit round it, 60 Main
// Buildings each.
std::unique_ptr<const Settlement> WithPhases(std::size_t gruenderzeit) {
    CityGrammar::SettlementSettings settings{.mSeed = 1,
                                             .mBorough = false,
                                             .mRegion = CityGrammar::Region::CentreAndSouth,
                                             .mPhases = {}};
    settings.mPhases.push_back({.mEra = "Pre-industrial", .mMainBuildings = 60});
    for (std::size_t i = 0; i < gruenderzeit; ++i) {
        settings.mPhases.push_back({.mEra = "Gründerzeit", .mMainBuildings = 60});
    }
    return MakeOne(settings);
}

// A village and two Phases of the Gründerzeit.
const Settlement& ThreePhases() {
    static const std::unique_ptr<const Settlement> sMade = WithPhases(2);
    return *sMade;
}

// A village and one Phase of the Gründerzeit: ThreePhases without its last Phase.
const Settlement& TwoPhases() {
    static const std::unique_ptr<const Settlement> sMade = WithPhases(1);
    return *sMade;
}

// A village of 20 round a green with a pond.
const Settlement& PondVillage() {
    static const std::shared_ptr<const Settlement> sMade =
        HostSettlements::Make(20, "green_village");
    return *sMade;
}

// The Settlement `settlement` again, with `layout` instead of its own.
Settlement WithLayout(const Settlement& settlement, Layout layout) {
    return SettlementAccess::Make(std::move(layout), SettlementAccess::OriginOf(settlement));
}

// A Layout made by hand, with a street, a river and a railway over it, and the trees and a wall
// of the village.
Layout LinesLayout() {
    Layout layout = LinesLayouts::RailwayOverRiver(LinesLayouts::kVillage, 30.0);
    const Layout& village = SettlementAccess::LayoutOf(PondVillage());
    layout.mTrees = village.mTrees;
    for (CityGrammar::Detail::Tree& tree : layout.mTrees) {
        tree.mPlace.mEast += layout.mCentre.mEast - village.mCentre.mEast;
        tree.mPlace.mNorth += layout.mCentre.mNorth - village.mCentre.mNorth;
    }
    layout.mWalls.push_back(CityGrammar::Detail::WallLine{
        .mLine = {LinesLayouts::At(-80.0, -80.0), LinesLayouts::At(-80.0, -20.0),
                  LinesLayouts::At(-20.0, -20.0)}});
    return layout;
}

// LinesLayout as a Settlement.
const Settlement& LinesSettlement() {
    static const Settlement sMade = WithLayout(PondVillage(), LinesLayout());
    return sMade;
}

// What MakeGround made of `settlement`, which must be made.
GroundOfSettlement GroundOf(const Settlement& settlement, CityGrammar::Executor* executor,
                            const GroundOfSettlement* last = nullptr) {
    Result<GroundOfSettlement> made = MakeGround(settlement, executor, nullptr, last);
    if (!made.has_value()) {
        ADD_FAILURE() << made.error().mMessage;
        return {};
    }
    return std::move(made).value();
}

// A triangle as its colour and its three points, each as the bits of its position and normal, so
// that two lists of them compare and sort exactly.
using TriangleKey = std::array<std::uint32_t, 19>;

// Adds the triangles of one mesh, whose runs of colour are `runs`, to `keys`.
template <class Run>
void AddKeys(std::vector<TriangleKey>& keys, const std::vector<MeshPoint>& points,
             const std::vector<std::array<std::uint32_t, 3>>& triangles,
             const std::vector<Run>& runs) {
    for (const Run& run : runs) {
        for (std::size_t t = run.mFirstTriangle; t < run.mFirstTriangle + run.mTriangleCount; ++t) {
            TriangleKey key{};
            key[0] = static_cast<std::uint32_t>(run.mColour);
            std::size_t next = 1;
            for (const std::uint32_t index : triangles.at(t)) {
                const MeshPoint& point = points.at(index);
                for (const float value : point.mPosition) {
                    key.at(next++) = std::bit_cast<std::uint32_t>(value);
                }
                for (const float value : point.mNormal) {
                    key.at(next++) = std::bit_cast<std::uint32_t>(value);
                }
            }
            keys.push_back(key);
        }
    }
}

// The triangles of `mesh` as keys, sorted.
std::vector<TriangleKey> KeysOf(const FacadeMesh& mesh) {
    std::vector<TriangleKey> keys;
    AddKeys(keys, mesh.mPoints, mesh.mTriangles, mesh.mParts);
    std::ranges::sort(keys);
    return keys;
}

// The triangles of all Parts of `group` as keys, sorted.
std::vector<TriangleKey> KeysOf(const GroupOfGround& group) {
    std::vector<TriangleKey> keys;
    for (const PartOfGround& part : group.mParts) {
        AddKeys(keys, part.mPoints, part.mTriangles, part.mColours);
    }
    std::ranges::sort(keys);
    return keys;
}

// The first fault of a Part of the ground, or nothing: another zero point than `zero`, more than
// kMostPartBytes, a point that no triangle uses, an index outside its run, or runs that don't
// cover the points and triangles in their order or whose colours don't rise.
std::string PartFault(const PartOfGround& part, const Point& zero) {
    if (part.mZero != zero) {
        return "another zero point";
    }
    const std::uint64_t bytes = (part.mPoints.size() * sizeof(MeshPoint)) +
                                (part.mTriangles.size() * 3 * sizeof(std::uint32_t));
    if (bytes > kMostPartBytes) {
        return std::format("{} bytes", bytes);
    }
    std::vector<bool> used(part.mPoints.size(), false);
    std::size_t points = 0;
    std::size_t triangles = 0;
    for (std::size_t r = 0; r < part.mColours.size(); ++r) {
        const ColourTriangles& run = part.mColours[r];
        if (run.mFirstPoint != points || run.mFirstTriangle != triangles ||
            run.mTriangleCount == 0 || (r > 0 && part.mColours[r - 1].mColour >= run.mColour)) {
            return std::format("run {} is out of order", r);
        }
        for (std::size_t t = run.mFirstTriangle; t < run.mFirstTriangle + run.mTriangleCount; ++t) {
            for (const std::uint32_t index : part.mTriangles.at(t)) {
                if (index < run.mFirstPoint || index >= run.mFirstPoint + run.mPointCount) {
                    return std::format("triangle {} uses a point outside its run", t);
                }
                used.at(index) = true;
            }
        }
        points += run.mPointCount;
        triangles += run.mTriangleCount;
    }
    if (points != part.mPoints.size() || triangles != part.mTriangles.size()) {
        return "the runs don't cover the part";
    }
    if (std::ranges::find(used, false) != used.end()) {
        return "a point that no triangle uses";
    }
    return "";
}

// Whether the bytes of two lists are the same.
template <class Element>
bool SameBytes(const std::vector<Element>& one, const std::vector<Element>& other) {
    return one.size() == other.size() &&
           (one.empty() ||
            std::memcmp(one.data(), other.data(), one.size() * sizeof(Element)) == 0);
}

// The four groups of `ground`, with their names.
std::array<std::pair<std::string_view, const GroupOfGround*>, 4>
GroupsOf(const GroundOfSettlement& ground) {
    return {{{"ground", &ground.mGround},
             {"walls", &ground.mWalls},
             {"river", &ground.mRiver},
             {"railway", &ground.mRailway}}};
}

// What differs between two results, byte for byte, or nothing.
std::string DifferenceOf(const GroundOfSettlement& one, const GroundOfSettlement& other) {
    if (one.mColours != other.mColours) {
        return "the colours differ";
    }
    const auto ones = GroupsOf(one);
    const auto others = GroupsOf(other);
    for (std::size_t g = 0; g < ones.size(); ++g) {
        const GroupOfGround& a = *ones.at(g).second;
        const GroupOfGround& b = *others.at(g).second;
        if (a.mHash != b.mHash || a.mParts.size() != b.mParts.size()) {
            return std::format("the {} has another hash or number of parts", ones.at(g).first);
        }
        for (std::size_t p = 0; p < a.mParts.size(); ++p) {
            const PartOfGround& x = a.mParts[p];
            const PartOfGround& y = b.mParts[p];
            if (x.mZero != y.mZero || !SameBytes(x.mPoints, y.mPoints) ||
                x.mTriangles != y.mTriangles || x.mColours != y.mColours) {
                return std::format("part {} of the {} differs", p, ones.at(g).first);
            }
        }
    }
    const CityGrammar::TreesOfSettlement& a = one.mTrees;
    const CityGrammar::TreesOfSettlement& b = other.mTrees;
    if (a.mHash != b.mHash || a.mZero != b.mZero || a.mTrees != b.mTrees) {
        return "the trees differ";
    }
    for (std::size_t m = 0; m < a.mModels.size(); ++m) {
        if (!SameBytes(a.mModels.at(m).mPoints, b.mModels.at(m).mPoints) ||
            a.mModels.at(m).mTriangles != b.mModels.at(m).mTriangles ||
            a.mModels.at(m).mColours != b.mModels.at(m).mColours) {
            return std::format("tree model {} differs", m);
        }
    }
    return "";
}

// The names of the groups of `made` that changed, and "trees" when the trees did.
std::vector<std::string_view> ChangedOf(const GroundOfSettlement& made) {
    std::vector<std::string_view> changed;
    for (const auto& [name, group] : GroupsOf(made)) {
        if (group->mChanged) {
            changed.push_back(name);
        }
    }
    if (made.mTrees.mChanged) {
        changed.push_back("trees");
    }
    return changed;
}

const std::vector<std::string_view> kAll = {"ground", "walls", "river", "railway", "trees"};

// What differs between `made` and the meshes of MakeGroundObjects for the Layout of `settlement`,
// or nothing.
std::string DifferenceFromObjects(const Settlement& settlement, const GroundOfSettlement& made) {
    const Layout& layout = SettlementAccess::LayoutOf(settlement);
    const GroundObjects objects = CityGrammar::Detail::MakeGroundObjects(layout, &Pool(), nullptr);
    const Point zero{.mEast = GuToMetres(layout.mCentre.mEast),
                     .mNorth = GuToMetres(layout.mCentre.mNorth)};
    const std::array<const FacadeMesh*, 4> meshes = {&objects.mGround, &objects.mWalls,
                                                     &objects.mRiver, &objects.mRailway};
    const auto groups = GroupsOf(made);
    for (std::size_t g = 0; g < groups.size(); ++g) {
        const auto& [name, group] = groups.at(g);
        for (std::size_t p = 0; p < group->mParts.size(); ++p) {
            const std::string fault = PartFault(group->mParts[p], zero);
            if (!fault.empty()) {
                return std::format("part {} of the {}: {}", p, name, fault);
            }
        }
        // Every triangle once, in its colour and place.
        if (KeysOf(*group) != KeysOf(*meshes.at(g))) {
            return std::format("the {} has other triangles", name);
        }
        if (meshes.at(g)->mTriangles.empty() != group->mParts.empty()) {
            return std::format("the {} has parts without triangles", name);
        }
    }
    if (made.mTrees.mZero != zero) {
        return "the trees have another zero point";
    }
    for (std::size_t m = 0; m < 2; ++m) {
        const TreeModelMesh& model = made.mTrees.mModels.at(m);
        const FacadeMesh& expected = objects.mTreeModels.at(m);
        if (!SameBytes(model.mPoints, expected.mPoints) ||
            model.mTriangles != expected.mTriangles ||
            model.mColours.size() != expected.mParts.size()) {
            return std::format("tree model {} differs", m);
        }
        std::vector<TriangleKey> keys;
        AddKeys(keys, model.mPoints, model.mTriangles, model.mColours);
        std::ranges::sort(keys);
        if (keys != KeysOf(expected)) {
            return std::format("tree model {} has other colours", m);
        }
    }
    if (made.mTrees.mTrees.size() != objects.mTrees.size()) {
        return "another number of trees";
    }
    for (std::size_t t = 0; t < objects.mTrees.size(); ++t) {
        const TreeOfSettlement& tree = made.mTrees.mTrees[t];
        const CityGrammar::Detail::PlacedTree& expected = objects.mTrees[t];
        if (tree.mPositionM != expected.mPositionM || tree.mCrownRadiusM != expected.mSize ||
            tree.mModel != static_cast<std::uint32_t>(expected.mModel)) {
            return std::format("tree {} differs", t);
        }
    }
    return "";
}

// The number of triangles of `group`.
std::size_t TrianglesOf(const GroupOfGround& group) {
    std::size_t triangles = 0;
    for (const PartOfGround& part : group.mParts) {
        triangles += part.mTriangles.size();
    }
    return triangles;
}

TEST(MakeGround, HandsOverTheMeshesOfTheLibraryInEachGroupWithEveryTriangleOnce) {
    struct Case {
        std::string_view mName;
        const Settlement* mSettlement = nullptr;
    };
    const std::array<Case, 3> cases = {{{"village with a pond", &PondVillage()},
                                        {"three Phases", &ThreePhases()},
                                        {"river and railway", &LinesSettlement()}}};
    for (const Case& one : cases) {
        SCOPED_TRACE(one.mName);
        const GroundOfSettlement made = GroundOf(*one.mSettlement, &Pool());
        EXPECT_EQ(DifferenceFromObjects(*one.mSettlement, made), "");
        EXPECT_GT(TrianglesOf(made.mGround), 10U);
        EXPECT_FALSE(made.mTrees.mTrees.empty());
    }
    // Each case has what it was picked for.
    EXPECT_FALSE(SettlementAccess::LayoutOf(PondVillage()).mWater.empty());
    EXPECT_GE(SettlementAccess::LayoutOf(ThreePhases()).mDistricts.size(), 3U);
    const GroundOfSettlement lines = GroundOf(LinesSettlement(), &Pool());
    EXPECT_GT(TrianglesOf(lines.mRiver), 10U);
    EXPECT_GT(TrianglesOf(lines.mRailway), 10U);
    EXPECT_GT(TrianglesOf(lines.mWalls), 10U);
}

TEST(MakeGround, GivesTheGroupsThatTheSettlementLacksNoParts) {
    const GroundOfSettlement made = GroundOf(PondVillage(), &Pool());
    EXPECT_TRUE(made.mRiver.mParts.empty());
    EXPECT_TRUE(made.mRailway.mParts.empty());

    const Settlement nothing = WithLayout(PondVillage(), Layout{});
    const GroundOfSettlement none = GroundOf(nothing, nullptr);
    for (const auto& [name, group] : GroupsOf(none)) {
        EXPECT_TRUE(group->mParts.empty()) << name;
    }
    EXPECT_TRUE(none.mTrees.mTrees.empty());
    EXPECT_TRUE(none.mTrees.mModels[0].mTriangles.empty());
    EXPECT_TRUE(none.mTrees.mModels[1].mTriangles.empty());
}

TEST(MakeGround, NamesTheColoursAsMakeBuildingsDoes) {
    const GroundOfSettlement made = GroundOf(PondVillage(), &Pool());
    const Result<CityGrammar::BuildingsOfSettlement> buildings = CityGrammar::MakeBuildings(
        PondVillage(), CityGrammar::GlbDetail::WallsAndRoofs, &Pool(), nullptr);
    ASSERT_TRUE(buildings.has_value());
    EXPECT_EQ(made.mColours, buildings->mColours);
    std::vector<std::string> names;
    for (const ColourTriangles& run : made.mTrees.mModels[0].mColours) {
        ASSERT_LT(run.mColour, made.mColours.size());
        names.push_back(made.mColours[run.mColour].mName);
    }
    EXPECT_EQ(names, (std::vector<std::string>{"light_leaves", "trunk"}));
}

TEST(MakeGround, FindsNothingChangedWhenTheSameSettlementIsMadeAgain) {
    for (const Settlement* settlement : {&ThreePhases(), &LinesSettlement()}) {
        const GroundOfSettlement first = GroundOf(*settlement, &Pool());
        EXPECT_EQ(ChangedOf(first), kAll);
        const GroundOfSettlement second = GroundOf(*settlement, &Pool(), &first);
        EXPECT_EQ(DifferenceOf(first, second), "");
        EXPECT_EQ(ChangedOf(second), std::vector<std::string_view>{});
    }
}

TEST(MakeGround, FindsTheGroundChangedInASettlementWithOneMorePhase) {
    const GroundOfSettlement two = GroundOf(TwoPhases(), &Pool());
    const GroundOfSettlement three = GroundOf(ThreePhases(), &Pool(), &two);
    const std::vector<std::string_view> changed = ChangedOf(three);
    EXPECT_NE(std::ranges::find(changed, "ground"), changed.end());
    EXPECT_NE(three.mGround.mHash, two.mGround.mHash);
    // Neither has a river or a railway, so those stay as they were.
    EXPECT_EQ(std::ranges::find(changed, "river"), changed.end());
    EXPECT_EQ(std::ranges::find(changed, "railway"), changed.end());
}

TEST(MakeGround, FindsTheGroundChangedAndTheGroupsBesideItNotWhenOnlyAPondIsAdded) {
    const GroundOfSettlement before = GroundOf(LinesSettlement(), &Pool());
    Layout layout = LinesLayout();
    layout.mWater.push_back({LinesLayouts::Rectangle(-50.0, 20.0, -30.0, 40.0)});
    const Settlement withPond = WithLayout(PondVillage(), std::move(layout));
    const GroundOfSettlement after = GroundOf(withPond, &Pool(), &before);
    EXPECT_EQ(ChangedOf(after), std::vector<std::string_view>{"ground"});
    EXPECT_EQ(DifferenceFromObjects(withPond, after), "");
}

TEST(MakeGround, FindsOnlyTheTreesChangedWhenATreeMoves) {
    const GroundOfSettlement before = GroundOf(LinesSettlement(), &Pool());
    Layout layout = LinesLayout();
    ASSERT_FALSE(layout.mTrees.empty());
    layout.mTrees.back().mPlace.mEast += MetresToGu(1.0);
    const Settlement moved = WithLayout(PondVillage(), std::move(layout));
    const GroundOfSettlement after = GroundOf(moved, &Pool(), &before);
    EXPECT_EQ(ChangedOf(after), std::vector<std::string_view>{"trees"});
}

TEST(MakeGround, FindsEveryGroupChangedWhenTheCentreMoves) {
    const GroundOfSettlement before = GroundOf(LinesSettlement(), &Pool());
    Layout layout = LinesLayout();
    layout.mCentre.mEast += MetresToGu(1.0);
    const Settlement moved = WithLayout(PondVillage(), std::move(layout));
    const GroundOfSettlement after = GroundOf(moved, &Pool(), &before);
    EXPECT_EQ(ChangedOf(after), kAll);
    EXPECT_EQ(DifferenceFromObjects(moved, after), "");
}

TEST(MakeGround, GivesTheSameResultOnOneThreadAndOnSeveral) {
    for (const Settlement* settlement : {&PondVillage(), &ThreePhases(), &LinesSettlement()}) {
        const GroundOfSettlement one = GroundOf(*settlement, nullptr);
        const GroundOfSettlement several = GroundOf(*settlement, &Pool());
        ShuffledExecutor shuffled(7);
        const GroundOfSettlement shuffledMade = GroundOf(*settlement, &shuffled);
        EXPECT_FALSE(one.mGround.mParts.empty());
        EXPECT_EQ(DifferenceOf(one, several), "");
        EXPECT_EQ(DifferenceOf(one, shuffledMade), "");
    }
}

TEST(MakeGround, TellsTheStepGroundAtItsStartAndItsEnd) {
    std::vector<Progress> heard;
    const auto record = [&heard](const Progress& progress) {
        heard.push_back(progress);
    };
    const Result<GroundOfSettlement> made =
        MakeGround(PondVillage(), &Pool(), nullptr, nullptr, record);
    ASSERT_TRUE(made.has_value());
    EXPECT_EQ(heard, (std::vector<Progress>{{.mStep = Step::Ground, .mShare = 0.0},
                                            {.mStep = Step::Ground, .mShare = 1.0}}));
}

TEST(MakeGround, MakesNothingWhenStoppedBeforeItStartsAndLeavesTheLastResult) {
    const GroundOfSettlement last = GroundOf(LinesSettlement(), &Pool());
    const GroundOfSettlement copy = GroundOf(LinesSettlement(), &Pool());
    const std::atomic<bool> stop = true;
    std::size_t calls = 0;
    const auto count = [&calls](const Progress&) {
        ++calls;
    };
    const Result<GroundOfSettlement> made =
        MakeGround(LinesSettlement(), &Pool(), nullptr, &last, count, &stop);
    ASSERT_FALSE(made.has_value());
    EXPECT_EQ(made.error().mCode, ErrorCode::Stopped);
    EXPECT_EQ(calls, 0U);
    EXPECT_EQ(DifferenceOf(last, copy), "");
}

TEST(MakeGround, StopsWhenTheHostHearsOfTheStep) {
    for (std::size_t stopAt = 0; stopAt < 2; ++stopAt) {
        SCOPED_TRACE(std::format("stopped at progress {}", stopAt));
        std::atomic<bool> stop = false;
        std::size_t calls = 0;
        const auto stopper = [&](const Progress&) {
            if (calls++ == stopAt) {
                stop.store(true);
            }
        };
        const Result<GroundOfSettlement> made =
            MakeGround(PondVillage(), &Pool(), nullptr, nullptr, stopper, &stop);
        ASSERT_FALSE(made.has_value());
        EXPECT_EQ(made.error().mCode, ErrorCode::Stopped);
        EXPECT_EQ(calls, stopAt + 1);
    }
}

// A thread that sets the flag `stop` `delay` after it starts, and keeps when it did.
class Stopper final {
public:
    Stopper(std::atomic<bool>& stop, std::chrono::microseconds delay)
        : mThread([this, &stop, delay] {
              std::this_thread::sleep_for(delay);
              mStoppedAt = Clock::now();
              stop.store(true);
          }) {}

    Stopper(const Stopper&) = delete;
    Stopper& operator=(const Stopper&) = delete;

    ~Stopper() {
        if (mThread.joinable()) {
            mThread.join();
        }
    }

    // Waits for the flag, and gives when it was set.
    Clock::time_point StoppedAt() {
        mThread.join();
        return mStoppedAt;
    }

private:
    Clock::time_point mStoppedAt;
    std::thread mThread;
};

// A Settlement of 2,000 Main Buildings: a village and a Phase of the Gründerzeit round it.
const Settlement& Large() {
    static const std::unique_ptr<const Settlement> sMade =
        MakeOne({.mSeed = 1,
                 .mBorough = false,
                 .mRegion = CityGrammar::Region::CentreAndSouth,
                 .mPhases = {{.mEra = "Pre-industrial", .mMainBuildings = 300},
                             {.mEra = "Gründerzeit", .mMainBuildings = 1700}}});
    return *sMade;
}

TEST(MakeGround, StopsSoonFromAnotherThreadInASettlementOf2000MainBuildings) {
    const Settlement& settlement = Large();
    const GroundOfSettlement last = GroundOf(settlement, &Pool());
    const GroundOfSettlement copy = GroundOf(settlement, &Pool());
    const Clock::time_point started = Clock::now();
    ASSERT_TRUE(MakeGround(settlement, &Pool(), nullptr).has_value());
    const auto whole =
        std::chrono::duration_cast<std::chrono::microseconds>(Clock::now() - started);
    std::size_t stopped = 0;
    // From its start to near its end, where it cuts and compares.
    for (std::int64_t tenth = 0; tenth < 10; ++tenth) {
        const std::chrono::microseconds delay = whole * tenth / 10;
        SCOPED_TRACE(std::format("stopped after {} of {} µs", delay.count(), whole.count()));
        std::optional<Clock::duration> shortest;
        for (int tries = 0; tries < kStopTries && (!shortest || *shortest >= kStopWithin);
             ++tries) {
            std::atomic<bool> stop = false;
            Stopper stopper(stop, delay);
            const Result<GroundOfSettlement> made =
                MakeGround(settlement, &Pool(), nullptr, &last, {}, &stop);
            const Clock::time_point returned = Clock::now();
            const Clock::time_point stoppedAt = stopper.StoppedAt();
            // A run that ended before the flag came has nothing to check.
            if (stoppedAt > returned) {
                EXPECT_TRUE(made.has_value());
                continue;
            }
            ASSERT_FALSE(made.has_value());
            EXPECT_EQ(made.error().mCode, ErrorCode::Stopped);
            shortest = std::min(shortest.value_or(Clock::duration::max()), returned - stoppedAt);
        }
        if (shortest) {
            EXPECT_LT(*shortest, kStopWithin);
            ++stopped;
        }
    }
    // Most delays came while it worked.
    EXPECT_GE(stopped, 7U);

    // The last result is as it was, and still tells what changed.
    EXPECT_EQ(DifferenceOf(last, copy), "");
    const GroundOfSettlement again = GroundOf(settlement, &Pool(), &last);
    EXPECT_EQ(ChangedOf(again), std::vector<std::string_view>{});
}

} // namespace
