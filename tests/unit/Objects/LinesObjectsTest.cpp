#include "Objects/LinesObjects.hpp"

#include "Facades/Facade.hpp"
#include "Geometry/Clipper.hpp"
#include "Geometry/Grid.hpp"
#include "Growth/RiverAndRailway.hpp"
#include "Layout/Layout.hpp"
#include "Layout/Passages.hpp"
#include "Layout/StreetLand.hpp"
#include "Objects/GroundObjects.hpp"
#include "Settlement/SettlementAccess.hpp"
#include "fakes/FakeExecutors.hpp"
#include "fakes/RecordingLogSink.hpp"
#include "unit/Growth/LinesVillages.hpp"
#include "unit/Objects/GroundChecks.hpp"
#include "unit/Objects/GroundLayouts.hpp"
#include "unit/Objects/LinesChecks.hpp"
#include "unit/Objects/LinesLayouts.hpp"

#include <CityGrammar/Executor.hpp>
#include <CityGrammar/Export.hpp>
#include <CityGrammar/Result.hpp>
#include <CityGrammar/Settlement.hpp>
#include <CityGrammar/SettlementSettings.hpp>

#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <format>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

// The river and the railway of a Layout in 3D: each part at its height, in its colour and with its
// size on Layouts made by hand, and everything the ticket (#305) asks of all of them on many
// villages.

namespace {

using CityGrammar::CompassSide;
using CityGrammar::ErrorCode;
using CityGrammar::Result;
using CityGrammar::Detail::BooleanOperation;
using CityGrammar::Detail::FacadeMesh;
using CityGrammar::Detail::GroundObjects;
using CityGrammar::Detail::Layout;
using CityGrammar::Detail::MakeGroundObjects;
using CityGrammar::Detail::Path;
using CityGrammar::Detail::Rings;
using CityGrammar::Testing::RecordingLogSink;
using CityGrammar::Testing::ShuffledExecutor;
using CityGrammar::Testing::StoppingExecutor;
using LinesChecks::AreaFromAbove;
using LinesChecks::AreaOf;
using LinesChecks::BodiesOf;
using LinesChecks::Body;
using LinesChecks::Corner;
using LinesChecks::Measured;
using LinesChecks::Of;
using LinesChecks::RailwayParts;
using LinesChecks::RiverParts;
using LinesChecks::Triangle;
using LinesChecks::Triangles;
using LinesLayouts::At;
using LinesLayouts::Band;
using LinesLayouts::kBigCity;
using LinesLayouts::kVillage;
using LinesLayouts::Rectangle;

// Rounding to the grid moves a corner by up to half a millimetre, so sizes agree to this.
constexpr double kSizeM = 0.002;
// Areas of parts hundreds of metres long agree to this, in square metres.
constexpr double kAreaSquareM = 0.5;

// How far the lines of these Layouts reach, in metres: far beyond the fields.
constexpr double kFarM = 4600.0;

// The District of these Layouts, and the river and the railway beside it, which run from the south
// to the north at these distances from the Centre.
constexpr double kDistrictHalfM = 100.0;
constexpr double kRiverEastM = LinesLayouts::kCrossedEastM;
constexpr double kRailwayEastM = -160.0;
// The fields reach 150 m beyond the District to the north and to the south.
constexpr double kFieldsHighM = 500.0;
constexpr double kStreetWideM = 8.0;

Layout DistrictOf(std::string_view rank) {
    return LinesLayouts::Empty(
        rank, {Rectangle(-kDistrictHalfM, -kDistrictHalfM, kDistrictHalfM, kDistrictHalfM)});
}

// A District with a river `wideM` wide, which one street crosses straight.
Layout RiverWithStreet(std::string_view rank, double wideM) {
    Layout layout = DistrictOf(rank);
    LinesLayouts::AddStreet(layout, {At(0.0, 0.0), At(300.0, 0.0)}, kStreetWideM);
    LinesLayouts::AddRiver(layout, {At(kRiverEastM, -kFarM), At(kRiverEastM, kFarM)}, wideM);
    return layout;
}

// A District with a railway along `line`, which one street along `street` crosses.
Layout RailwayWithStreet(std::string_view rank, Path line, Path street) {
    Layout layout = DistrictOf(rank);
    LinesLayouts::AddStreet(layout, std::move(street), kStreetWideM);
    LinesLayouts::AddRailway(layout, std::move(line));
    return layout;
}

// The ground of `layout` with its lines, after the check of every Layout, with nothing logged.
GroundObjects MadeAndChecked(const Layout& layout) {
    RecordingLogSink sink;
    GroundObjects objects = MakeGroundObjects(layout, nullptr, &sink).value();
    EXPECT_TRUE(sink.Records().empty()) << sink.Records().front().mMessage;
    Measured measured;
    EXPECT_EQ(LinesChecks::FaultOf(layout, LinesChecks::WithoutLinesOf(layout), objects, measured),
              "");
    return objects;
}

RiverParts RiverOf(const GroundObjects& objects) {
    return LinesChecks::RiverPartsOf(LinesChecks::TrianglesOf(objects.mRiver));
}

RailwayParts RailwayOf(const GroundObjects& objects, bool embankment) {
    return LinesChecks::RailwayPartsOf(LinesChecks::TrianglesOf(objects.mRailway), embankment);
}

// The area of the ground in `colour` 3 cm below the streets, in square metres.
double BesideM2(const GroundObjects& objects, std::string_view colour) {
    return AreaOf(LinesChecks::At(LinesChecks::TrianglesOf(objects.mGround), colour, {-0.03}));
}

// Checks that `body` fills the box from `lowest` to `highest`.
void ExpectBox(const Body& body, const Corner& lowest, const Corner& highest) {
    EXPECT_NEAR(body.mLowest.mEast, lowest.mEast, kSizeM);
    EXPECT_NEAR(body.mLowest.mNorth, lowest.mNorth, kSizeM);
    EXPECT_NEAR(body.mLowest.mUp, lowest.mUp, 1e-5);
    EXPECT_NEAR(body.mHighest.mEast, highest.mEast, kSizeM);
    EXPECT_NEAR(body.mHighest.mNorth, highest.mNorth, kSizeM);
    EXPECT_NEAR(body.mHighest.mUp, highest.mUp, 1e-5);
    EXPECT_NEAR(body.mVolumeCubicM,
                (highest.mEast - lowest.mEast) * (highest.mNorth - lowest.mNorth) *
                    (highest.mUp - lowest.mUp),
                0.2);
}

// The bodies of `triangles` from the west to the east, then from the south to the north.
std::vector<Body> Sorted(const Triangles& triangles) {
    std::vector<Body> bodies = BodiesOf(triangles);
    std::ranges::sort(bodies, [](const Body& a, const Body& b) {
        return std::pair{std::round(a.mLowest.mEast), a.mLowest.mNorth} <
               std::pair{std::round(b.mLowest.mEast), b.mLowest.mNorth};
    });
    return bodies;
}

double SquareM(const Rings& rings) {
    return LinesChecks::SquareMetresOf(rings);
}

Rings Shared(const Rings& a, const Rings& b) {
    return LinesChecks::Combined(BooleanOperation::Intersection, a, b);
}

// ---------- Four Settlements without lines ----------

constexpr std::uint64_t kStart = 0xcbf29ce484222325ULL;

std::uint64_t HashByte(std::uint64_t hash, std::uint8_t byte) {
    return (hash ^ byte) * 0x100000001b3ULL;
}

std::uint64_t HashWord(std::uint64_t hash, std::uint32_t word) {
    for (unsigned shift = 0; shift < 32U; shift += 8U) {
        hash = HashByte(hash, static_cast<std::uint8_t>((word >> shift) & 0xffU));
    }
    return hash;
}

// Folds the points, the triangles and the parts of `mesh` into `hash` (FNV-1a).
std::uint64_t HashMesh(std::uint64_t hash, const FacadeMesh& mesh) {
    for (const auto& point : mesh.mPoints) {
        for (const float value : point.mPosition) {
            hash = HashWord(hash, std::bit_cast<std::uint32_t>(value));
        }
    }
    for (const auto& triangle : mesh.mTriangles) {
        for (const std::uint32_t index : triangle) {
            hash = HashWord(hash, index);
        }
    }
    for (const auto& part : mesh.mParts) {
        hash = HashWord(hash, static_cast<std::uint32_t>(part.mColour));
        hash = HashWord(hash, static_cast<std::uint32_t>(part.mTriangleCount));
    }
    return hash;
}

// The hashes of the ground with its walls, and of the whole GLB file, of a Settlement.
struct Pinned {
    std::string_view mName;
    std::uint64_t mGround = 0;
    std::uint64_t mFile = 0;
};

// As they were before a Layout's river and railway came into the ground (bd75f5d), with the seed 1.
constexpr std::array<Pinned, 4> kPinned = {{
    {.mName = "village", .mGround = 0x25a213365b455fd5ULL, .mFile = 0xb2e05ba539dead5bULL},
    {.mName = "green_village", .mGround = 0x075f19263f559eedULL, .mFile = 0xc44e4e7493420638ULL},
    {.mName = "grown_town", .mGround = 0x218f2d6f13726e70ULL, .mFile = 0x7702dfeb5855db60ULL},
    {.mName = "planned_town", .mGround = 0x9c58ac0e2048f429ULL, .mFile = 0xe39ed95474d8986eULL},
}};

// ---------- Many villages ----------

constexpr std::uint64_t kVillageSeeds = 20;
constexpr std::array<double, 3> kWidthsM = {8.0, 45.0, 100.0};

// Checks the villages of 150 with every seed and width and both looks, their river on `side`.
void CheckVillages(CompassSide side) {
    CityGrammar::ThreadPool pool(4);
    Measured measured;
    std::size_t layouts = 0;
    std::size_t railways = 0;
    for (std::uint64_t seed = 0; seed < kVillageSeeds; ++seed) {
        const std::optional<LinesVillages::FirstPhase> phase =
            LinesVillages::FirstPhaseOf(LinesVillages::MadeVillage(150, seed).value_or(Layout{}));
        ASSERT_TRUE(phase.has_value());
        const LinesChecks::WithoutLines own = LinesChecks::WithoutLinesOf(phase->mLayout);
        for (const double widthM : kWidthsM) {
            for (const std::string_view rank : {kVillage, kBigCity}) {
                SCOPED_TRACE(std::format("seed {}, {} m, {}", seed, widthM, rank));
                const std::optional<Layout> layout =
                    LinesVillages::WithLines(*phase, seed, side, widthM, rank);
                ASSERT_TRUE(layout.has_value());
                RecordingLogSink sink;
                const GroundObjects objects = MakeGroundObjects(*layout, &pool, &sink).value();
                EXPECT_TRUE(sink.Records().empty()) << sink.Records().front().mMessage;
                // A line may run past the fields.
                const auto inFields = [&own](const Rings& land) {
                    return SquareM(Shared(land, {own.mFields})) > 0.0;
                };
                EXPECT_EQ(objects.mRiver.mTriangles.empty(), !inFields(layout->mRiver->mWater));
                EXPECT_EQ(
                    objects.mRailway.mTriangles.empty(),
                    !inFields(CityGrammar::Detail::VisibleRailway(*layout).value_or(Rings{})));
                railways += objects.mRailway.mTriangles.empty() ? 0U : 1U;
                EXPECT_EQ(LinesChecks::FaultOf(*layout, own, objects, measured), "");
                ++layouts;
            }
        }
    }
    EXPECT_EQ(layouts, kVillageSeeds * kWidthsM.size() * 2);
    // The villages have what the check looks at.
    EXPECT_GT(railways, layouts / 2);
    EXPECT_GT(measured.mStreetBridges, 0U);
    EXPECT_GT(measured.mPiers, 0U);
    std::printf("%zu Layouts: %zu bridges of streets, %zu of the railway, %zu piers; at most "
                "%.3f m2 overlap, %.3f m2 lie over the cut, %.3f m2 are uncovered, and %.5f %% of "
                "the fields are missing.\n",
                layouts, measured.mStreetBridges, measured.mRailwayBridges, measured.mPiers,
                measured.mOverlapSquareM, measured.mOverCutSquareM, measured.mUncoveredSquareM,
                measured.mMissingShare * 100.0);
}

// How many seeds of each made Settlement get a river, from 1 on.
constexpr std::uint64_t kRiverSeeds = 5;
constexpr std::array<CompassSide, 4> kSides = {CompassSide::North, CompassSide::East,
                                               CompassSide::South, CompassSide::West};

// Checks `settlement` made with a river, for every seed and width and both looks, with the sides
// taken in turn.
void CheckMadeWithRiver(const GroundLayouts::SettlementCase& settlement) {
    CityGrammar::ThreadPool pool(4);
    Measured measured;
    std::size_t made = 0;
    for (std::uint64_t seed = 1; seed <= kRiverSeeds; ++seed) {
        for (const double widthM : kWidthsM) {
            const CompassSide side = kSides.at(made % kSides.size());
            ++made;
            SCOPED_TRACE(std::format("{}, seed {}, {} m, side {}", settlement.mName, seed, widthM,
                                     static_cast<int>(side)));
            const auto withRiver = GroundLayouts::MakeOne(
                settlement, seed, &pool,
                CityGrammar::RiverSettings{.mSide = side, .mWidthM = widthM});
            ASSERT_TRUE(withRiver.has_value()) << withRiver.error().mMessage;
            Layout layout = CityGrammar::Detail::LayoutOf(*withRiver);
            ASSERT_TRUE(layout.mRiver.has_value());
            const LinesChecks::WithoutLines own = LinesChecks::WithoutLinesOf(layout);
            for (const std::string_view rank : {kVillage, kBigCity}) {
                SCOPED_TRACE(rank);
                layout.mPhases.back().mRank = std::string(rank);
                RecordingLogSink sink;
                const GroundObjects objects = MakeGroundObjects(layout, &pool, &sink).value();
                EXPECT_TRUE(sink.Records().empty()) << sink.Records().front().mMessage;
                EXPECT_FALSE(objects.mRiver.mTriangles.empty());
                EXPECT_TRUE(objects.mRailway.mTriangles.empty());
                EXPECT_EQ(LinesChecks::FaultOf(layout, own, objects, measured), "");
            }
        }
    }
    std::printf("%zu Settlements with a river: %zu bridges of streets, %zu piers; at most %.3f m2 "
                "overlap, %.3f m2 lie over the cut, %.3f m2 are uncovered, and %.5f %% of the "
                "fields are missing.\n",
                made, measured.mStreetBridges, measured.mPiers, measured.mOverlapSquareM,
                measured.mOverCutSquareM, measured.mUncoveredSquareM,
                measured.mMissingShare * 100.0);
}

bool Same(const FacadeMesh& a, const FacadeMesh& b) {
    return HashMesh(kStart, a) == HashMesh(kStart, b) && a.mPoints.size() == b.mPoints.size();
}

} // namespace

// ---------- The river ----------

TEST(LinesObjects, AGreenBankHasASlopeOnBothSidesOfTheWater) {
    for (const double wideM : {20.0, 40.0, 60.0}) {
        SCOPED_TRACE(wideM);
        const Layout layout = RiverWithStreet(kVillage, wideM);
        const GroundObjects objects = MadeAndChecked(layout);
        const RiverParts parts = RiverOf(objects);
        EXPECT_NEAR(AreaOf(parts.mWater), wideM * kFieldsHighM, kAreaSquareM);
        EXPECT_NEAR(AreaFromAbove(parts.mSlopes), 2.0 * 7.0 * kFieldsHighM, kAreaSquareM);
        // From the water at -3 m up to the Bank at -3 cm, over 7 m from the edge of the water on.
        for (const Triangle& triangle : parts.mSlopes) {
            for (const Corner& corner : triangle.mCorners) {
                const double besideM = std::abs(corner.mEast - kRiverEastM) - (wideM / 2.0);
                EXPECT_NEAR(corner.mUp, -3.0 + (2.97 * besideM / 7.0), kSizeM);
            }
        }
        EXPECT_TRUE(parts.mWalls.empty());
        // The Bank beside the slopes, but for the street.
        const double halfLandM = CityGrammar::Detail::RiverValues(false, wideM).mHalfLandM;
        EXPECT_NEAR(BesideM2(objects, "park"),
                    2.0 * (halfLandM - (wideM / 2.0) - 7.0) * (kFieldsHighM - kStreetWideM),
                    kAreaSquareM);
        EXPECT_EQ(BesideM2(objects, "square"), 0.0);
        EXPECT_TRUE(objects.mRailway.mTriangles.empty());
    }
}

TEST(LinesObjects, AStreetCrossesTheCutOnABridgeWithPiersInWideWater) {
    struct Case {
        double mWideM = 0.0;
        // The middles of the piers, from the middle of the water.
        std::vector<double> mPiersM;
    };
    for (const Case& each :
         {Case{20.0, {}}, Case{25.0, {}}, Case{40.0, {-40.0 / 6.0, 40.0 / 6.0}},
          Case{55.0, {-55.0 / 4.0, 0.0, 55.0 / 4.0}}, Case{60.0, {-15.0, 0.0, 15.0}}}) {
        SCOPED_TRACE(each.mWideM);
        const RiverParts parts = RiverOf(MadeAndChecked(RiverWithStreet(kVillage, each.mWideM)));
        const double halfCutM = (each.mWideM / 2.0) + 7.0;
        const std::vector<Body> bridges = Sorted(parts.mBridges);
        ASSERT_EQ(bridges.size(), 1U);
        ExpectBox(bridges[0], {kRiverEastM - halfCutM, -4.0, -1.0},
                  {kRiverEastM + halfCutM, 4.0, 0.0});
        // Its top is the street; its underside and its sides are concrete.
        const double topSquareM = 2.0 * halfCutM * kStreetWideM;
        EXPECT_NEAR(AreaOf(Of(parts.mBridges, "street")), topSquareM, 0.1);
        EXPECT_NEAR(AreaOf(Of(parts.mBridges, "concrete")),
                    topSquareM + (2.0 * ((2.0 * halfCutM) + kStreetWideM)), 0.1);

        const std::vector<Body> piers = Sorted(parts.mPiers);
        ASSERT_EQ(piers.size(), each.mPiersM.size());
        for (std::size_t i = 0; i < piers.size(); ++i) {
            const double eastM = kRiverEastM + each.mPiersM[i];
            ExpectBox(piers[i], {eastM - 1.0, -3.0, -3.0}, {eastM + 1.0, 3.0, -1.0});
        }
    }
}

TEST(LinesObjects, AQuayHasAWallAndTheSlopeBesideItEndsWithOne) {
    // The Bank is a quay up to 34 + 20 + 4 = 58 m from the District: all of the near side of the
    // cut between 158 m to the south and to the north, and none of the far side.
    const GroundObjects objects = MadeAndChecked(RiverWithStreet(kBigCity, 40.0));
    const RiverParts parts = RiverOf(objects);
    EXPECT_NEAR(AreaOf(parts.mWater), 40.0 * kFieldsHighM, kAreaSquareM);
    EXPECT_NEAR(AreaFromAbove(parts.mSlopes), 7.0 * (kFieldsHighM + (kFieldsHighM - 316.0)),
                kAreaSquareM);
    Triangles quay;
    Triangles ends;
    for (const Triangle& triangle : parts.mWalls) {
        const bool alongWater = std::ranges::all_of(triangle.mCorners, [](const Corner& corner) {
            return std::abs(corner.mEast - (kRiverEastM - 20.0)) < kSizeM;
        });
        (alongWater ? quay : ends).push_back(triangle);
    }
    EXPECT_NEAR(AreaOf(quay), 2.97 * 316.0, kAreaSquareM);
    for (const Triangle& triangle : quay) {
        EXPECT_NEAR(triangle.mNormal.mEast, 1.0, 1e-5) << "it looks over the water";
        for (const Corner& corner : triangle.mCorners) {
            EXPECT_TRUE(LinesChecks::SameHeight(corner.mUp, -3.0) ||
                        LinesChecks::SameHeight(corner.mUp, -0.03));
            EXPECT_LE(std::abs(corner.mNorth), 158.0 + kSizeM);
        }
    }
    // Two ends, each the triangle over a slope, looking over it, away from the quay.
    EXPECT_NEAR(AreaOf(ends), 2.0 * 7.0 * 2.97 / 2.0, 0.1);
    for (const Triangle& triangle : ends) {
        const double north = triangle.mCorners[0].mNorth;
        EXPECT_NEAR(std::abs(north), 158.0, 2.0 * kSizeM);
        EXPECT_NEAR(triangle.mNormal.mNorth, north > 0.0 ? 1.0 : -1.0, 1e-3);
    }
    // The quay beside the water, 34 m wide, but for the street.
    EXPECT_NEAR(BesideM2(objects, "square"), 34.0 * (316.0 - kStreetWideM), kAreaSquareM);
    // The bridge begins at the wall and ends at the top of the far slope.
    const std::vector<Body> bridges = Sorted(parts.mBridges);
    ASSERT_EQ(bridges.size(), 1U);
    ExpectBox(bridges[0], {kRiverEastM - 20.0, -4.0, -1.0}, {kRiverEastM + 27.0, 4.0, 0.0});
    EXPECT_EQ(BodiesOf(parts.mPiers).size(), 2U);
}

TEST(LinesObjects, WithDistrictsOnBothSidesBothBanksAreQuays) {
    Layout layout = RiverWithStreet(kBigCity, 40.0);
    layout.mDistricts.push_back({.mOutline = {Rectangle(220.0, -100.0, 420.0, 100.0)}});
    const RiverParts parts = RiverOf(MadeAndChecked(layout));
    EXPECT_NEAR(AreaFromAbove(parts.mSlopes), 2.0 * 7.0 * (kFieldsHighM - 316.0), kAreaSquareM);
    EXPECT_NEAR(AreaOf(parts.mWalls), (2.0 * 2.97 * 316.0) + (4.0 * 7.0 * 2.97 / 2.0),
                kAreaSquareM);
    const std::vector<Body> bridges = Sorted(parts.mBridges);
    ASSERT_EQ(bridges.size(), 1U);
    ExpectBox(bridges[0], {kRiverEastM - 20.0, -4.0, -1.0}, {kRiverEastM + 20.0, 4.0, 0.0});
}

TEST(LinesObjects, AStreetThatEndsOverTheCutGetsTheBridgeThatItsLandCovers) {
    const auto bridgesOf = [](double endEastM) {
        Layout layout = DistrictOf(kVillage);
        LinesLayouts::AddStreet(layout, {At(0.0, 0.0), At(endEastM, 0.0)}, kStreetWideM);
        LinesLayouts::AddRiver(layout, {At(kRiverEastM, -kFarM), At(kRiverEastM, kFarM)}, 40.0);
        return Sorted(RiverOf(MadeAndChecked(layout)).mBridges);
    };
    // It ends in the middle of the water, on the slope, at the edge of the cut, and beyond it by
    // less than anyone sees.
    const std::vector<Body> water = bridgesOf(kRiverEastM);
    ASSERT_EQ(water.size(), 1U);
    ExpectBox(water[0], {kRiverEastM - 27.0, -4.0, -1.0}, {kRiverEastM, 4.0, 0.0});
    const std::vector<Body> slope = bridgesOf(kRiverEastM - 24.0);
    ASSERT_EQ(slope.size(), 1U);
    ExpectBox(slope[0], {kRiverEastM - 27.0, -4.0, -1.0}, {kRiverEastM - 24.0, 4.0, 0.0});
    EXPECT_TRUE(bridgesOf(kRiverEastM - 27.0).empty());
    EXPECT_TRUE(bridgesOf(kRiverEastM - 26.998).empty());
}

// ---------- The railway ----------

namespace {

// A street across a railway: straight, at a slant, or where the railway bends.
struct Crossing {
    std::string_view mName;
    Path mLine;
    Path mStreet;
};

std::vector<Crossing> Crossings() {
    const Path straight = {At(kRailwayEastM, -kFarM), At(kRailwayEastM, kFarM)};
    return {{.mName = "straight", .mLine = straight, .mStreet = {At(0.0, 0.0), At(-300.0, 0.0)}},
            {.mName = "slant", .mLine = straight, .mStreet = {At(0.0, 0.0), At(-300.0, -170.0)}},
            {.mName = "bend",
             .mLine = {At(kRailwayEastM, -kFarM), At(kRailwayEastM, 0.0),
                       At(kRailwayEastM - 1900.0, kFarM)},
             .mStreet = {At(0.0, 0.0), At(-300.0, 0.0)}}};
}

// The land of a railway along `line`, `wideM` wide, within the fields of `layout`.
Rings BandInFields(const Layout& layout, const Path& line, double wideM) {
    return Shared(Band(line, wideM / 2.0), {LinesChecks::WithoutLinesOf(layout).mFields});
}

Rings StreetsOf(const Layout& layout) {
    return CityGrammar::Detail::StreetLand(layout.mStreets).value_or(Rings{});
}

} // namespace

TEST(LinesObjects, OnTheGroundTheRailwayHasABedThatStreetsCross) {
    for (const Crossing& crossing : Crossings()) {
        SCOPED_TRACE(crossing.mName);
        const Layout layout = RailwayWithStreet(kVillage, crossing.mLine, crossing.mStreet);
        const GroundObjects objects = MadeAndChecked(layout);
        const RailwayParts parts = RailwayOf(objects, false);
        const Rings band = BandInFields(layout, crossing.mLine, 12.0);
        const Rings passage = Shared(band, StreetsOf(layout));
        ASSERT_GT(SquareM(passage), 90.0);
        // The bed lies at 0, beside the street.
        EXPECT_NEAR(AreaOf(parts.mBed), SquareM(band) - SquareM(passage), kAreaSquareM);
        EXPECT_LT(SquareM(Shared(LinesChecks::RingsOf(parts.mBed), StreetsOf(layout))), 0.05);
        EXPECT_TRUE(parts.mBridges.empty());
        EXPECT_TRUE(parts.mPiers.empty());
        EXPECT_TRUE(parts.mEmbankment.empty());
        EXPECT_TRUE(objects.mRiver.mTriangles.empty());

        // The rails: 15 cm high beside the street, and flat 1 cm above it.
        Rings rails;
        for (const double besideM : {-2.25 - 0.72, -2.25 + 0.72, 2.25 - 0.72, 2.25 + 0.72}) {
            const Rings outer = Band(crossing.mLine, std::abs(besideM) + 0.05);
            const Rings inner = Band(crossing.mLine, std::abs(besideM) - 0.05);
            const Rings both = LinesChecks::Combined(BooleanOperation::Difference, outer, inner);
            rails.insert(rails.end(), both.begin(), both.end());
        }
        rails = Shared(LinesChecks::Combined(BooleanOperation::Union, rails, {}),
                       {LinesChecks::WithoutLinesOf(layout).mFields});
        const double onStreet = SquareM(Shared(rails, StreetsOf(layout)));
        const Triangles high = LinesChecks::At(parts.mRails, "dark_frame", {0.15});
        const Triangles flat = LinesChecks::At(parts.mRails, "dark_frame", {0.01});
        // The grid rounds their 10 cm by up to 1 mm.
        EXPECT_NEAR(AreaOf(flat), onStreet, 0.01 * onStreet);
        EXPECT_NEAR(AreaOf(high), SquareM(rails) - onStreet, 0.01 * SquareM(rails));
        EXPECT_NEAR(SquareM(Shared(LinesChecks::RingsOf(high), rails)), AreaOf(high),
                    0.01 * AreaOf(high));
        // Their sides stand on the bed.
        const Triangles sides = LinesChecks::At(parts.mRails, "dark_frame", {0.0, 0.15});
        EXPECT_EQ(sides.size() + flat.size(), parts.mRails.size());
        const double railsM = 4.0 * (SquareM(band) - SquareM(passage)) / 12.0;
        EXPECT_NEAR(AreaOf(sides) - AreaOf(high), 2.0 * 0.15 * railsM, 1.0);
        // The railway's land beside it all is as wide as the Layout says.
        EXPECT_NEAR(
            BesideM2(objects, "land"),
            SquareM(Shared(layout.mRailway->mLand, {LinesChecks::WithoutLinesOf(layout).mFields})) +
                (4.0 * kDistrictHalfM * kDistrictHalfM),
            kAreaSquareM);
    }
}

TEST(LinesObjects, StreetsPassUnderAnEmbankment) {
    for (const Crossing& crossing : Crossings()) {
        SCOPED_TRACE(crossing.mName);
        const Layout layout = RailwayWithStreet(kBigCity, crossing.mLine, crossing.mStreet);
        const RailwayParts parts = RailwayOf(MadeAndChecked(layout), true);
        const Rings streets = StreetsOf(layout);
        const Rings bottom = BandInFields(layout, crossing.mLine, 26.0);
        const Rings top = BandInFields(layout, crossing.mLine, 9.5);
        // The embankment is there beside the street, and only there.
        EXPECT_NEAR(AreaFromAbove(Of(parts.mEmbankment, "gravel")),
                    SquareM(top) - SquareM(Shared(top, streets)), kAreaSquareM);
        EXPECT_NEAR(AreaFromAbove(Of(parts.mEmbankment, "park")),
                    (SquareM(bottom) - SquareM(Shared(bottom, streets))) -
                        (SquareM(top) - SquareM(Shared(top, streets))),
                    kAreaSquareM);
        EXPECT_LT(SquareM(Shared(LinesChecks::RingsOf(Of(parts.mEmbankment, "park")), streets)),
                  0.05);
        for (const Triangle& triangle : parts.mEmbankment) {
            for (const Corner& corner : triangle.mCorners) {
                EXPECT_GE(corner.mUp, -1e-5);
                EXPECT_LE(corner.mUp, 5.5 + 1e-5);
            }
        }
        EXPECT_EQ(BodiesOf(parts.mEmbankment).size(), 2U);
        // The bridge goes on over the street, 4.5 m above it.
        const std::vector<Body> bridges = BodiesOf(parts.mBridges);
        ASSERT_EQ(bridges.size(), 1U);
        EXPECT_NEAR(bridges[0].mLowest.mUp, 4.5, 1e-5);
        EXPECT_NEAR(bridges[0].mHighest.mUp, 5.5, 1e-5);
        const double over = SquareM(Shared(top, streets));
        EXPECT_NEAR(AreaOf(Of(parts.mBridges, "gravel")), over, 0.1);
        EXPECT_NEAR(bridges[0].mVolumeCubicM, over, 0.1);
        EXPECT_TRUE(parts.mPiers.empty());
        EXPECT_TRUE(parts.mBed.empty());
        // The rails lie on all of it.
        const Triangles rails = LinesChecks::At(parts.mRails, "dark_frame", {5.65});
        EXPECT_NEAR(AreaOf(rails), 0.4 * SquareM(top) / 9.5, 1.0);
        for (const Triangle& triangle : parts.mRails) {
            EXPECT_TRUE(LinesChecks::LiesAt(triangle, std::array{5.5, 5.65}));
        }
        if (crossing.mName == "straight") {
            // A wall on each side of the street and at both ends, each as large as the embankment
            // is across.
            EXPECT_NEAR(AreaOf(Of(parts.mEmbankment, "concrete")), 4.0 * 5.5 * (26.0 + 9.5) / 2.0,
                        0.2);
            EXPECT_NEAR(bridges[0].mLowest.mNorth, -4.0, kSizeM);
            EXPECT_NEAR(bridges[0].mHighest.mNorth, 4.0, kSizeM);
        }
    }
}

TEST(LinesObjects, PassagesLessThanAMetreApartShareOneGap) {
    const auto partsOf = [](double betweenM) {
        Layout layout = DistrictOf(kBigCity);
        for (const double north : {0.0, kStreetWideM + betweenM}) {
            LinesLayouts::AddStreet(layout, {At(0.0, north), At(-300.0, north)}, kStreetWideM);
        }
        LinesLayouts::AddRailway(layout, {At(kRailwayEastM, -kFarM), At(kRailwayEastM, kFarM)});
        return RailwayOf(MadeAndChecked(layout), true);
    };
    for (const double betweenM : {-2.0, 0.0, 0.5, 0.95}) {
        SCOPED_TRACE(betweenM);
        const RailwayParts shared = partsOf(betweenM);
        const std::vector<Body> bridges = BodiesOf(shared.mBridges);
        ASSERT_EQ(bridges.size(), 1U);
        ExpectBox(bridges[0], {kRailwayEastM - 4.75, -4.0, 4.5},
                  {kRailwayEastM + 4.75, 12.0 + betweenM, 5.5});
        EXPECT_EQ(BodiesOf(shared.mEmbankment).size(), 2U);
    }
    const RailwayParts apart = partsOf(1.05);
    EXPECT_EQ(BodiesOf(apart.mBridges).size(), 2U);
    EXPECT_EQ(BodiesOf(apart.mEmbankment).size(), 3U);
}

TEST(LinesObjects, TheRailwayCrossesTheRiverOnABridge) {
    for (const bool embankment : {false, true}) {
        SCOPED_TRACE(embankment);
        const Layout layout =
            LinesLayouts::RailwayOverRiver(embankment ? kBigCity : kVillage, 40.0);
        constexpr double kNorthM = LinesLayouts::kCrossingNorthM;
        const RailwayParts parts = RailwayOf(MadeAndChecked(layout), embankment);
        const double topM = embankment ? 5.5 : 0.0;
        const double halfM = embankment ? 4.75 : 6.0;
        const std::vector<Body> bridges = BodiesOf(parts.mBridges);
        ASSERT_EQ(bridges.size(), 1U);
        ExpectBox(bridges[0], {kRiverEastM - 27.0, kNorthM - halfM, topM - 1.0},
                  {kRiverEastM + 27.0, kNorthM + halfM, topM});
        EXPECT_NEAR(AreaOf(Of(parts.mBridges, "concrete")), AreaOf(parts.mBridges), 1e-6);
        const std::vector<Body> piers = Sorted(parts.mPiers);
        ASSERT_EQ(piers.size(), 2U);
        for (std::size_t i = 0; i < 2; ++i) {
            const double eastM = kRiverEastM + (i == 0 ? -40.0 / 6.0 : 40.0 / 6.0);
            ExpectBox(piers[i], {eastM - 1.0, kNorthM - halfM + 1.0, -3.0},
                      {eastM + 1.0, kNorthM + halfM - 1.0, topM - 1.0});
        }
        // The fields reach from 250 m to the west to 250 m to the east.
        if (embankment) {
            EXPECT_EQ(BodiesOf(parts.mEmbankment).size(), 2U);
            EXPECT_NEAR(AreaOf(Of(parts.mEmbankment, "concrete")), 4.0 * 5.5 * (26.0 + 9.5) / 2.0,
                        0.2);
            EXPECT_NEAR(AreaOf(Of(parts.mEmbankment, "gravel")), 9.5 * (500.0 - 54.0),
                        kAreaSquareM);
        } else {
            EXPECT_NEAR(AreaOf(parts.mBed), 12.0 * (500.0 - 54.0), kAreaSquareM);
        }
    }
}

// ---------- Whole Settlements ----------

TEST(LinesObjects, SettlementsWithoutLinesKeepTheirGroundAndTheirFile) {
    for (std::size_t i = 0; i < kPinned.size(); ++i) {
        const GroundLayouts::SettlementCase& settlement = GroundLayouts::kSettlements.at(i);
        const Pinned& pinned = kPinned.at(i);
        SCOPED_TRACE(pinned.mName);
        ASSERT_EQ(settlement.mName, pinned.mName);
        const auto made = GroundLayouts::MakeOne(settlement, 1, nullptr);
        ASSERT_TRUE(made.has_value());
        const GroundObjects objects =
            MakeGroundObjects(CityGrammar::Detail::LayoutOf(*made), nullptr, nullptr).value();
        EXPECT_TRUE(objects.mRiver.mTriangles.empty());
        EXPECT_TRUE(objects.mRailway.mTriangles.empty());
        const std::uint64_t ground = HashMesh(HashMesh(kStart, objects.mGround), objects.mWalls);
        EXPECT_EQ(ground, pinned.mGround) << std::format("ground 0x{:016x}", ground);
        const auto bytes = CityGrammar::MakeGlb(*made, {}, nullptr, nullptr);
        ASSERT_TRUE(bytes.has_value());
        std::uint64_t file = kStart;
        for (const std::uint8_t byte : *bytes) {
            file = HashByte(file, byte);
        }
        EXPECT_EQ(file, pinned.mFile) << std::format("file 0x{:016x}", file);
    }
}

TEST(LinesObjects, GivesTheSameOnOneAndOnEightThreadsAndInAnyOrder) {
    for (const std::string_view rank : {kVillage, kBigCity}) {
        SCOPED_TRACE(rank);
        const std::optional<Layout> layout = LinesVillages::VillageWithLines(rank);
        ASSERT_TRUE(layout.has_value());
        const GroundObjects alone = MadeAndChecked(*layout);
        CityGrammar::ThreadPool one(1);
        CityGrammar::ThreadPool eight(8);
        ShuffledExecutor shuffled(7);
        for (CityGrammar::Executor* executor :
             std::array<CityGrammar::Executor*, 3>{&one, &eight, &shuffled}) {
            const GroundObjects objects = MakeGroundObjects(*layout, executor, nullptr).value();
            EXPECT_TRUE(Same(objects.mGround, alone.mGround));
            EXPECT_TRUE(Same(objects.mRiver, alone.mRiver));
            EXPECT_TRUE(Same(objects.mRailway, alone.mRailway));
        }
    }
}

TEST(LinesObjects, StopsSoonAfterTheFlagIsSet) {
    const std::optional<Layout> layout = LinesVillages::VillageWithLines(kBigCity);
    ASSERT_TRUE(layout.has_value());
    std::atomic<bool> never = false;
    StoppingExecutor all(never, 1000000);
    static_cast<void>(MakeGroundObjects(*layout, &all, nullptr, &never));
    ASSERT_GT(all.Tasks(), 20U);
    for (const std::size_t stopAt : {std::size_t{0}, std::size_t{5}, all.Tasks() / 2}) {
        SCOPED_TRACE(stopAt);
        std::atomic<bool> stop = false;
        StoppingExecutor executor(stop, stopAt);
        RecordingLogSink sink;
        const Result<GroundObjects> objects = MakeGroundObjects(*layout, &executor, &sink, &stop);
        // It gives up after the batch it is in, and says nothing.
        ASSERT_FALSE(objects.has_value());
        EXPECT_EQ(objects.error().mCode, ErrorCode::Stopped);
        EXPECT_TRUE(sink.Records().empty());
    }
}

// One test for each side, so that they can run at the same time.
TEST(LinesObjects, VillagesWithTheirRiverInTheNorthHaveNoFault) {
    CheckVillages(CompassSide::North);
}

TEST(LinesObjects, VillagesWithTheirRiverInTheEastHaveNoFault) {
    CheckVillages(CompassSide::East);
}

TEST(LinesObjects, VillagesWithTheirRiverInTheSouthHaveNoFault) {
    CheckVillages(CompassSide::South);
}

TEST(LinesObjects, VillagesWithTheirRiverInTheWestHaveNoFault) {
    CheckVillages(CompassSide::West);
}

// Settlements that MakeSettlement makes with a river, one test for each District Kind.
TEST(LinesObjects, VillagesMadeWithARiverHaveNoFault) {
    CheckMadeWithRiver(GroundLayouts::kSettlements[0]);
}

TEST(LinesObjects, VillagesRoundAGreenMadeWithARiverHaveNoFault) {
    CheckMadeWithRiver(GroundLayouts::kSettlements[1]);
}

TEST(LinesObjects, GrownTownsMadeWithARiverHaveNoFault) {
    CheckMadeWithRiver(GroundLayouts::kSettlements[2]);
}

TEST(LinesObjects, PlannedTownsMadeWithARiverHaveNoFault) {
    CheckMadeWithRiver(GroundLayouts::kSettlements[3]);
}
