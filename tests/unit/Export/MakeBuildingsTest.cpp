#include "Export/LevelOfGlbDetail.hpp"
#include "Facades/Facade.hpp"
#include "Geometry/Grid.hpp"
#include "Layout/Layout.hpp"
#include "Objects/BuildingObjects.hpp"
#include "Objects/PartsOfBuildings.hpp"
#include "Rules/Colours.hpp"
#include "Settlement/SettlementAccess.hpp"
#include "fakes/FakeExecutors.hpp"
#include "unit/Settlement/HostSettlements.hpp"

#include <CityGrammar/Buildings.hpp>
#include <CityGrammar/Executor.hpp>
#include <CityGrammar/Export.hpp>
#include <CityGrammar/Mesh.hpp>
#include <CityGrammar/Plan.hpp>
#include <CityGrammar/Result.hpp>
#include <CityGrammar/RuleFiles.hpp>
#include <CityGrammar/Settlement.hpp>
#include <CityGrammar/SettlementSettings.hpp>
#include <CityGrammar/WhatIsHere.hpp>

#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <format>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

// The 3D buildings of whole Settlements for a host, by MakeBuildings: that they are the parts of
// buildings that the library makes, that a triangle leads to the building that the Plan has, which
// Districts changed since the last result, and how it tells progress and stops.

using CityGrammar::BuildingOfTriangle;
using CityGrammar::BuildingsOfSettlement;
using CityGrammar::BuildingTriangles;
using CityGrammar::ColourTriangles;
using CityGrammar::DistrictBuildings;
using CityGrammar::ErrorCode;
using CityGrammar::GlbDetail;
using CityGrammar::MakeBuildings;
using CityGrammar::MeshPoint;
using CityGrammar::PartOfBuildings;
using CityGrammar::Point;
using CityGrammar::Progress;
using CityGrammar::Result;
using CityGrammar::Settlement;
using CityGrammar::Step;
using CityGrammar::ThreadPool;
using CityGrammar::TrianglesOfBuilding;
using CityGrammar::Detail::GuToMetres;
using CityGrammar::Detail::Layout;
using CityGrammar::Detail::MetresToGu;
using CityGrammar::Detail::SettlementAccess;
using CityGrammar::Detail::SettlementOrigin;
using CityGrammar::Testing::ShuffledExecutor;
using CityGrammar::Testing::StoppingExecutor;
using Clock = std::chrono::steady_clock;

namespace {

constexpr std::array<GlbDetail, 3> kDetails = {GlbDetail::Full, GlbDetail::Simpler,
                                               GlbDetail::WallsAndRoofs};

// How soon stopped work comes back after the flag is set: 0.1 s, as the ticket (#325) says.
constexpr std::chrono::milliseconds kStopWithin{100};
// How often a test measures that time before it counts as too long: a busy computer may hold up any
// one run, but a stop that is really slow is slow every time.
constexpr int kStopTries = 3;

// How far inside a building's outline the point lies that FindWhatIsHere is asked about, in metres:
// far more than the grid of 1/1024 m, and far less than any wall is long.
constexpr double kInsideM = 0.05;

ThreadPool& Pool() {
    static ThreadPool sPool(4);
    return sPool;
}

// The village of 150 and the grown and the planned old town centre of 130, by their names.
struct Named {
    std::string_view mName;
    const Settlement* mSettlement = nullptr;
};

std::vector<Named> HostCases() {
    return {{.mName = "village", .mSettlement = HostSettlements::Village().get()},
            {.mName = "grown_town", .mSettlement = HostSettlements::GrownTown().get()},
            {.mName = "planned_town", .mSettlement = HostSettlements::PlannedTown().get()}};
}

// The buildings of `settlement`, which must be made.
BuildingsOfSettlement BuildingsOf(const Settlement& settlement, GlbDetail detail,
                                  CityGrammar::Executor* executor,
                                  const BuildingsOfSettlement* last = nullptr) {
    Result<BuildingsOfSettlement> made = MakeBuildings(settlement, detail, executor, nullptr, last);
    if (!made.has_value()) {
        ADD_FAILURE() << made.error().mMessage;
        return {};
    }
    return std::move(made).value();
}

// Whether the bytes of two lists are the same.
template <class Element>
bool SameBytes(const std::vector<Element>& one, const std::vector<Element>& other) {
    return one.size() == other.size() &&
           (one.empty() ||
            std::memcmp(one.data(), other.data(), one.size() * sizeof(Element)) == 0);
}

// What differs between the parts of two results, or nothing.
std::string DifferenceOf(const BuildingsOfSettlement& one, const BuildingsOfSettlement& other) {
    if (one.mDetail != other.mDetail || one.mColours != other.mColours) {
        return "the detail or the colours differ";
    }
    if (one.mDistricts.size() != other.mDistricts.size()) {
        return "the number of Districts differs";
    }
    for (std::size_t d = 0; d < one.mDistricts.size(); ++d) {
        const DistrictBuildings& a = one.mDistricts[d];
        const DistrictBuildings& b = other.mDistricts[d];
        if (a.mHash != b.mHash || a.mParts.size() != b.mParts.size()) {
            return std::format("District {} has another hash or number of parts", d);
        }
        for (std::size_t p = 0; p < a.mParts.size(); ++p) {
            const PartOfBuildings& x = a.mParts[p];
            const PartOfBuildings& y = b.mParts[p];
            if (x.mZero != y.mZero || !SameBytes(x.mPoints, y.mPoints) ||
                x.mTriangles != y.mTriangles || x.mColours != y.mColours ||
                x.mBuildings != y.mBuildings) {
                return std::format("part {} of District {} differs", p, d);
            }
        }
    }
    return "";
}

// The Districts of `made` that changed.
std::vector<std::size_t> ChangedOf(const BuildingsOfSettlement& made) {
    std::vector<std::size_t> changed;
    for (std::size_t d = 0; d < made.mDistricts.size(); ++d) {
        if (made.mDistricts[d].mChanged) {
            changed.push_back(d);
        }
    }
    return changed;
}

// The numbers 0 to `count` − 1.
std::vector<std::size_t> AllUpTo(std::size_t count) {
    std::vector<std::size_t> all(count);
    for (std::size_t i = 0; i < count; ++i) {
        all[i] = i;
    }
    return all;
}

// The parts of `settlement` as the library makes them inside, in `detail`.
std::vector<CityGrammar::Detail::PartOfBuildings> InnerPartsOf(const Settlement& settlement,
                                                               GlbDetail detail) {
    const SettlementOrigin& origin = SettlementAccess::OriginOf(settlement);
    const Layout& layout = SettlementAccess::LayoutOf(settlement);
    Result<std::vector<CityGrammar::Detail::BuildingObject>> objects =
        CityGrammar::Detail::MakeBuildingObjects(
            layout,
            {.mFiles = origin.mRuleFiles,
             .mSeed = origin.mSettings.mSeed,
             .mRegion = origin.mSettings.mRegion,
             .mDetail = CityGrammar::Detail::LevelOf(detail).value()},
            &Pool(), nullptr);
    EXPECT_TRUE(objects.has_value());
    if (!objects.has_value()) {
        return {};
    }
    Result<std::vector<CityGrammar::Detail::PartOfBuildings>> parts =
        CityGrammar::Detail::MakePartsOfBuildings(layout, *objects, &Pool());
    EXPECT_TRUE(parts.has_value());
    return parts.has_value() ? std::move(parts).value()
                             : std::vector<CityGrammar::Detail::PartOfBuildings>{};
}

// What differs between the public `made` and the parts that the library makes inside, or nothing.
std::string DifferenceFromInner(const Layout& layout, const BuildingsOfSettlement& made,
                                const std::vector<CityGrammar::Detail::PartOfBuildings>& inner) {
    if (made.mDistricts.size() != layout.mDistricts.size()) {
        return "not one entry for each District";
    }
    std::size_t next = 0;
    for (std::size_t d = 0; d < made.mDistricts.size(); ++d) {
        for (const PartOfBuildings& part : made.mDistricts[d].mParts) {
            if (next >= inner.size()) {
                return "more parts than the library makes";
            }
            const CityGrammar::Detail::PartOfBuildings& expected = inner[next];
            const std::string where = std::format("part {} of District {}", next, d);
            ++next;
            if (expected.mDistrict != d) {
                return where + ": in another District";
            }
            if (part.mZero != Point{.mEast = GuToMetres(expected.mZero.mEast),
                                    .mNorth = GuToMetres(expected.mZero.mNorth)}) {
                return where + ": another zero point";
            }
            if (!SameBytes(part.mPoints, expected.mMesh.mPoints)) {
                return where + ": other points";
            }
            if (part.mTriangles != expected.mMesh.mTriangles) {
                return where + ": other triangles";
            }
            if (part.mColours.size() != expected.mMesh.mParts.size()) {
                return where + ": other colours";
            }
            for (std::size_t c = 0; c < part.mColours.size(); ++c) {
                const ColourTriangles& colour = part.mColours[c];
                const CityGrammar::Detail::FacadePart& inside = expected.mMesh.mParts[c];
                if (colour.mColour != inside.mColour || colour.mFirstPoint != inside.mFirstPoint ||
                    colour.mPointCount != inside.mPointCount ||
                    colour.mFirstTriangle != inside.mFirstTriangle ||
                    colour.mTriangleCount != inside.mTriangleCount) {
                    return where + ": other colours";
                }
            }
            if (part.mBuildings.size() != expected.mRuns.size()) {
                return where + ": other buildings";
            }
            for (std::size_t r = 0; r < part.mBuildings.size(); ++r) {
                const BuildingTriangles& run = part.mBuildings[r];
                const CityGrammar::Detail::BuildingTriangles& inside = expected.mRuns[r];
                if (run.mBuilding != inside.mBuilding ||
                    run.mFirstTriangle != inside.mFirstTriangle ||
                    run.mTriangleCount != inside.mTriangleCount) {
                    return where + ": other buildings";
                }
            }
        }
    }
    if (next != inner.size()) {
        return "fewer parts than the library makes";
    }
    return "";
}

// A point `kInsideM` inside the outline `outline`, counter-clockwise, from the middle of its
// longest side.
Point InsideOf(const std::vector<Point>& outline) {
    std::size_t longest = 0;
    double longestM = -1.0;
    for (std::size_t i = 0; i < outline.size(); ++i) {
        const Point& a = outline[i];
        const Point& b = outline[(i + 1) % outline.size()];
        const double lengthM = std::sqrt(((b.mEast - a.mEast) * (b.mEast - a.mEast)) +
                                         ((b.mNorth - a.mNorth) * (b.mNorth - a.mNorth)));
        if (lengthM > longestM) {
            longestM = lengthM;
            longest = i;
        }
    }
    const Point& a = outline[longest];
    const Point& b = outline[(longest + 1) % outline.size()];
    const double eastM = (b.mEast - a.mEast) / longestM;
    const double northM = (b.mNorth - a.mNorth) / longestM;
    // Left of a side of a counter-clockwise ring is inside.
    return {.mEast = ((a.mEast + b.mEast) / 2.0) - (northM * kInsideM),
            .mNorth = ((a.mNorth + b.mNorth) / 2.0) + (eastM * kInsideM)};
}

// The Settlement `settlement` again, with `layout` instead of its own.
Settlement WithLayout(const Settlement& settlement, Layout layout) {
    return SettlementAccess::Make(std::move(layout), SettlementAccess::OriginOf(settlement));
}

// A Settlement of two Phases, a village and a Phase of the Gründerzeit, whose Layout has at least
// two Districts with buildings.
const Settlement& TwoPhases() {
    static const std::unique_ptr<const Settlement> sMade = [] {
        const CityGrammar::SettlementSettings settings{
            .mSeed = 1,
            .mBorough = false,
            .mRegion = CityGrammar::Region::CentreAndSouth,
            .mPhases = {CityGrammar::PhaseSettings{.mEra = "Pre-industrial", .mMainBuildings = 60},
                        CityGrammar::PhaseSettings{.mEra = "Gründerzeit", .mMainBuildings = 60}}};
        Result<Settlement> made = CityGrammar::MakeSettlement(
            settings, HostSettlements::ShippedTexts(), &Pool(), nullptr);
        if (!made.has_value()) {
            ADD_FAILURE() << made.error().mMessage;
            std::abort();
        }
        return std::make_unique<const Settlement>(std::move(made).value());
    }();
    return *sMade;
}

TEST(MakeBuildings, HandsOverThePartsOfBuildingsOfTheLibraryForEachDistrictAndDetail) {
    std::size_t parts = 0;
    std::size_t triangles = 0;
    for (const Named& named : HostCases()) {
        ASSERT_NE(named.mSettlement, nullptr);
        const Layout& layout = SettlementAccess::LayoutOf(*named.mSettlement);
        for (const GlbDetail detail : kDetails) {
            SCOPED_TRACE(std::format("{}, detail {}", named.mName, static_cast<int>(detail)));
            const BuildingsOfSettlement made = BuildingsOf(*named.mSettlement, detail, &Pool());
            EXPECT_EQ(made.mDetail, detail);
            EXPECT_EQ(DifferenceFromInner(layout, made, InnerPartsOf(*named.mSettlement, detail)),
                      "");
            for (const DistrictBuildings& district : made.mDistricts) {
                parts += district.mParts.size();
                for (const PartOfBuildings& part : district.mParts) {
                    triangles += part.mTriangles.size();
                }
            }
        }
    }
    // The comparison ran, on whole Settlements.
    EXPECT_GT(parts, 9U * 4U);
    EXPECT_GT(triangles, 300'000U);
}

TEST(MakeBuildings, NamesEveryColourOfTheLibraryWithItsValue) {
    const BuildingsOfSettlement made =
        BuildingsOf(*HostSettlements::Village(), GlbDetail::WallsAndRoofs, &Pool());
    const auto colours = CityGrammar::Detail::Colours();
    ASSERT_EQ(made.mColours.size(), colours.size());
    for (std::size_t i = 0; i < colours.size(); ++i) {
        EXPECT_EQ(made.mColours[i].mName, colours[i].mName);
        EXPECT_EQ(made.mColours[i].mRgb, colours[i].mRgb);
    }
    std::size_t named = 0;
    for (const DistrictBuildings& district : made.mDistricts) {
        for (const PartOfBuildings& part : district.mParts) {
            for (const ColourTriangles& colour : part.mColours) {
                EXPECT_LT(colour.mColour, made.mColours.size());
                ++named;
            }
        }
    }
    EXPECT_GT(named, 10U);
}

TEST(MakeBuildings, LeadsFromATriangleToTheBuildingThatThePlanFindsThere) {
    std::size_t checked = 0;
    std::size_t mainBuildings = 0;
    for (const Named& named : HostCases()) {
        SCOPED_TRACE(named.mName);
        const Settlement& settlement = *named.mSettlement;
        const BuildingsOfSettlement made = BuildingsOf(settlement, GlbDetail::Simpler, &Pool());
        for (const DistrictBuildings& district : made.mDistricts) {
            for (const PartOfBuildings& part : district.mParts) {
                std::vector<std::uint32_t> seen;
                for (const BuildingTriangles& run : part.mBuildings) {
                    if (std::ranges::find(seen, run.mBuilding) != seen.end()) {
                        continue;
                    }
                    seen.push_back(run.mBuilding);
                    const std::size_t triangle = run.mFirstTriangle + (run.mTriangleCount / 2);
                    const std::uint32_t building = BuildingOfTriangle(part, triangle);
                    EXPECT_EQ(building, run.mBuilding);
                    const Result<std::vector<BuildingTriangles>> runs =
                        TrianglesOfBuilding(part, building);
                    ASSERT_TRUE(runs.has_value());
                    EXPECT_TRUE(std::ranges::any_of(*runs, [&](const BuildingTriangles& one) {
                        return triangle >= one.mFirstTriangle &&
                               triangle < one.mFirstTriangle + one.mTriangleCount;
                    }));
                    const Result<CityGrammar::AboutBuilding> about = CityGrammar::DescribeBuilding(
                        settlement, building, HostSettlements::ShippedTexts());
                    ASSERT_TRUE(about.has_value()) << about.error().mMessage;
                    mainBuildings += about->mPart == "main_building" ? 1U : 0U;
                    const CityGrammar::WhatIsHere here =
                        CityGrammar::FindWhatIsHere(settlement, InsideOf(about->mOutline));
                    ASSERT_TRUE(here.mBuilding.has_value());
                    EXPECT_EQ(*here.mBuilding, building);
                    const Result<CityGrammar::AboutBuilding> found = CityGrammar::DescribeBuilding(
                        settlement, *here.mBuilding, HostSettlements::ShippedTexts());
                    ASSERT_TRUE(found.has_value());
                    EXPECT_EQ(found->mOutline, about->mOutline);
                    ++checked;
                }
            }
        }
    }
    // Every building of the three Settlements, nearly all of them Main Buildings.
    EXPECT_GT(checked, 350U);
    EXPECT_GT(mainBuildings, checked * 9 / 10);
}

TEST(TrianglesOfBuilding, GivesEachRunOfTheBuildingAndNoneForABuildingThatThePartLacks) {
    PartOfBuildings part;
    part.mTriangles.resize(6);
    part.mBuildings = {{.mBuilding = 4, .mFirstTriangle = 0, .mTriangleCount = 2},
                       {.mBuilding = 9, .mFirstTriangle = 2, .mTriangleCount = 1},
                       {.mBuilding = 4, .mFirstTriangle = 3, .mTriangleCount = 3}};
    const Result<std::vector<BuildingTriangles>> ofFour = TrianglesOfBuilding(part, 4);
    ASSERT_TRUE(ofFour.has_value());
    EXPECT_EQ(*ofFour, (std::vector<BuildingTriangles>{part.mBuildings[0], part.mBuildings[2]}));
    const Result<std::vector<BuildingTriangles>> ofSeven = TrianglesOfBuilding(part, 7);
    ASSERT_TRUE(ofSeven.has_value());
    EXPECT_TRUE(ofSeven->empty());
    EXPECT_EQ(BuildingOfTriangle(part, 2), 9U);
    EXPECT_EQ(BuildingOfTriangle(part, 5), 4U);
}

TEST(MakeBuildings, FindsNoDistrictChangedWhenTheSameSettlementIsMadeAgain) {
    const Settlement& settlement = *HostSettlements::GrownTown();
    const BuildingsOfSettlement first = BuildingsOf(settlement, GlbDetail::Full, &Pool());
    ASSERT_FALSE(first.mDistricts.empty());
    EXPECT_EQ(ChangedOf(first), AllUpTo(first.mDistricts.size()));
    const BuildingsOfSettlement second = BuildingsOf(settlement, GlbDetail::Full, &Pool(), &first);
    EXPECT_EQ(DifferenceOf(first, second), "");
    EXPECT_EQ(ChangedOf(second), std::vector<std::size_t>{});
}

TEST(MakeBuildings, FindsOnlyTheDistrictChangedWhereOneBuildingChanged) {
    const Settlement& settlement = TwoPhases();
    const BuildingsOfSettlement before = BuildingsOf(settlement, GlbDetail::Simpler, &Pool());
    std::size_t withParts = 0;
    for (const DistrictBuildings& district : before.mDistricts) {
        withParts += district.mParts.empty() ? 0U : 1U;
    }
    ASSERT_GE(withParts, 2U);

    // The first Main Building of the last District gets its eaves a metre higher.
    Layout layout = SettlementAccess::LayoutOf(settlement);
    const auto last = static_cast<std::uint32_t>(layout.mDistricts.size() - 1);
    std::optional<std::uint32_t> changedDistrict;
    for (CityGrammar::Detail::Footprint& footprint : layout.mFootprints) {
        const std::uint32_t district =
            layout.mBlocks[layout.mLots[footprint.mLot].mBlock].mDistrict;
        if (district == last &&
            footprint.mPart == CityGrammar::Detail::BuildingPart::MainBuilding) {
            footprint.mEavesHeightGu += MetresToGu(1.0);
            changedDistrict = district;
            break;
        }
    }
    ASSERT_TRUE(changedDistrict.has_value());
    const Settlement changed = WithLayout(settlement, std::move(layout));
    const BuildingsOfSettlement after = BuildingsOf(changed, GlbDetail::Simpler, &Pool(), &before);
    EXPECT_EQ(ChangedOf(after), std::vector<std::size_t>{*changedDistrict});
    EXPECT_NE(after.mDistricts[*changedDistrict].mHash, before.mDistricts[*changedDistrict].mHash);
}

TEST(MakeBuildings, FindsEveryDistrictChangedInAnotherDetail) {
    const Settlement& settlement = *HostSettlements::Village();
    const BuildingsOfSettlement simpler = BuildingsOf(settlement, GlbDetail::Simpler, &Pool());
    for (const GlbDetail detail : {GlbDetail::Full, GlbDetail::WallsAndRoofs}) {
        const BuildingsOfSettlement other = BuildingsOf(settlement, detail, &Pool(), &simpler);
        EXPECT_EQ(ChangedOf(other), AllUpTo(other.mDistricts.size()));
    }
}

TEST(MakeBuildings, FindsADistrictThatWasNotThereChangedAndNeedsNoneThatIsGone) {
    const Settlement& settlement = TwoPhases();
    const Layout& layout = SettlementAccess::LayoutOf(settlement);
    // One District more at the end, of the last Phase, without Blocks and so without buildings.
    Layout more = layout;
    more.mDistricts.push_back(more.mDistricts.back());
    const Settlement withMore = WithLayout(settlement, std::move(more));

    const BuildingsOfSettlement before = BuildingsOf(settlement, GlbDetail::WallsAndRoofs, &Pool());
    const BuildingsOfSettlement after =
        BuildingsOf(withMore, GlbDetail::WallsAndRoofs, &Pool(), &before);
    ASSERT_EQ(after.mDistricts.size(), layout.mDistricts.size() + 1);
    EXPECT_TRUE(after.mDistricts.back().mParts.empty());
    EXPECT_EQ(ChangedOf(after), std::vector<std::size_t>{layout.mDistricts.size()});

    // And back again: the District that is gone has no entry, and no other changed.
    const BuildingsOfSettlement again =
        BuildingsOf(settlement, GlbDetail::WallsAndRoofs, &Pool(), &after);
    ASSERT_EQ(again.mDistricts.size(), layout.mDistricts.size());
    EXPECT_EQ(ChangedOf(again), std::vector<std::size_t>{});
}

TEST(MakeBuildings, GivesEachDistrictAnEntryInASettlementWithoutBuildings) {
    const Settlement& settlement = TwoPhases();
    Layout layout = SettlementAccess::LayoutOf(settlement);
    layout.mFootprints.clear();
    const Settlement empty = WithLayout(settlement, std::move(layout));
    const std::size_t districts = SettlementAccess::LayoutOf(settlement).mDistricts.size();

    const BuildingsOfSettlement before = BuildingsOf(settlement, GlbDetail::WallsAndRoofs, &Pool());
    const BuildingsOfSettlement none =
        BuildingsOf(empty, GlbDetail::WallsAndRoofs, &Pool(), &before);
    ASSERT_EQ(none.mDistricts.size(), districts);
    for (const DistrictBuildings& district : none.mDistricts) {
        EXPECT_TRUE(district.mParts.empty());
    }
    // Every District had buildings before, or had none: only those with buildings changed.
    std::vector<std::size_t> hadParts;
    for (std::size_t d = 0; d < before.mDistricts.size(); ++d) {
        if (!before.mDistricts[d].mParts.empty()) {
            hadParts.push_back(d);
        }
    }
    ASSERT_FALSE(hadParts.empty());
    EXPECT_EQ(ChangedOf(none), hadParts);
    const BuildingsOfSettlement again =
        BuildingsOf(empty, GlbDetail::WallsAndRoofs, &Pool(), &none);
    EXPECT_EQ(ChangedOf(again), std::vector<std::size_t>{});

    // And a Settlement without a District at all.
    const Settlement nothing = WithLayout(settlement, Layout{});
    const BuildingsOfSettlement noDistricts = BuildingsOf(nothing, GlbDetail::Full, nullptr, &none);
    EXPECT_TRUE(noDistricts.mDistricts.empty());
}

TEST(MakeBuildings, FindsTheDistrictChangedWhenOnlyAWallColourChanged) {
    std::string text(HostSettlements::ShippedText("Pre-industrial"));
    // The colours of the village's houses that have no timber framing.
    const std::string_view houses =
        R"({ do = "33%: cream | 25%: white | 17%: ochre | 17%: sand | 8%: rose" },)";
    const std::size_t at = text.find(houses);
    ASSERT_NE(at, std::string::npos);
    ASSERT_LT(at, text.find("[grown_town]"));
    text.replace(at, houses.size(), R"({ do = "brick" },)");

    std::vector<std::string_view> texts;
    for (const CityGrammar::BuiltInRuleFile& file : CityGrammar::BuiltInRuleFiles()) {
        texts.push_back(file.mEra == "Pre-industrial" ? std::string_view(text) : file.mText);
    }
    const CityGrammar::SettlementSettings settings{
        .mSeed = 1,
        .mPhases = {CityGrammar::PhaseSettings{.mEra = "Pre-industrial", .mMainBuildings = 150}}};
    const Result<Settlement> brick = CityGrammar::MakeSettlement(settings, texts, &Pool(), nullptr);
    ASSERT_TRUE(brick.has_value()) << brick.error().mMessage;
    const Settlement& village = *HostSettlements::Village();
    ASSERT_EQ(SettlementAccess::LayoutOf(*brick), SettlementAccess::LayoutOf(village));

    const BuildingsOfSettlement before = BuildingsOf(village, GlbDetail::WallsAndRoofs, &Pool());
    const BuildingsOfSettlement after =
        BuildingsOf(*brick, GlbDetail::WallsAndRoofs, &Pool(), &before);
    ASSERT_EQ(after.mDistricts.size(), 1U);
    EXPECT_EQ(ChangedOf(after), std::vector<std::size_t>{0});
}

TEST(MakeBuildings, GivesTheSameResultOnOneThreadAndOnSeveral) {
    for (const Named& named : HostCases()) {
        SCOPED_TRACE(named.mName);
        const BuildingsOfSettlement one =
            BuildingsOf(*named.mSettlement, GlbDetail::Simpler, nullptr);
        const BuildingsOfSettlement several =
            BuildingsOf(*named.mSettlement, GlbDetail::Simpler, &Pool());
        ShuffledExecutor shuffled(7);
        const BuildingsOfSettlement shuffledMade =
            BuildingsOf(*named.mSettlement, GlbDetail::Simpler, &shuffled);
        EXPECT_FALSE(one.mDistricts.empty());
        EXPECT_EQ(DifferenceOf(one, several), "");
        EXPECT_EQ(DifferenceOf(one, shuffledMade), "");
    }
}

TEST(MakeBuildings, TellsTheStepBuildingsAtItsStartAndItsEnd) {
    std::vector<Progress> heard;
    const auto record = [&heard](const Progress& progress) {
        heard.push_back(progress);
    };
    const Result<BuildingsOfSettlement> made = MakeBuildings(
        *HostSettlements::Village(), GlbDetail::WallsAndRoofs, &Pool(), nullptr, nullptr, record);
    ASSERT_TRUE(made.has_value());
    EXPECT_EQ(heard, (std::vector<Progress>{{.mStep = Step::Buildings, .mShare = 0.0},
                                            {.mStep = Step::Buildings, .mShare = 1.0}}));
}

TEST(MakeBuildings, RejectsADetailThatIsNoneOfItsValues) {
    const Result<BuildingsOfSettlement> made =
        MakeBuildings(*HostSettlements::Village(), static_cast<GlbDetail>(7), nullptr, nullptr);
    ASSERT_FALSE(made.has_value());
    EXPECT_EQ(made.error().mCode, ErrorCode::OutOfRange);
    EXPECT_EQ(made.error().mKeyPath, "detail");
}

TEST(MakeBuildings, GivesTheMistakeOfTheRuleFilesAsMakeGlbDoes) {
    // The Settlement without the Rule Files it was made from: no file has the Era of its Districts.
    const Settlement& village = *HostSettlements::Village();
    SettlementOrigin origin = SettlementAccess::OriginOf(village);
    origin.mRuleFiles.clear();
    const Settlement without =
        SettlementAccess::Make(SettlementAccess::LayoutOf(village), std::move(origin));
    const Result<BuildingsOfSettlement> made =
        MakeBuildings(without, GlbDetail::Simpler, &Pool(), nullptr);
    const Result<std::vector<std::uint8_t>> glb =
        CityGrammar::MakeGlb(without, {.mDetail = GlbDetail::Simpler}, &Pool(), nullptr);
    ASSERT_FALSE(made.has_value());
    ASSERT_FALSE(glb.has_value());
    EXPECT_EQ(made.error().mCode, ErrorCode::OutOfRange);
    EXPECT_EQ(made.error().mCode, glb.error().mCode);
    EXPECT_EQ(made.error().mMessage, glb.error().mMessage);
    EXPECT_EQ(made.error().mKeyPath, glb.error().mKeyPath);
}

TEST(MakeBuildings, MakesNothingWhenStoppedBeforeItStartsAndLeavesTheLastResult) {
    const Settlement& settlement = *HostSettlements::Village();
    const BuildingsOfSettlement last = BuildingsOf(settlement, GlbDetail::Simpler, &Pool());
    const BuildingsOfSettlement copy = BuildingsOf(settlement, GlbDetail::Simpler, &Pool());
    const std::atomic<bool> stop = true;
    std::size_t calls = 0;
    const auto count = [&calls](const Progress&) {
        ++calls;
    };
    const Result<BuildingsOfSettlement> made =
        MakeBuildings(settlement, GlbDetail::Simpler, &Pool(), nullptr, &last, count, &stop);
    ASSERT_FALSE(made.has_value());
    EXPECT_EQ(made.error().mCode, ErrorCode::Stopped);
    EXPECT_EQ(calls, 0U);
    EXPECT_EQ(DifferenceOf(last, copy), "");
}

TEST(MakeBuildings, StopsWhenTheHostHearsOfTheStep) {
    for (std::size_t stopAt = 0; stopAt < 2; ++stopAt) {
        SCOPED_TRACE(std::format("stopped at progress {}", stopAt));
        std::atomic<bool> stop = false;
        std::size_t calls = 0;
        const auto stopper = [&](const Progress&) {
            if (calls++ == stopAt) {
                stop.store(true);
            }
        };
        const Result<BuildingsOfSettlement> made =
            MakeBuildings(*HostSettlements::Village(), GlbDetail::WallsAndRoofs, &Pool(), nullptr,
                          nullptr, stopper, &stop);
        ASSERT_FALSE(made.has_value());
        EXPECT_EQ(made.error().mCode, ErrorCode::Stopped);
        EXPECT_EQ(calls, stopAt + 1);
    }
}

TEST(MakeBuildings, StopsSoonWhenATaskSetsTheFlagAndLeavesTheLastResultUsable) {
    const Settlement& settlement = *HostSettlements::GrownTown();
    const BuildingsOfSettlement last = BuildingsOf(settlement, GlbDetail::Full, &Pool());
    const BuildingsOfSettlement copy = BuildingsOf(settlement, GlbDetail::Full, &Pool());
    std::atomic<bool> never = false;
    StoppingExecutor counting(never, static_cast<std::size_t>(-1));
    ASSERT_TRUE(MakeBuildings(settlement, GlbDetail::Full, &counting, nullptr).has_value());
    const std::size_t tasks = counting.Tasks();
    ASSERT_GT(tasks, 100U);
    std::size_t checked = 0;
    // From the first task of the buildings to the last of the comparison.
    for (std::size_t stopAt = 0; stopAt < tasks; stopAt += tasks / 9) {
        SCOPED_TRACE(std::format("stopped at task {} of {}", stopAt, tasks));
        Clock::duration shortest = Clock::duration::max();
        for (int tries = 0; tries < kStopTries && shortest >= kStopWithin; ++tries) {
            std::atomic<bool> stop = false;
            StoppingExecutor executor(stop, stopAt);
            const Result<BuildingsOfSettlement> made =
                MakeBuildings(settlement, GlbDetail::Full, &executor, nullptr, &last, {}, &stop);
            const Clock::time_point returned = Clock::now();
            ASSERT_FALSE(made.has_value());
            EXPECT_EQ(made.error().mCode, ErrorCode::Stopped);
            const std::optional<Clock::time_point> stoppedAt = executor.StoppedAt();
            ASSERT_TRUE(stoppedAt.has_value());
            shortest = std::min(shortest, returned - *stoppedAt);
        }
        EXPECT_LT(shortest, kStopWithin);
        ++checked;
    }
    // And at the last task of all.
    std::atomic<bool> stop = false;
    StoppingExecutor executor(stop, tasks - 1);
    const Result<BuildingsOfSettlement> made =
        MakeBuildings(settlement, GlbDetail::Full, &executor, nullptr, &last, {}, &stop);
    ASSERT_FALSE(made.has_value());
    EXPECT_EQ(made.error().mCode, ErrorCode::Stopped);
    EXPECT_GE(checked, 9U);

    // The last result is as it was, and still tells what changed.
    EXPECT_EQ(DifferenceOf(last, copy), "");
    const BuildingsOfSettlement again = BuildingsOf(settlement, GlbDetail::Full, &Pool(), &last);
    EXPECT_EQ(ChangedOf(again), std::vector<std::size_t>{});
}

} // namespace
