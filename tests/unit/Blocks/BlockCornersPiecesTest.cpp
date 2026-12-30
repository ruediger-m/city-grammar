#include "Blocks/BlockCorners.hpp"
#include "Geometry/Clipper.hpp"
#include "Geometry/Grid.hpp"
#include "Geometry/Polygon.hpp"
#include "Geometry/Predicates.hpp"
#include "Geometry/Rings.hpp"
#include "Growth/Directions.hpp"
#include "Growth/PieceStreets.hpp"
#include "Layout/Layout.hpp"
#include "Layout/LayoutCheck.hpp"
#include "Layout/LayoutHash.hpp"
#include "Layout/StreetLand.hpp"
#include "Lots/Lots.hpp"
#include "Placement/DistrictPlacement.hpp"
#include "Plan/DrawLayout.hpp"
#include "Rules/RuleFile.hpp"
#include "unit/Growth/StreetPieces.hpp"

#include <CityGrammar/Executor.hpp>
#include <CityGrammar/Plan.hpp>
#include <CityGrammar/Result.hpp>

#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <format>
#include <fstream>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

// The corners of the Blocks of the three District Kinds of the Gründerzeit, on pieces of land
// filled with the streets of `grids_between_main_streets`, with their Lots and buildings.

using CityGrammar::Detail::Block;
using CityGrammar::Detail::BooleanOperation;
using CityGrammar::Detail::CheckLayout;
using CityGrammar::Detail::CornerLand;
using CityGrammar::Detail::CornerLandKind;
using CityGrammar::Detail::CutBlockCorners;
using CityGrammar::Detail::Describe;
using CityGrammar::Detail::Direction;
using CityGrammar::Detail::Footprint;
using CityGrammar::Detail::GridPoint;
using CityGrammar::Detail::kRoundingGu;
using CityGrammar::Detail::Layout;
using CityGrammar::Detail::LayoutMistake;
using CityGrammar::Detail::Lot;
using CityGrammar::Detail::PointM;
using CityGrammar::Detail::Ring;
using CityGrammar::Detail::Rings;
using CityGrammar::Detail::RingSide;
using CityGrammar::Detail::SharpTurn;
using CityGrammar::Detail::StreetPiece;
using CityGrammar::Detail::ToGrid;
using CityGrammar::Detail::ToMetres;
using CityGrammar::Detail::TwiceAreaToSquareMetres;
using CityGrammar::Detail::TwiceSignedArea;
using StreetPieces::Kind;
using StreetPieces::kKinds;

namespace {

// The three District Kinds of the Gründerzeit, the first three of kKinds.
constexpr std::size_t kGruenderzeitKinds = 3;

// How many random pieces the test over many pieces lays out for each District Kind.
constexpr std::uint64_t kRandomPieces = 200;

// The largest change of the number of Main Buildings on these pieces, as a share, for each District
// Kind. A corner cut off straight shortens the street front, by about 3 % in all. `tenements` lines
// its front almost without gaps, so it loses as many Main Buildings, and a few more at the corners.
// In `rows` and `villas`, fewer Lots stay without one, which makes up for a part of it or for all.
constexpr std::array<double, kGruenderzeitKinds> kLargestChange = {0.04, 0.03, 0.03};

constexpr std::uint64_t kSeed = 5;

const CityGrammar::Detail::PhaseFacts kFacts{.mRank = "big_city",
                                             .mRegion = "north",
                                             .mMainBuildings = 2000.0,
                                             .mSettlementMainBuildings = 2000.0};

// How wide a sliver rounding a point to the grid can take off or add along a side, in metres: half
// the diagonal of a grid unit.
constexpr double kRoundingWidthM = 0.0007;

// The length of the edges of all `blocks`, in metres.
double PerimeterM(std::span<const Block> blocks) {
    double lengthM = 0.0;
    for (const Block& block : blocks) {
        for (const Ring& ring : block.mArea) {
            for (std::size_t i = 0; i < ring.size(); ++i) {
                lengthM += CityGrammar::Detail::DistanceM(ring[i], ring[(i + 1) % ring.size()]);
            }
        }
    }
    return lengthM;
}

double SquareMetresOf(std::span<const Ring> area) {
    return TwiceAreaToSquareMetres(TwiceSignedArea(area));
}

// The Layout of `piece` filled with the streets of `kind`, with its Blocks.
Layout BlocksOf(const Kind& kind, const StreetPiece& piece, std::uint64_t seed) {
    const Direction along =
        CityGrammar::Detail::EdgeDirection(piece, CityGrammar::Detail::LongestEdge(piece.mRing));
    return StreetPieces::LayoutOf(kind, piece, StreetPieces::LayOut(kind, piece, along, seed));
}

// Cuts `layout` into Lots and places its buildings, as the steps after the Blocks do.
void LotsAndBuildings(const Kind& kind, Layout& layout, CityGrammar::Executor* executor) {
    const CityGrammar::Detail::RuleFile& file = StreetPieces::FileOf(kind.mEra);
    const CityGrammar::Result<void> lots =
        CityGrammar::Detail::AddLots(layout, 0, file, kSeed, kFacts, executor);
    ASSERT_TRUE(lots.has_value()) << lots.error().mMessage;
    const CityGrammar::Detail::PlacementSettings settings{
        .mSeed = kSeed, .mPhase = 0, .mPhaseFacts = kFacts, .mCentre = layout.mCentre};
    const CityGrammar::Result<void> placed =
        CityGrammar::Detail::PlaceDistrict(layout, 0, std::span(&file, 1), settings, executor);
    ASSERT_TRUE(placed.has_value()) << placed.error().mMessage;
}

std::size_t MainBuildings(const Layout& layout) {
    return static_cast<std::size_t>(std::ranges::count(
        layout.mFootprints, CityGrammar::Detail::BuildingPart::MainBuilding, &Footprint::mPart));
}

// Whether two pieces of Corner land overlap by more than rounding to the grid explains.
bool Overlap(const Rings& a, const Rings& b) {
    const std::optional<Rings> common =
        CityGrammar::Detail::Boolean(BooleanOperation::Intersection, a, b);
    if (!common.has_value()) {
        return true;
    }
    const std::optional<Rings> shrunk = CityGrammar::Detail::OffsetRings(
        *common, -kRoundingGu, CityGrammar::Detail::OffsetJoin::Mitre);
    return !shrunk.has_value() || !shrunk->empty();
}

PointM Plus(const PointM& point, const Direction& direction, double lengthM) {
    return CityGrammar::Detail::Moved(point, direction, lengthM);
}

// Whether point `index` of `ring` turns by more than 45°, and to which side.
SharpTurn TurnAt(const Ring& ring, std::size_t index) {
    const GridPoint& before = ring[(index + ring.size() - 1) % ring.size()];
    const GridPoint& at = ring[index];
    const GridPoint& after = ring[(index + 1) % ring.size()];
    return CityGrammar::Detail::TurnsSharply(
        {.mEast = at.mEast - before.mEast, .mNorth = at.mNorth - before.mNorth},
        {.mEast = after.mEast - at.mEast, .mNorth = after.mNorth - at.mNorth});
}

// How far `ring` runs from point `index`, forwards or backwards, along edges at a street until it
// turns by more than about 2°, in metres.
double StraightStreetM(const Ring& ring, std::size_t index, bool forwards, const Rings& reach) {
    const std::size_t step = forwards ? 1 : ring.size() - 1;
    double lengthM = 0.0;
    std::size_t from = index;
    std::optional<Direction> last;
    for (std::size_t i = 0; i < ring.size(); ++i) {
        const std::size_t to = (from + step) % ring.size();
        const Direction direction =
            CityGrammar::Detail::DirectionFrom(ToMetres(ring[from]), ToMetres(ring[to]));
        if ((last.has_value() && CityGrammar::Detail::Dot(*last, direction) < 0.9994) ||
            !CityGrammar::Detail::MiddleOnLand(reach, ring[from], ring[to])) {
            break;
        }
        lengthM += CityGrammar::Detail::DistanceM(ring[from], ring[to]);
        last = direction;
        from = to;
    }
    return lengthM;
}

// How many corners of the Blocks of `layout` still turn by more than 45° towards the Block between
// two sides so long that no cut at their other ends could keep the corner: at least 45 m, since a
// cut takes less than 17.5 m of a side and at least 10 m stay.
std::size_t LeftBetweenLongSides(const Layout& layout) {
    constexpr double kLongM = 45.0;
    const Rings reach = CityGrammar::Detail::StreetReach(layout).value_or(Rings{});
    std::size_t left = 0;
    for (const Block& block : layout.mBlocks) {
        if (block.mArea.size() != 1) {
            continue;
        }
        const Ring& ring = block.mArea.front();
        for (std::size_t i = 0; i < ring.size(); ++i) {
            left += TurnAt(ring, i) == SharpTurn::Left &&
                            StraightStreetM(ring, i, true, reach) >= kLongM &&
                            StraightStreetM(ring, i, false, reach) >= kLongM
                        ? 1U
                        : 0U;
        }
    }
    return left;
}

// Whether the cut-off corner `land` belongs to a corner Lot: one Lot holds the land just inside
// the Block 2 m beyond both ends of the new edge along the sides.
bool AtACornerLot(const Layout& layout, const Ring& land) {
    // The corner and the ends of the new edge, without the points where rounding bends a side.
    Ring piece;
    for (std::size_t i = 0; i < land.size(); ++i) {
        if (TurnAt(land, i) != SharpTurn::None) {
            piece.push_back(land[i]);
        }
    }
    if (piece.size() != 3) {
        return false;
    }
    // The piece runs counter-clockwise from the end of its new edge on the side before the corner,
    // through the corner, to the other end, as the Block's ring did, but canonical, it may start at
    // any of them. The corner lies as far from both ends.
    std::size_t corner = 0;
    double best = -1.0;
    for (std::size_t i = 0; i < 3; ++i) {
        const double unequalM =
            std::abs(CityGrammar::Detail::DistanceM(piece[i], piece[(i + 1) % 3]) -
                     CityGrammar::Detail::DistanceM(piece[i], piece[(i + 2) % 3]));
        if (best < 0.0 || unequalM < best) {
            best = unequalM;
            corner = i;
        }
    }
    const PointM at = ToMetres(piece[corner]);
    const PointM second = ToMetres(piece[(corner + 1) % 3]);
    const PointM first = ToMetres(piece[(corner + 2) % 3]);
    // Into the Block, away from the corner, at right angles to the new edge.
    const Direction inwards =
        CityGrammar::Detail::LeftOf(CityGrammar::Detail::DirectionFrom(first, second));
    const GridPoint beyondFirst =
        ToGrid(Plus(Plus(first, CityGrammar::Detail::DirectionFrom(at, first), 2.0), inwards, 0.5));
    const GridPoint beyondSecond = ToGrid(
        Plus(Plus(second, CityGrammar::Detail::DirectionFrom(at, second), 2.0), inwards, 0.5));
    return std::ranges::any_of(layout.mLots, [&](const Lot& lot) {
        const Ring& ring = lot.mArea.front();
        return CityGrammar::Detail::Locate(ring, beyondFirst) != RingSide::Outside &&
               CityGrammar::Detail::Locate(ring, beyondSecond) != RingSide::Outside;
    });
}

// What the random pieces of one District Kind showed.
struct Seen {
    std::size_t mCutOff = 0;
    std::size_t mAtCornerLots = 0;
    std::size_t mSmallSquares = 0;
    // The corners between two long sides at streets, before cutting and left after it.
    std::size_t mLongBefore = 0;
    std::size_t mLongAfter = 0;
    std::size_t mMainBuildingsBefore = 0;
    std::size_t mMainBuildingsAfter = 0;
    std::size_t mOverlapsBefore = 0;
    std::size_t mOverlapsAfter = 0;
};

} // namespace

TEST(CutBlockCorners, CutsTheCornersOfRandomPiecesWithoutAMistakeAndKeepsTheirLand) {
    CityGrammar::ThreadPool pool;
    StreetPieces::RandomPieceOptions options;
    options.mLeastSquareM = 20'000.0;
    options.mLargestSquareM = 200'000.0;
    for (std::size_t kind = 0; kind < kGruenderzeitKinds; ++kind) {
        SCOPED_TRACE(kKinds[kind].mName);
        Seen seen;
        for (std::uint64_t index = 0; index < kRandomPieces; ++index) {
            SCOPED_TRACE(std::format("piece {}", index));
            const StreetPiece piece = StreetPieces::RandomPiece(index, options);
            Layout before = BlocksOf(kKinds[kind], piece, index);
            Layout after = before;
            CutBlockCorners(after, 0, index);
            seen.mLongBefore += LeftBetweenLongSides(before);
            seen.mLongAfter += LeftBetweenLongSides(after);
            // The Blocks and the Corner land cover what the Blocks covered, to rounding.
            double beforeSquareM = 0.0;
            double afterSquareM = 0.0;
            for (const Block& block : before.mBlocks) {
                beforeSquareM += SquareMetresOf(block.mArea);
            }
            for (const Block& block : after.mBlocks) {
                afterSquareM += SquareMetresOf(block.mArea);
            }
            for (const CornerLand& land : after.mCornerLand) {
                afterSquareM += SquareMetresOf(land.mArea);
                seen.mCutOff += land.mKind == CornerLandKind::CutOff ? 1U : 0U;
                seen.mSmallSquares += land.mKind == CornerLandKind::SmallSquare ? 1U : 0U;
            }
            // Each new point lies up to half a grid unit off the side it was on, each way, which
            // turns the rest of the side: at most that times the side's length.
            EXPECT_NEAR(afterSquareM, beforeSquareM, kRoundingWidthM * PerimeterM(before.mBlocks));
            for (std::size_t a = 0; a < after.mCornerLand.size(); ++a) {
                for (std::size_t b = a + 1; b < after.mCornerLand.size(); ++b) {
                    EXPECT_FALSE(Overlap(after.mCornerLand[a].mArea, after.mCornerLand[b].mArea))
                        << a << " " << b;
                }
            }
            ASSERT_NO_FATAL_FAILURE(LotsAndBuildings(kKinds[kind], before, &pool));
            ASSERT_NO_FATAL_FAILURE(LotsAndBuildings(kKinds[kind], after, &pool));
            // Placement lets the side wings of two Lots of a Pair overlap now and then, beyond
            // rounding, on these pieces with and without Corner land: those are counted, and the
            // Corner land may not add to them. Every other mistake fails.
            for (const auto& [layout, overlaps] :
                 {std::pair<const Layout&, std::size_t&>(before, seen.mOverlapsBefore),
                  std::pair<const Layout&, std::size_t&>(after, seen.mOverlapsAfter)}) {
                for (const LayoutMistake& mistake : CheckLayout(layout)) {
                    if (mistake.mKind == LayoutMistake::Kind::BuildingsOverlap) {
                        ++overlaps;
                        std::printf("piece %llu: %s\n", static_cast<unsigned long long>(index),
                                    Describe(mistake).c_str());
                    } else {
                        ADD_FAILURE() << Describe(mistake);
                    }
                }
            }
            for (const CornerLand& land : after.mCornerLand) {
                if (land.mKind == CornerLandKind::CutOff) {
                    seen.mAtCornerLots += AtACornerLot(after, land.mArea.front()) ? 1U : 0U;
                }
            }
            seen.mMainBuildingsBefore += MainBuildings(before);
            seen.mMainBuildingsAfter += MainBuildings(after);
        }
        const double cornerLotShare =
            static_cast<double>(seen.mAtCornerLots) / static_cast<double>(seen.mCutOff);
        const double change = (static_cast<double>(seen.mMainBuildingsAfter) -
                               static_cast<double>(seen.mMainBuildingsBefore)) /
                              static_cast<double>(seen.mMainBuildingsBefore);
        std::printf("%s: %zu corners between long sides, %zu of them left.\n",
                    std::string(kKinds[kind].mName).c_str(), seen.mLongBefore, seen.mLongAfter);
        std::printf("%s: %zu corners cut off, %.1f %% of them at a corner Lot, %zu small squares, "
                    "%zu Main Buildings before and %zu after, %+.2f %%, %zu overlaps of buildings "
                    "before and %zu after.\n",
                    std::string(kKinds[kind].mName).c_str(), seen.mCutOff, cornerLotShare * 100.0,
                    seen.mSmallSquares, seen.mMainBuildingsBefore, seen.mMainBuildingsAfter,
                    change * 100.0, seen.mOverlapsBefore, seen.mOverlapsAfter);
        EXPECT_GT(seen.mLongBefore, kRandomPieces);
        EXPECT_EQ(seen.mLongAfter, 0U);
        EXPECT_GT(seen.mCutOff, kRandomPieces);
        EXPECT_GT(seen.mSmallSquares, 0U);
        if (kKinds[kind].mName != "villas") {
            EXPECT_GE(cornerLotShare, 0.95);
        }
        EXPECT_LE(std::abs(change), kLargestChange[kind]);
        EXPECT_LE(seen.mOverlapsAfter, seen.mOverlapsBefore);
    }
}

namespace {

// A piece of land with right angles.
StreetPiece RectanglePiece() {
    return StreetPieces::Rectangle(560.0, 380.0, 12.0);
}

// A piece of land with a sharp corner of about 33° at the origin.
StreetPiece PointedPiece() {
    const std::array<PointM, 3> ring = {{{.mEastM = 0.0, .mNorthM = 0.0},
                                         {.mEastM = 600.0, .mNorthM = 0.0},
                                         {.mEastM = 520.0, .mNorthM = 340.0}}};
    return StreetPieces::PieceOf(ring, 12.0);
}

// The pieces the Plans show, by name.
const std::array<std::pair<std::string_view, StreetPiece>, 2>& PlanPieces() {
    static const std::array<std::pair<std::string_view, StreetPiece>, 2> sPieces = {
        {{"rectangle", RectanglePiece()}, {"pointed", PointedPiece()}}};
    return sPieces;
}

// Writes `layout` as a Plan to `name` in the tests' output folder.
void WritePlan(const Layout& layout, const std::string& name) {
    const CityGrammar::PlanImage image =
        CityGrammar::RasterisePlan(CityGrammar::Detail::DrawLayout(layout), 1400);
    const CityGrammar::Result<std::vector<std::uint8_t>> png = CityGrammar::EncodePng(image);
    ASSERT_TRUE(png.has_value());
    std::ofstream out(std::string(CITY_GRAMMAR_TEST_OUTPUT "/") + name, std::ios::binary);
    out.write(reinterpret_cast<const char*>(png->data()),
              static_cast<std::streamsize>(png->size()));
    EXPECT_TRUE(out.good());
}

} // namespace

TEST(CutBlockCorners, GivesTheSameCornersOnEverySystem) {
    std::array<std::uint64_t, 2 * kGruenderzeitKinds> hashes{};
    for (std::size_t kind = 0; kind < kGruenderzeitKinds; ++kind) {
        for (std::size_t shape = 0; shape < PlanPieces().size(); ++shape) {
            Layout layout = BlocksOf(kKinds[kind], PlanPieces()[shape].second, kSeed);
            CutBlockCorners(layout, 0, kSeed);
            EXPECT_FALSE(layout.mCornerLand.empty());
            hashes[(2 * kind) + shape] = CityGrammar::Detail::HashLayout(layout);
            std::printf("%s, %s: 0x%016llX\n", std::string(kKinds[kind].mName).c_str(),
                        std::string(PlanPieces()[shape].first).c_str(),
                        static_cast<unsigned long long>(hashes[(2 * kind) + shape]));
        }
    }
    // Pinned: Debug and Release, on Linux and Windows, give these.
    const std::array<std::uint64_t, 2 * kGruenderzeitKinds> pinned = {
        0x5EB306F43CF50674ULL, 0x874A5A058041945AULL, 0xD85BA2ABD0518961ULL,
        0x5E225978E76E0F7EULL, 0x9FB243C2423E772CULL, 0xC3E4E62EA4FBF3A2ULL};
    EXPECT_EQ(hashes, pinned);
}

TEST(CutBlockCorners, LetsTheWallsOfHousesAlongASmallSquareFaceTheStreet) {
    std::size_t walls = 0;
    for (std::size_t kind = 0; kind < kGruenderzeitKinds; ++kind) {
        SCOPED_TRACE(kKinds[kind].mName);
        Layout layout = BlocksOf(kKinds[kind], PointedPiece(), kSeed);
        CutBlockCorners(layout, 0, kSeed);
        ASSERT_NO_FATAL_FAILURE(LotsAndBuildings(kKinds[kind], layout, nullptr));
        for (const CornerLand& land : layout.mCornerLand) {
            if (land.mKind != CornerLandKind::SmallSquare) {
                continue;
            }
            // The land within reach of the small square, but not of the streets.
            const std::optional<Rings> reach =
                CityGrammar::Detail::OffsetRings(land.mArea, CityGrammar::Detail::kStreetReachGu,
                                                 CityGrammar::Detail::OffsetJoin::Mitre);
            const std::optional<Rings> streets = CityGrammar::Detail::OffsetRings(
                CityGrammar::Detail::StreetLand(layout.mStreets).value_or(Rings{}),
                CityGrammar::Detail::kStreetReachGu, CityGrammar::Detail::OffsetJoin::Mitre);
            ASSERT_TRUE(reach.has_value());
            ASSERT_TRUE(streets.has_value());
            for (const Footprint& footprint : layout.mFootprints) {
                const Ring& outline = footprint.mOutline;
                for (std::size_t edge = 0; edge < outline.size(); ++edge) {
                    const GridPoint& from = outline[edge];
                    const GridPoint& to = outline[(edge + 1) % outline.size()];
                    if (CityGrammar::Detail::MiddleOnLand(*reach, from, to) &&
                        !CityGrammar::Detail::MiddleOnLand(*streets, from, to)) {
                        ++walls;
                        EXPECT_EQ(footprint.mFaces[edge], CityGrammar::Detail::WallFace::Street);
                        EXPECT_FALSE(footprint.mSharedWalls[edge]);
                    }
                }
            }
        }
    }
    EXPECT_GT(walls, 0U);
}

TEST(CutBlockCorners, DrawsPlansOfARectangleAndAPointedPieceBeforeAndAfter) {
    for (std::size_t kind = 0; kind < kGruenderzeitKinds; ++kind) {
        SCOPED_TRACE(kKinds[kind].mName);
        for (const auto& [shape, piece] : PlanPieces()) {
            SCOPED_TRACE(shape);
            for (const bool cut : {false, true}) {
                Layout layout = BlocksOf(kKinds[kind], piece, kSeed);
                if (cut) {
                    CutBlockCorners(layout, 0, kSeed);
                }
                ASSERT_NO_FATAL_FAILURE(LotsAndBuildings(kKinds[kind], layout, nullptr));
                for (const LayoutMistake& mistake : CheckLayout(layout)) {
                    ADD_FAILURE() << Describe(mistake);
                }
                WritePlan(layout, std::format("corners-{}-{}-{}.png", shape, kKinds[kind].mName,
                                              cut ? "after" : "before"));
            }
        }
    }
}
