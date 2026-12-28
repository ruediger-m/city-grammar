#include "ExampleLayout.hpp"

#include "Geometry/Clipper.hpp"
#include "Geometry/Grid.hpp"
#include "Geometry/Polygon.hpp"
#include "Geometry/Predicates.hpp"
#include "Geometry/Rings.hpp"
#include "Layout/Layout.hpp"
#include "Layout/StreetLand.hpp"

#include <gtest/gtest.h>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <numeric>
#include <optional>
#include <span>
#include <vector>

// The example Layout has what its tests need, and no mistakes a later check would find.

using CityGrammar::Detail::Block;
using CityGrammar::Detail::Boolean;
using CityGrammar::Detail::BooleanOperation;
using CityGrammar::Detail::BuildingPart;
using CityGrammar::Detail::Footprint;
using CityGrammar::Detail::GridPoint;
using CityGrammar::Detail::Layout;
using CityGrammar::Detail::Lot;
using CityGrammar::Detail::MakeCanonical;
using CityGrammar::Detail::OffsetJoin;
using CityGrammar::Detail::OffsetRings;
using CityGrammar::Detail::OpenLand;
using CityGrammar::Detail::OpenLandKind;
using CityGrammar::Detail::Path;
using CityGrammar::Detail::Ring;
using CityGrammar::Detail::Rings;
using CityGrammar::Detail::RoofType;
using CityGrammar::Detail::Street;
using CityGrammar::Detail::StreetLand;
using CityGrammar::Detail::TwiceSignedArea;
using CityGrammar::Detail::WallLine;
using ExampleLayout::Example;

namespace {

// Whether `inner` lies wholly within `outer`.
bool LiesWithin(std::span<const Ring> inner, std::span<const Ring> outer) {
    const std::optional<Rings> rest = Boolean(BooleanOperation::Difference, inner, outer);
    return rest.has_value() && rest->empty();
}

// Whether two areas overlap in more than their edges.
bool Overlap(std::span<const Ring> a, std::span<const Ring> b) {
    const std::optional<Rings> common = Boolean(BooleanOperation::Intersection, a, b);
    return !common.has_value() || !common->empty();
}

// Whether `point` is one of the inner points of a centre line, not one of its ends.
bool IsInnerPoint(const Path& centreLine, const GridPoint& point) {
    return std::find(centreLine.begin() + 1, centreLine.end() - 1, point) != centreLine.end() - 1;
}

// Whether a centre line turns at one of its points.
bool IsBent(const Path& centreLine) {
    for (std::size_t i = 2; i < centreLine.size(); ++i) {
        if (CityGrammar::Detail::TwiceSignedArea(centreLine[i - 2], centreLine[i - 1],
                                                 centreLine[i]) != 0) {
            return true;
        }
    }
    return false;
}

bool SharePoint(const Street& a, const Street& b) {
    return std::ranges::any_of(a.mCentreLine, [&](const GridPoint& point) {
        return std::ranges::find(b.mCentreLine, point) != b.mCentreLine.end();
    });
}

// Whether the edge from `from` to `to` is an edge of the ring, in either direction.
bool HasEdge(const Ring& ring, const GridPoint& from, const GridPoint& to) {
    for (std::size_t i = 0; i < ring.size(); ++i) {
        const GridPoint& a = ring[i];
        const GridPoint& b = ring[(i + 1) % ring.size()];
        if ((a == from && b == to) || (a == to && b == from)) {
            return true;
        }
    }
    return false;
}

} // namespace

TEST(ExampleLayout, HasADistrictAroundAnother) {
    const Layout layout = Example();
    ASSERT_EQ(layout.mDistricts.size(), 2U);
    const Rings& inner = layout.mDistricts[0].mOutline;
    const Rings& outer = layout.mDistricts[1].mOutline;
    EXPECT_EQ(inner.size(), 1U);
    ASSERT_EQ(outer.size(), 2U);
    EXPECT_FALSE(Overlap(inner, outer));
    // Together they fill the outer ring, so the inner District fills the hole.
    const std::optional<Rings> together = Boolean(BooleanOperation::Union, inner, outer);
    EXPECT_EQ(together, Rings{outer[0]});
}

TEST(ExampleLayout, HasABentStreetATJunctionAndACrossing) {
    const Layout layout = Example();
    EXPECT_TRUE(std::ranges::any_of(
        layout.mStreets, [](const Street& street) { return IsBent(street.mCentreLine); }));
    bool endsAtAnother = false;
    bool crosses = false;
    for (const Street& a : layout.mStreets) {
        for (const Street& b : layout.mStreets) {
            if (&a == &b) {
                continue;
            }
            const Path& line = a.mCentreLine;
            endsAtAnother = endsAtAnother || IsInnerPoint(b.mCentreLine, line.front()) ||
                            IsInnerPoint(b.mCentreLine, line.back());
            crosses = crosses || std::ranges::any_of(line, [&](const GridPoint& point) {
                          return IsInnerPoint(line, point) && IsInnerPoint(b.mCentreLine, point);
                      });
        }
    }
    EXPECT_TRUE(endsAtAnother);
    EXPECT_TRUE(crosses);
}

TEST(ExampleLayout, HasSeveralBlocksAndLotsNeighboursThatShareAWallAndARearBuilding) {
    const Layout layout = Example();
    EXPECT_GE(layout.mBlocks.size(), 2U);
    EXPECT_GE(layout.mLots.size(), 2U);
    EXPECT_TRUE(std::ranges::any_of(layout.mFootprints, [](const Footprint& footprint) {
        return footprint.mPart != CityGrammar::Detail::BuildingPart::MainBuilding;
    }));
    // Every shared wall is an edge of another Footprint as well.
    std::size_t sharedWalls = 0;
    for (const Footprint& footprint : layout.mFootprints) {
        const Ring& ring = footprint.mOutline;
        for (std::size_t edge = 0; edge < ring.size(); ++edge) {
            if (!footprint.mSharedWalls[edge]) {
                continue;
            }
            ++sharedWalls;
            const GridPoint& from = ring[edge];
            const GridPoint& to = ring[(edge + 1) % ring.size()];
            EXPECT_TRUE(std::ranges::any_of(layout.mFootprints, [&](const Footprint& other) {
                return &other != &footprint && HasEdge(other.mOutline, from, to);
            }));
        }
    }
    EXPECT_GE(sharedWalls, 2U);
}

TEST(ExampleLayout, HasThePartsThatPlacementAdds) {
    const Layout layout = Example();
    // A Pair of Lots that name each other.
    ASSERT_TRUE(layout.mLots[0].mPartner.has_value());
    EXPECT_EQ(layout.mLots[0].mPartner, 1U);
    EXPECT_EQ(layout.mLots[1].mPartner, 0U);
    // A building of each part, each that isn't a Main Building with the one it belongs to.
    for (const BuildingPart part :
         {BuildingPart::MainBuilding, BuildingPart::SideWing, BuildingPart::RearBuilding,
          BuildingPart::Garage, BuildingPart::Shed, BuildingPart::Bay}) {
        EXPECT_TRUE(std::ranges::any_of(layout.mFootprints, [part](const Footprint& footprint) {
            return footprint.mPart == part;
        }));
    }
    for (const Footprint& footprint : layout.mFootprints) {
        EXPECT_EQ(footprint.mMainBuilding.has_value(),
                  footprint.mPart != BuildingPart::MainBuilding);
    }
    EXPECT_TRUE(std::ranges::any_of(layout.mFootprints, [](const Footprint& footprint) {
        return footprint.mRoofType == RoofType::Mansard;
    }));
    // Open land of each kind.
    for (const OpenLandKind kind : {OpenLandKind::Green, OpenLandKind::Courtyard,
                                    OpenLandKind::Playground, OpenLandKind::Garden}) {
        EXPECT_TRUE(std::ranges::any_of(
            layout.mOpenLand, [kind](const OpenLand& land) { return land.mKind == kind; }));
    }
    EXPECT_FALSE(layout.mWalls.empty());
    EXPECT_TRUE(
        std::ranges::any_of(layout.mLots, [](const Lot& lot) { return lot.mAmenity.has_value(); }));
}

TEST(ExampleLayout, KeepsItsRingsCanonicalAndAWallForEachEdge) {
    const Layout layout = Example();
    const auto expectCanonical = [](const Rings& area) {
        ASSERT_FALSE(area.empty());
        EXPECT_GT(TwiceSignedArea(area[0]).Sign(), 0);
        for (std::size_t i = 1; i < area.size(); ++i) {
            EXPECT_LT(TwiceSignedArea(area[i]).Sign(), 0);
        }
        Rings outer{area[0]};
        MakeCanonical(outer);
        EXPECT_EQ(outer[0], area[0]);
        Rings holes(area.begin() + 1, area.end());
        MakeCanonical(holes);
        EXPECT_TRUE(std::ranges::equal(holes, std::span(area).subspan(1)));
    };
    for (const auto& district : layout.mDistricts) {
        expectCanonical(district.mOutline);
    }
    for (const Block& block : layout.mBlocks) {
        expectCanonical(block.mArea);
    }
    for (const Lot& lot : layout.mLots) {
        expectCanonical(lot.mArea);
    }
    for (const Footprint& footprint : layout.mFootprints) {
        expectCanonical(Rings{footprint.mOutline});
        EXPECT_EQ(footprint.mSharedWalls.size(), footprint.mOutline.size());
        EXPECT_EQ(footprint.mFaces.size(), footprint.mOutline.size());
        EXPECT_EQ(footprint.mNeighbourEavesGu.size(), footprint.mOutline.size());
    }
    for (const OpenLand& land : layout.mOpenLand) {
        expectCanonical(land.mArea);
    }
}

TEST(ExampleLayout, NestsEachElementInTheOneItNames) {
    const Layout layout = Example();
    for (const Block& block : layout.mBlocks) {
        ASSERT_LT(block.mDistrict, layout.mDistricts.size());
        EXPECT_TRUE(LiesWithin(block.mArea, layout.mDistricts[block.mDistrict].mOutline));
    }
    for (const Lot& lot : layout.mLots) {
        ASSERT_LT(lot.mBlock, layout.mBlocks.size());
        EXPECT_TRUE(LiesWithin(lot.mArea, layout.mBlocks[lot.mBlock].mArea));
    }
    for (const Footprint& footprint : layout.mFootprints) {
        ASSERT_LT(footprint.mLot, layout.mLots.size());
        EXPECT_TRUE(
            LiesWithin(std::span(&footprint.mOutline, 1), layout.mLots[footprint.mLot].mArea));
    }
    for (const OpenLand& land : layout.mOpenLand) {
        ASSERT_LT(land.mBlock, layout.mBlocks.size());
        EXPECT_TRUE(LiesWithin(land.mArea, layout.mBlocks[land.mBlock].mArea));
        ASSERT_TRUE(land.mLot.has_value());
        ASSERT_LT(*land.mLot, layout.mLots.size());
        EXPECT_EQ(layout.mLots[*land.mLot].mBlock, land.mBlock);
        EXPECT_TRUE(LiesWithin(land.mArea, layout.mLots[*land.mLot].mArea));
    }
    for (const WallLine& wall : layout.mWalls) {
        ASSERT_TRUE(wall.mLot.has_value());
        ASSERT_LT(*wall.mLot, layout.mLots.size());
        EXPECT_EQ(layout.mLots[*wall.mLot].mBlock, wall.mBlock);
    }
}

TEST(ExampleLayout, HasNoOverlappingBuildingsLotsOrBlocksOnTheStreets) {
    const Layout layout = Example();
    for (std::size_t a = 0; a < layout.mFootprints.size(); ++a) {
        for (std::size_t b = a + 1; b < layout.mFootprints.size(); ++b) {
            EXPECT_FALSE(Overlap(std::span(&layout.mFootprints[a].mOutline, 1),
                                 std::span(&layout.mFootprints[b].mOutline, 1)))
                << "footprints " << a << " and " << b;
        }
    }
    for (std::size_t a = 0; a < layout.mLots.size(); ++a) {
        for (std::size_t b = a + 1; b < layout.mLots.size(); ++b) {
            EXPECT_FALSE(Overlap(layout.mLots[a].mArea, layout.mLots[b].mArea))
                << "lots " << a << " and " << b;
        }
    }
    const std::optional<Rings> land = StreetLand(layout.mStreets);
    ASSERT_TRUE(land.has_value());
    for (const Block& block : layout.mBlocks) {
        EXPECT_FALSE(Overlap(block.mArea, *land));
    }
}

TEST(ExampleLayout, HasEveryLotAtAStreet) {
    const Layout layout = Example();
    const std::optional<Rings> land = StreetLand(layout.mStreets);
    ASSERT_TRUE(land.has_value());
    // The land grown by one grid unit overlaps a Lot that touches it along an edge.
    const std::optional<Rings> reach = OffsetRings(*land, 1, OffsetJoin::Mitre);
    ASSERT_TRUE(reach.has_value());
    for (std::size_t lot = 0; lot < layout.mLots.size(); ++lot) {
        EXPECT_TRUE(Overlap(layout.mLots[lot].mArea, *reach)) << "lot " << lot;
    }
}

TEST(ExampleLayout, ConnectsAllItsStreets) {
    const Layout layout = Example();
    const std::size_t count = layout.mStreets.size();
    std::vector<std::size_t> group(count);
    std::iota(group.begin(), group.end(), std::size_t{0});
    // Merges the groups of streets that share a point until nothing changes.
    for (bool changed = true; changed;) {
        changed = false;
        for (std::size_t a = 0; a < count; ++a) {
            for (std::size_t b = 0; b < count; ++b) {
                if (group[b] < group[a] && SharePoint(layout.mStreets[a], layout.mStreets[b])) {
                    group[a] = group[b];
                    changed = true;
                }
            }
        }
    }
    EXPECT_TRUE(std::ranges::all_of(group, [](std::size_t each) { return each == 0; }));
}
