#include "Placement/Placement.hpp"

#include "Basics/Assert.hpp"
#include "Geometry/Clipper.hpp"
#include "Geometry/Grid.hpp"
#include "Geometry/Int128.hpp"
#include "Geometry/Polygon.hpp"
#include "Geometry/Predicates.hpp"
#include "Geometry/Rings.hpp"
#include "Layout/BlockSides.hpp"
#include "Layout/FootprintKinds.hpp"
#include "Layout/Layout.hpp"
#include "Layout/LayoutCheck.hpp"
#include "Layout/LotFrame.hpp"
#include "Layout/LotsFacts.hpp"
#include "Layout/Rounding.hpp"
#include "Layout/StreetLand.hpp"
#include "Placement/JoinLand.hpp"
#include "Placement/LotPlace.hpp"
#include "Placement/ParkFacts.hpp"
#include "Placement/SharedCourtyards.hpp"
#include "Rules/BuildingValues.hpp"
#include "Rules/Evaluation.hpp"
#include "Rules/Facts.hpp"
#include "Rules/Notation.hpp"
#include "Rules/RuleFile.hpp"

#include <CityGrammar/Result.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <format>
#include <iterator>
#include <limits>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

namespace CityGrammar::Detail {

namespace {

// The smallest a building may be either way, in metres.
constexpr double kLeastBuildingSideM = 2.0;
// How thick the outline of a building on a Lot of a whole Block may be at least, as twice its area
// over its length round it, in metres: a quarter of kLeastBuildingSideM, which a rectangle of half
// of it either way still has, while a sliver that the land of a piece leaves where its frame is
// large has less (#394).
constexpr double kLeastOutlineThicknessM = kLeastBuildingSideM / 4.0;

// Whether `outline` is thinner than kLeastOutlineThicknessM.
bool IsThin(const Ring& outline) {
    double lengthRoundM = 0.0;
    for (std::size_t i = 0; i < outline.size(); ++i) {
        lengthRoundM += DistanceM(outline[i], outline[(i + 1) % outline.size()]);
    }
    const double areaSquareM = std::abs(SignedSquareMetres(std::span<const Ring>(&outline, 1)));
    return 2.0 * areaSquareM < kLeastOutlineThicknessM * lengthRoundM;
}

// The fewest and the most corners of a building's outline.
constexpr std::size_t kLeastCorners = 3;
constexpr std::size_t kMostCorners = 12;
// How far a building that has to be a rectangle may reach beyond its Lot, in grid units, before its
// corners are rounded to the grid, which moves them by up to 0.71 more. The neighbour may reach as
// far over the same side, so the two overlap by up to about 2.4. CheckLayout tells an overlap from
// rounding by shrinking it by kRoundingGu, but rounds the corners of what is left too: along a
// slanted side it already reports some strips 3.5 wide, not only those wider than 4.
constexpr double kMostBeyondLotGu = 0.5;
// The gap of the gate in the middle of a wall, and how long a wall has to be to get one, in metres.
constexpr double kGateM = 3.0;
constexpr double kLeastWallForGateM = 5.0;
// How far the side of a piece that lies at the Lot's side is pushed beyond the Lot before the
// piece is cut out of it, beyond the Lot's own size, in metres, so that the piece takes the Lot's
// shape there.
constexpr double kPushM = 10.0;
// How long a building on a corner Lot of an old town centre may be along each street, in metres.
constexpr double kOldTownCentreCornerM = 12.0;
// The sizes, as shares of its own, and how far further back, in metres, a building that has to be
// a rectangle is tried at when it doesn't fit, in the order they are tried. The first is where its
// piece puts it.
constexpr std::array kTriedSizes = {1.0, 0.9, 0.8, 0.68};
constexpr std::array kTriedShiftsM = {0.0, 1.5, 3.0, 5.0};
// In a Block that stays whole: how near a building may come to an earlier one that it doesn't
// touch, and how far the building in the middle keeps from all others, in metres.
constexpr double kLeastGapM = 6.0;
constexpr double kMiddleGapM = 14.5;
// How far a band of `around` along a side reaches beyond the side's ends, beyond twice the depth
// that it reaches inwards, in metres: where Clipper2's mitre joins turn a corner inwards, the ring
// lies at most twice that depth from the side.
constexpr double kBandBeyondM = 1.0;
// A church: its width and length when its District Kind says nothing, in metres, how long it is
// before it has arms, the side of its square tower, how far its choir reaches in from its end, and
// the half widths of its nave, its choir and the end of its choir, as shares of its width.
constexpr double kChurchWidthM = 26.0;
constexpr double kChurchLengthM = 50.0;
constexpr double kChurchArmsFromM = 40.0;
constexpr double kChurchTowerM = 9.6;
constexpr double kChurchChoirM = 7.0;
constexpr double kChurchNaveShare = 0.36;
constexpr double kChurchChoirShare = 0.75 * kChurchNaveShare;
constexpr double kChurchChoirEndShare = 0.6 * kChurchNaveShare;
// Where a church's arms start along its length, as a share of it, and how far they reach along it,
// as a share of its width.
constexpr double kChurchArmsAtShare = 0.08;
constexpr double kChurchArmsAlongShare = 0.42;

// The kinds of open land in their order in the LotPlacement.
constexpr std::array kOpenLandKinds = {OpenLandKind::Green, OpenLandKind::Courtyard,
                                       OpenLandKind::Playground, OpenLandKind::Garden};

// A rectangle of the Lot's frame that a rule is applied to, in metres, with whether each of its
// sides lies at the Lot's own side.
struct Piece {
    double mLeftM = 0.0;
    double mRightM = 0.0;
    double mFrontM = 0.0;
    double mBackM = 0.0;
    bool mAtLeft = false;
    bool mAtRight = false;
    bool mAtFront = false;
    bool mAtBack = false;
    // KeyOfPart and KeyOfRepeatedPart: the whole Lot is 0.
    std::uint64_t mKey = 0;
    // The key of the innermost repeated part around the piece, or 0.
    std::uint64_t mBuilding = 0;
    // The index of the framed land the piece lies in, whose frame its sides are measured in.
    std::size_t mFramedLand = 0;

    // Whether the piece reaches from one side of the Lot to the other.
    [[nodiscard]] bool ReachesAcross() const noexcept { return mAtLeft && mAtRight; }
};

// The rectangle of `frame` from `leftM` to `rightM` along `across` and from `frontM` to `backM`
// along `back`. `across` and `back` turn as east and north do, so it runs counter-clockwise.
Ring RectangleIn(const LotFrame& frame, double leftM, double rightM, double frontM,
                 double backM) noexcept {
    return {frame.ToGrid(leftM, frontM), frame.ToGrid(rightM, frontM), frame.ToGrid(rightM, backM),
            frame.ToGrid(leftM, backM)};
}

// The piece that reaches across all of `frame`, from `frontM` to `backM` along `back`, at every
// side of it.
Piece WholePiece(const LotFrame& frame, double frontM, double backM) noexcept {
    return Piece{.mLeftM = frame.mLeftM,
                 .mRightM = frame.mRightM,
                 .mFrontM = frontM,
                 .mBackM = backM,
                 .mAtLeft = true,
                 .mAtRight = true,
                 .mAtFront = true,
                 .mAtBack = true};
}

// Land that rules are applied to in a frame of its own, framed land for short: the whole Lot, a
// ring piece of `around` along one side, or the inner area that `around` leaves.
struct FramedLand {
    LotFrame mFrame = {};
    // One area or more: outer rings and their holes.
    Rings mLand = {};
    // The facts there, which differ in `side.number`.
    FactValues mFacts = {};
    // How far a side of a piece at the framed land's side is pushed beyond it, in metres.
    double mMarginM = 0.0;
    // A ring piece, on which a building takes the shape of its land.
    bool mRingPiece = false;
    // Inside the `rest` of an `around`: in the middle of the Block.
    bool mMiddle = false;
};

// The margin of a framed land with the frame `frame`: kPushM beyond its own size.
double MarginOf(const LotFrame& frame) noexcept {
    return kPushM + (frame.mRightM - frame.mLeftM) + (frame.mBackM - frame.mFrontM);
}

// One side of the land that `around` cuts: an edge of one of its rings.
struct AroundSide {
    GridPoint mFrom = {};
    GridPoint mTo = {};
    // The index in the list of sides of the edge that follows it on its ring.
    std::size_t mNext = 0;
};

// One of the two streets at which a corner Lot turns: the frame of its edge, and whether the corner
// lies at the start of that edge rather than its end, as `across` counts.
struct CornerStreet {
    LotFrame mFrame = {};
    bool mCornerAtStart = false;
};

// What a corner Lot adds to its frame.
struct CornerLot {
    // The frame of each edge of the street front that turns: `back` measures from all of them
    // together.
    std::vector<LotFrame> mStreetFrames = {};
    // The two streets at which the Lot turns, when its buildings are at most kOldTownCentreCornerM
    // long along each, as in an old town centre.
    std::optional<std::array<CornerStreet, 2>> mLimited = std::nullopt;
};

// Where a case of a rule stands in the Rule File, for a mistake found while carrying it out.
struct CaseRef {
    FilePosition mPosition = {};
    std::string_view mKeyPath = {};
};

// The tower or an arm of a church, which goes with its nave.
struct ChurchPart {
    // The index in the list of buildings of its nave.
    std::size_t mNave = 0;
    // Whether it is the tower, and the height of the tower's eaves that the church's
    // `tower_height` gives, in metres.
    bool mTower = false;
    std::optional<double> mTowerHeightM = std::nullopt;
};

// A building that passed the basic checks.
struct PlacedBuilding {
    Ring mOutline = {};
    // The land that turns green when the building is left out: what of it isn't open land yet.
    Rings mOwnLand = {};
    // Whether it doesn't lie on its own piece's land exactly, so that open land gives way to it.
    bool mOffPiece = false;
    // The framed land it lies in.
    std::size_t mFramedLand = 0;
    // The word of the fact `building.part`.
    std::string_view mPartWord = {};
    BuildingPart mPart = BuildingPart::MainBuilding;
    RuleSource mPlacedBy = {};
    Place mPlace = {};
    // For the tower and the arms of a church.
    std::optional<ChurchPart> mChurchPart = std::nullopt;
};

// The width and the length of a church, in metres.
struct ChurchSize {
    double mWidthM = kChurchWidthM;
    double mLengthM = kChurchLengthM;
};

// The size of one part of a cut, once it is worked out.
struct Laid {
    std::size_t mPart = 0;
    // For a repeated part, which copy.
    std::optional<std::size_t> mCopy = std::nullopt;
    // Along the cut, in metres.
    double mSizeM = 0.0;
    // For `a x b`, b, across the cut.
    std::optional<double> mCrossM = std::nullopt;
};

// Whether `part` is a side wing or a rear building. Such a building belongs to its Main Building,
// on a Lot with an Amenity too, as long as that Lot has one (GLOSSARY.md).
bool IsSideWingOrRearBuilding(BuildingPart part) noexcept {
    return part == BuildingPart::SideWing || part == BuildingPart::RearBuilding;
}

// Whether `sizeM` fits into `roomM`, both in metres. The corners of a Lot are rounded to the grid,
// so a Lot along a slanted street is up to about kRoundingGu narrower or wider than it was meant to
// be, and so much missing doesn't count. Neither do the last digits of a sum of sizes.
bool Fits(double sizeM, double roomM) noexcept {
    return sizeM - roomM <= GuToMetres(kRoundingGu);
}

std::span<const Ring> One(const Ring& ring) noexcept {
    return {&ring, 1};
}

// Whether the middle of an edge of `outline` lies on `land` (MiddleOnLand).
bool EdgeMiddleOn(const Ring& outline, std::span<const Ring> land) noexcept {
    for (std::size_t i = 0; i < outline.size(); ++i) {
        if (MiddleOnLand(land, outline[i], outline[(i + 1) % outline.size()])) {
            return true;
        }
    }
    return false;
}

// Whether two buildings share a stretch of wall within kRoundingGu, and not just a corner. Where
// such a stretch ends, one of the two outlines has a corner, which lies on the other one grown by
// kRoundingGu. Two such corners more than twice kRoundingGu apart make a stretch: at a corner that
// both share, rounding alone can put theirs that far from each other.
bool ShareWall(const Ring& a, const Ring& b) {
    std::vector<GridPoint> ends;
    const auto addCornersOn = [&ends](const Ring& outline, const Rings& land) {
        std::ranges::copy_if(outline, std::back_inserter(ends), [&land](const GridPoint& corner) {
            return MiddleOnLand(land, corner, corner);
        });
    };
    addCornersOn(a, GrownByRounding(b));
    addCornersOn(b, GrownByRounding(a));
    constexpr std::uint64_t kCornerGu = 2 * kRoundingGu;
    return std::ranges::any_of(ends, [&ends](const GridPoint& from) {
        return std::ranges::any_of(ends, [&from](const GridPoint& to) {
            return SquaredLength(from, to) > kCornerGu * kCornerGu;
        });
    });
}

// The points where the straight line from `from` to `to` meets the edges of `rings`, with its two
// ends, sorted along the line, each once. Where they lie on an edge, they are rounded to the grid.
std::vector<GridPoint> StopsAlong(const GridPoint& from, const GridPoint& to,
                                  std::span<const Ring> rings) {
    std::vector<GridPoint> stops = {from, to};
    for (const Ring& ring : rings) {
        for (std::size_t i = 0; i < ring.size(); ++i) {
            const SegmentIntersection meeting =
                IntersectSegments(from, to, ring[i], ring[(i + 1) % ring.size()]);
            if (meeting.mContact != SegmentContact::None) {
                stops.push_back(meeting.mPoint);
            }
            if (meeting.mContact == SegmentContact::Overlapping) {
                stops.push_back(meeting.mOverlapEnd);
            }
        }
    }
    const auto alongLine = [&](const GridPoint& point) {
        return Multiply(point.mEast - from.mEast, to.mEast - from.mEast) +
               Multiply(point.mNorth - from.mNorth, to.mNorth - from.mNorth);
    };
    std::ranges::sort(stops, [&](const GridPoint& a, const GridPoint& b) {
        const Int128 alongA = alongLine(a);
        const Int128 alongB = alongLine(b);
        return alongA != alongB ? alongA < alongB : a < b;
    });
    const auto repeated = std::ranges::unique(stops);
    stops.erase(repeated.begin(), repeated.end());
    return stops;
}

// The parts of the straight line from `from` to `to` between whose stops (StopsAlong of `rings`)
// `keep` holds for the middle, in the direction of the line, those that follow each other joined.
template <class Keep>
std::vector<Path> PartsWhere(const GridPoint& from, const GridPoint& to,
                             std::span<const Ring> rings, const Keep& keep) {
    const std::vector<GridPoint> stops = StopsAlong(from, to, rings);
    std::vector<Path> parts;
    bool goesOn = false;
    for (std::size_t i = 0; i + 1 < stops.size(); ++i) {
        const bool kept = keep(stops[i], stops[i + 1]);
        if (kept && goesOn) {
            parts.back().back() = stops[i + 1];
        } else if (kept) {
            parts.push_back(Path{stops[i], stops[i + 1]});
        }
        goesOn = kept;
    }
    return parts;
}

// The parts of the straight line from `from` to `to` that don't lie inside `outline`, in the
// direction of the line. Where they end at the outline, their ends are rounded to the grid.
std::vector<Path> PartsOutside(const GridPoint& from, const GridPoint& to, const Ring& outline) {
    return PartsWhere(from, to, std::span(&outline, 1),
                      [&outline](const GridPoint& start, const GridPoint& end) {
                          return LocateMiddle(outline, start, end) != RingSide::Inside;
                      });
}

// The parts of the straight line from `from` to `to` that lie on the area `land`, its edges
// included (MiddleOnLand), in the direction of the line. Where they end at an edge of the area,
// their ends are rounded to the grid.
std::vector<Path> PartsOnLand(const GridPoint& from, const GridPoint& to,
                              std::span<const Ring> land) {
    return PartsWhere(from, to, land, [&land](const GridPoint& start, const GridPoint& end) {
        return MiddleOnLand(land, start, end);
    });
}

// Carries out the rules of one District Kind on one Lot.
class Placer {
public:
    Placer(const Layout& layout, std::uint32_t lot, const RuleFile& file, std::size_t kind,
           const PlacementSettings& settings, const LotFrame& frame, FactValues facts,
           const Place& place, std::optional<CornerLot> corner, bool wholeBlock,
           AcrossSpan frontAcross)
        : mLotIndex(lot), mLot(layout.mLots[lot]), mFile(file), mKindIndex(kind),
          mKind(file.mDistrictKinds[kind]), mPlace(place), mEvaluator(file, kind, settings.mSeed),
          mCorner(std::move(corner)), mFrontAcross(frontAcross), mWholeBlock(wholeBlock) {
        mFramedLands.push_back(FramedLand{.mFrame = frame,
                                          .mLand = mLot.mArea,
                                          .mFacts = std::move(facts),
                                          .mMarginM = MarginOf(frame)});
        KeepChoicesOfLot(mEvaluator, mKind, mLot, mPlace);
        if (const std::optional<std::uint32_t> partnerLot = mLot.mPartner) {
            const std::optional<GridPoint> own = Centroid(mLot.mArea);
            const std::optional<GridPoint> partner = Centroid(layout.mLots[*partnerLot].mArea);
            if (own.has_value() && partner.has_value()) {
                const double ownAcross = frame.AcrossOf(*own);
                const double partnerAcross = frame.AcrossOf(*partner);
                if (ownAcross != partnerAcross) {
                    mPairedSideIsRight = partnerAcross > ownAcross;
                }
            }
        }
    }

    // The area of the Lot's Block and what its sides face, for `street.park` in `around`; none
    // when nothing is known of them. Both have to outlive the Placer.
    void SetBlockSides(const Rings& area, const SidesOfBlock* sides) noexcept {
        mBlockArea = &area;
        mBlockSides = sides;
    }

    // Carries out the rule at `rule` on the whole Lot. Returns the mistake in the file, if any.
    std::optional<Error> Run(std::size_t rule) {
        // Back to the Lot's deepest point, not only over `lot.depth`: on a slanted Lot, a front row
        // that is deeper than one corner still fits over the rest of the width, and its buildings
        // are cut to the Lot.
        const LotFrame& frame = mFramedLands.front().mFrame;
        Piece whole = WholePiece(frame, 0.0, frame.mBackM);
        whole.mLeftM = mFrontAcross.mLeftM;
        whole.mRightM = mFrontAcross.mRightM;
        ApplyRule(rule, whole, 1, nullptr);
        return mError;
    }

    // What the rules made.
    LotPlacement Finish() {
        LotPlacement placement;
        std::vector<bool> kept =
            mWholeBlock ? KeptBySpacing() : std::vector<bool>(mBuildings.size(), true);
        // The tower and the arms of a church go with its nave, which was placed before them.
        for (std::size_t i = 0; i < mBuildings.size(); ++i) {
            const std::optional<ChurchPart>& church = mBuildings[i].mChurchPart;
            kept[i] = kept[i] && (!church.has_value() || kept[church->mNave]);
        }
        const std::vector<std::optional<std::size_t>> bayOn = BuildingsUnderBays(kept);
        for (std::size_t i = 0; i < mBuildings.size(); ++i) {
            kept[i] = kept[i] && (mBuildings[i].mPart != BuildingPart::Bay || bayOn[i].has_value());
        }
        if (mLot.mAmenity.has_value()) {
            MakeMainBuildingsWhereNoneIsKept(kept);
        }
        // The index in the Footprints of each building that is kept.
        std::vector<std::uint32_t> footprintOf(mBuildings.size(), 0);
        std::vector<Ring> outlinesOffPiece;
        for (std::size_t i = 0; i < mBuildings.size(); ++i) {
            const PlacedBuilding& building = mBuildings[i];
            if (!kept[i]) {
                AddOpenLand(OpenLandKind::Green, building.mOwnLand);
                continue;
            }
            footprintOf[i] = static_cast<std::uint32_t>(placement.mFootprints.size());
            // A Bay copies the building it stands on, which may come later: it is filled in below.
            placement.mFootprints.push_back(
                building.mPart == BuildingPart::Bay
                    ? Footprint{.mLot = mLotIndex, .mPart = BuildingPart::Bay}
                    : FootprintOf(building));
            if (building.mOffPiece) {
                outlinesOffPiece.push_back(building.mOutline);
            }
        }
        for (std::size_t i = 0; i < mBuildings.size(); ++i) {
            const std::optional<ChurchPart>& church = mBuildings[i].mChurchPart;
            if (church.has_value() && kept[i]) {
                placement.mFootprints[footprintOf[i]].mMainBuilding = footprintOf[church->mNave];
            }
        }
        AssignMainBuildings(placement.mFootprints);
        for (std::size_t i = 0; i < mBuildings.size(); ++i) {
            const std::optional<std::size_t> on = bayOn[i];
            if (kept[i] && on.has_value()) {
                const std::uint32_t under = footprintOf[*on];
                placement.mFootprints[footprintOf[i]] =
                    BayFootprint(mBuildings[i], placement.mFootprints[under], under);
            }
        }
        const std::uint32_t block = mLot.mBlock;
        for (const OpenLandKind kind : kOpenLandKinds) {
            const std::vector<Ring>& pieces = mOpenLand[static_cast<std::size_t>(kind)];
            if (pieces.empty()) {
                continue;
            }
            std::optional<std::vector<Rings>> areas;
            if (outlinesOffPiece.empty()) {
                areas = JoinLand(pieces);
            } else {
                const std::optional<Rings> free =
                    Boolean(BooleanOperation::Difference, pieces, outlinesOffPiece);
                areas = free.has_value() ? JoinLand(*free) : std::nullopt;
            }
            // When Clipper2 fails, which on the grid is our bug, this open land is left out.
            for (Rings& area : areas.value_or(std::vector<Rings>{})) {
                placement.mOpenLand.push_back(OpenLand{
                    .mKind = kind, .mBlock = block, .mLot = mLotIndex, .mArea = std::move(area)});
            }
        }
        // A wall gives way to a building that left its piece too.
        std::vector<Path> walls = std::move(mWallLines);
        for (const Ring& outline : outlinesOffPiece) {
            std::vector<Path> outside;
            for (const Path& wall : walls) {
                std::ranges::move(PartsOutside(wall.front(), wall.back(), outline),
                                  std::back_inserter(outside));
            }
            walls = std::move(outside);
        }
        for (Path& line : walls) {
            placement.mWalls.push_back(
                WallLine{.mBlock = block, .mLot = mLotIndex, .mLine = std::move(line)});
        }
        return placement;
    }

private:
    // The facts on `piece`.
    [[nodiscard]] const FactValues& FactsOf(const Piece& piece) const noexcept {
        return mFramedLands[piece.mFramedLand].mFacts;
    }

    // Where the rules are applied on `piece`.
    [[nodiscard]] Place PlaceOf(const Piece& piece) const noexcept {
        Place place = mPlace;
        place.mPiece = piece.mKey;
        place.mBuilding = piece.mBuilding;
        return place;
    }

    void Fail(const CaseRef& where, std::string message) {
        if (!mError.has_value()) {
            mError = Error{.mCode = ErrorCode::RuleFileInvalid,
                           .mMessage = std::move(message),
                           .mKeyPath = std::string(where.mKeyPath),
                           .mLine = where.mPosition.mLine,
                           .mColumn = where.mPosition.mColumn};
        }
    }

    // Carries out the rule at `rule` on `piece`, `level` rules deep, named by the case `caller`.
    void ApplyRule(std::size_t rule, const Piece& piece, std::size_t level, const CaseRef* caller) {
        if (mError.has_value()) {
            return;
        }
        if (level > kMostRuleLevels) {
            CITY_GRAMMAR_ASSERT(caller != nullptr, "a rule deeper than the first has a caller");
            Fail(
                caller != nullptr ? *caller : CaseRef{},
                std::format("the rules call each other more than {} levels deep", kMostRuleLevels));
            return;
        }
        CITY_GRAMMAR_ASSERT(rule < mKind.mPlacementRules.size(), "the rule exists");
        const RuleDefinition& definition = mKind.mPlacementRules[rule];
        const Place place = PlaceOf(piece);
        std::optional<std::size_t> at =
            mEvaluator.FirstCase(definition.mCases, definition.mName, FactsOf(piece), place);
        while (at.has_value()) {
            const Located<Rule>& what = definition.mCases[*at].mDo;
            const CaseRef here{.mPosition = what.mPosition,
                               .mKeyPath = *at < definition.mCaseKeyPaths.size()
                                               ? std::string_view(definition.mCaseKeyPaths[*at])
                                               : std::string_view{}};
            const RuleSource source{.mDistrictKind = mKind.mName,
                                    .mSection = Section::Placement,
                                    .mName = definition.mName,
                                    .mCase = static_cast<std::uint32_t>(*at)};
            if (what.mValue.mKind == RuleKind::Shape) {
                ApplyName(what.mValue.mShape, piece, source, level, here);
                return;
            }
            if (TryCut(what.mValue, piece, source, level, here)) {
                return;
            }
            at = mEvaluator.FirstCase(definition.mCases, definition.mName, FactsOf(piece), place,
                                      *at + 1);
        }
        // No case applies: the land stays green, which is no mistake.
        MakeOpenLand(OpenLandKind::Green, piece);
    }

    // Makes `name`, a rule or a Shape, of `piece`, which the case `here` of `source` gave.
    void ApplyName(const Name& name, const Piece& piece, const RuleSource& source,
                   std::size_t level, const CaseRef& here) {
        if (mError.has_value()) {
            return;
        }
        if (name.mKind == NameKind::Rule) {
            ApplyRule(name.mIndex, piece, level + 1, &here);
            return;
        }
        CITY_GRAMMAR_ASSERT(name.mKind == NameKind::Shape && name.mIndex < Shapes().size(),
                            "a rule names rules and Shapes");
        MakeShape(Shapes()[name.mIndex].mName, piece, source);
    }

    void MakeShape(std::string_view shape, const Piece& piece, const RuleSource& source) {
        if (shape == "Front") {
            MakeBuilding("main_building", BuildingPart::MainBuilding, piece, source);
        } else if (shape == "SideWing") {
            MakeBuilding("side_wing", BuildingPart::SideWing, piece, source);
        } else if (shape == "RearBuilding") {
            MakeBuilding("rear_building", BuildingPart::RearBuilding, piece, source);
        } else if (shape == "Garage") {
            MakeBuilding("garage", BuildingPart::Garage, piece, source);
        } else if (shape == "Shed") {
            MakeBuilding("shed", BuildingPart::Shed, piece, source);
        } else if (shape == "Bay") {
            MakeBuilding("bay", BuildingPart::Bay, piece, source);
        } else if (shape == "Church") {
            MakeChurch(piece, source);
        } else if (shape == "Courtyard") {
            MakeOpenLand(OpenLandKind::Courtyard, piece);
        } else if (shape == "Playground") {
            MakeOpenLand(OpenLandKind::Playground, piece);
        } else if (shape == "Wall") {
            MakeWall(piece);
        } else {
            // Green.
            MakeOpenLand(OpenLandKind::Green, piece);
        }
    }

    // Which side a cut starts from: whether it is the right one. None when the cut doesn't fit.
    std::optional<bool> FromRight(const std::optional<Side>& side, const Piece& piece) {
        if (!side.has_value()) {
            return false;
        }
        switch (side->mKind) {
        case SideKind::Left:
            return false;
        case SideKind::Right:
            return true;
        case SideKind::PairedSide:
            return mPairedSideIsRight;
        case SideKind::Choice:
            break;
        }
        const std::optional<NumberOrWord> result =
            mEvaluator.ChoiceResult(side->mChoice.mIndex, FactsOf(piece), PlaceOf(piece));
        const std::string* word = result.has_value() ? std::get_if<std::string>(&*result) : nullptr;
        if (word == nullptr) {
            return std::nullopt;
        }
        return *word == "right";
    }

    // A size in metres from `calculation` with `facts` at `place`, or none when it gives no value
    // or is below 0 by more than rounding explains.
    std::optional<double> SizeOf(const Calculation& calculation, const FactValues& facts,
                                 const Place& place) {
        const std::optional<double> size = mEvaluator.Calculate(calculation, facts, place);
        if (!size.has_value() || !Fits(0.0, *size)) {
            return std::nullopt;
        }
        return std::max(*size, 0.0);
    }

    // Carries out the cut `rule` on `piece`, the case `here` of `source`. Returns whether the cut
    // fits; when it doesn't, it has made nothing.
    bool TryCut(const Rule& rule, const Piece& piece, const RuleSource& source, std::size_t level,
                const CaseRef& here) {
        if (rule.mDirection == CutDirection::Around) {
            return TryAround(rule, piece, source, level, here);
        }
        if (rule.mDirection != CutDirection::Back && rule.mDirection != CutDirection::Across) {
            // `up` belongs to Buildings.
            return false;
        }
        const bool across = rule.mDirection == CutDirection::Across;
        const double length = across ? piece.mRightM - piece.mLeftM : piece.mBackM - piece.mFrontM;
        const double width = across ? piece.mBackM - piece.mFrontM : piece.mRightM - piece.mLeftM;
        const std::optional<bool> fromRight = FromRight(rule.mFrom, piece);
        if (!fromRight.has_value()) {
            return false;
        }
        const Place place = PlaceOf(piece);
        // Framed lands live in a deque, so this stays valid while the parts add more.
        const FactValues& facts = FactsOf(piece);
        const auto copyPlace = [&](std::size_t part, std::size_t copy) {
            Place at = place;
            at.mPiece = KeyOfRepeatedPart(piece.mKey, part, copy);
            at.mBuilding = at.mPiece;
            return at;
        };

        // The sizes, with the first part of each `repeat` counted as fixed.
        std::vector<Laid> sized;
        double fixedM = 0.0;
        std::size_t rests = 0;
        std::size_t atLeasts = 0;
        for (std::size_t part = 0; part < rule.mParts.size(); ++part) {
            const CutPart& cutPart = rule.mParts[part];
            Laid one{.mPart = part};
            if (cutPart.mKind == SizeKind::Rest) {
                ++rests;
                sized.push_back(one);
                continue;
            }
            CITY_GRAMMAR_ASSERT(!cutPart.mSizes.empty(), "a size has a calculation");
            const bool repeat = cutPart.mKind == SizeKind::Repeat;
            const std::optional<double> size =
                SizeOf(cutPart.mSizes.front(), facts, repeat ? copyPlace(part, 0) : place);
            if (!size.has_value()) {
                return false;
            }
            one.mSizeM = *size;
            if (repeat) {
                one.mCopy = 0;
            }
            if (cutPart.mKind == SizeKind::Rectangle) {
                CITY_GRAMMAR_ASSERT(cutPart.mSizes.size() == 2, "a rectangle has two sizes");
                const std::optional<double> cross = SizeOf(cutPart.mSizes.back(), facts, place);
                if (!cross.has_value() || !Fits(*cross, width)) {
                    return false;
                }
                one.mCrossM = cross;
            }
            atLeasts += cutPart.mKind == SizeKind::AtLeast ? 1 : 0;
            fixedM += *size;
            sized.push_back(one);
        }
        if (!Fits(fixedM, length)) {
            return false;
        }

        // As many more copies of each `repeat` as fit, each with a size of its own.
        double freeM = length - fixedM;
        std::vector<Laid> laid;
        for (const Laid& one : sized) {
            laid.push_back(one);
            if (!one.mCopy.has_value() || one.mSizeM <= 0.0) {
                // A part of size 0 makes nothing, and repeating it would never end.
                continue;
            }
            for (std::size_t copy = 1;; ++copy) {
                if (mParts + laid.size() > kMostPartsOnLot) {
                    Fail(here, std::format("the rules make more than {} parts on one Lot",
                                           kMostPartsOnLot));
                    return true;
                }
                const std::optional<double> size = SizeOf(rule.mParts[one.mPart].mSizes.front(),
                                                          facts, copyPlace(one.mPart, copy));
                // One more part fits when less than kRepeatSlackM is missing.
                if (!size.has_value() || *size <= 0.0 || *size - freeM >= kRepeatSlackM) {
                    break;
                }
                laid.push_back(Laid{.mPart = one.mPart, .mCopy = copy, .mSizeM = *size});
                freeM -= *size;
            }
        }

        // What is left goes to `rest`, else stretches the repeated parts, else goes to the
        // `at least` parts, else stays green at the end.
        double repeatedM = 0.0;
        for (const Laid& one : laid) {
            repeatedM += one.mCopy.has_value() ? one.mSizeM : 0.0;
        }
        double restM = 0.0;
        double stretch = 1.0;
        double atLeastExtraM = 0.0;
        double greenM = 0.0;
        if (rests > 0) {
            restM = std::max(freeM, 0.0) / static_cast<double>(rests);
        }
        if (repeatedM > 0.0 && (rests == 0 || freeM < 0.0)) {
            stretch = (repeatedM + freeM) / repeatedM;
        } else if (rests == 0 && atLeasts > 0) {
            atLeastExtraM = freeM / static_cast<double>(atLeasts);
        } else if (rests == 0) {
            greenM = freeM;
        }
        for (Laid& one : laid) {
            switch (rule.mParts[one.mPart].mKind) {
            case SizeKind::Rest:
                one.mSizeM = restM;
                break;
            case SizeKind::AtLeast:
                one.mSizeM += atLeastExtraM;
                break;
            case SizeKind::Repeat:
                one.mSizeM *= stretch;
                break;
            case SizeKind::Length:
            case SizeKind::Rectangle:
                break;
            }
        }

        // Lay the parts out from the start side.
        std::size_t last = laid.size();
        for (std::size_t i = 0; i < laid.size(); ++i) {
            last = laid[i].mSizeM > 0.0 ? i : last;
        }
        // A strip as thin as rounding isn't land of its own: the last part takes it.
        const bool fillsEnd = Fits(greenM, 0.0);
        double atM = 0.0;
        for (std::size_t i = 0; i < laid.size() && !mError.has_value(); ++i) {
            const Laid& one = laid[i];
            // Never beyond the piece, where fixed sizes are too long by rounding.
            const double beginM = std::min(atM, length);
            atM = std::min(atM + one.mSizeM, length);
            if (one.mSizeM <= 0.0) {
                continue;
            }
            const bool atStart = beginM == 0.0;
            const bool atEnd = i == last && fillsEnd;
            if (++mParts > kMostPartsOnLot) {
                Fail(here,
                     std::format("the rules make more than {} parts on one Lot", kMostPartsOnLot));
                return true;
            }
            Piece sub = Along(piece, across, *fromRight, beginM, atM, atStart, atEnd);
            if (one.mCopy.has_value()) {
                sub.mKey = KeyOfRepeatedPart(piece.mKey, one.mPart, *one.mCopy);
                sub.mBuilding = sub.mKey;
            } else {
                sub.mKey = KeyOfPart(piece.mKey, one.mPart);
            }
            if (one.mCrossM.has_value()) {
                // `a x b` lies at the start of the other way: at the front of an `across` cut and
                // at the `from` side of a `back` cut. The land beside it stays green.
                const double crossM = *one.mCrossM;
                const bool full = Fits(width, crossM);
                Piece beside =
                    Along(sub, !across, !across && *fromRight, crossM, width, crossM <= 0.0, true);
                sub = Along(sub, !across, !across && *fromRight, 0.0, crossM, true, full);
                if (!full) {
                    MakeOpenLand(OpenLandKind::Green, beside);
                }
                if (crossM <= 0.0) {
                    continue;
                }
            }
            ApplyName(rule.mParts[one.mPart].mShape, sub, source, level, here);
        }
        if (!fillsEnd && !mError.has_value()) {
            MakeOpenLand(OpenLandKind::Green,
                         Along(piece, across, *fromRight, atM, length, atM == 0.0, true));
        }
        return true;
    }

    // Carries out the cut `around` on `piece`, the case `here` of `source`: rings from the edge of
    // its land inwards, outermost first, each part in turn its size deep, by OffsetRings with mitre
    // joins, and the first `rest` the inner area left. Parts after it make nothing, and without
    // one the inner area stays green. `at least` is its size. Returns whether the cut fits: whether
    // some land is left inside all the parts' sizes. When it doesn't, it has made nothing.
    bool TryAround(const Rule& rule, const Piece& piece, const RuleSource& source,
                   std::size_t level, const CaseRef& here) {
        const Place place = PlaceOf(piece);
        std::vector<double> sizes(rule.mParts.size(), 0.0);
        std::optional<std::size_t> restPart;
        double totalM = 0.0;
        for (std::size_t part = 0; part < rule.mParts.size() && !restPart.has_value(); ++part) {
            const CutPart& cutPart = rule.mParts[part];
            if (cutPart.mKind == SizeKind::Rest) {
                restPart = part;
                continue;
            }
            CITY_GRAMMAR_ASSERT(!cutPart.mSizes.empty(), "a size has a calculation");
            const std::optional<double> size =
                SizeOf(cutPart.mSizes.front(), FactsOf(piece), place);
            if (!size.has_value()) {
                return false;
            }
            sizes[part] = *size;
            totalM += *size;
        }
        // When Clipper2 fails, which on the grid is our bug, the piece is left out.
        const std::optional<Rings> land = LandOf(piece);
        if (!land.has_value()) {
            return true;
        }
        const std::optional<Rings> inner =
            OffsetRings(*land, -MetresToGu(totalM), OffsetJoin::Mitre);
        if (!inner.has_value()) {
            return true;
        }
        if (inner->empty()) {
            return false;
        }
        const std::vector<AroundSide> sides = SidesOf(*land);
        Rings outer = *land;
        double atM = 0.0;
        for (std::size_t part = 0; part < rule.mParts.size() && !mError.has_value(); ++part) {
            if (restPart.has_value() && part >= *restPart) {
                break;
            }
            if (sizes[part] <= 0.0) {
                continue;
            }
            const double fromM = atM;
            atM += sizes[part];
            std::optional<Rings> within =
                atM == totalM ? inner : OffsetRings(*land, -MetresToGu(atM), OffsetJoin::Mitre);
            const std::optional<Rings> ring =
                within.has_value() ? Boolean(BooleanOperation::Difference, outer, *within)
                                   : std::nullopt;
            if (!ring.has_value() || !within.has_value()) {
                continue;
            }
            CutRing(*ring, sides, fromM, atM, rule.mParts[part].mShape, piece,
                    KeyOfPart(piece.mKey, part), source, level, here);
            outer = std::move(*within);
        }
        if (mError.has_value()) {
            return true;
        }
        if (!restPart.has_value()) {
            AddOpenLand(OpenLandKind::Green, *inner);
            return true;
        }
        // When Clipper2 fails, which on the grid is our bug, the inner area is left out.
        std::vector<Rings> areas =
            BooleanAreas(BooleanOperation::Union, *inner, {}).value_or(std::vector<Rings>{});
        const std::uint64_t restKey = KeyOfPart(piece.mKey, *restPart);
        for (std::size_t area = 0; area < areas.size(); ++area) {
            if (mError.has_value() || !CountPart(here)) {
                return true;
            }
            Rings areaLand = std::move(areas[area]);
            const Ring& outline = areaLand.front();
            const LotFrame frame = FrameOfEdge(outline, LongestEdge(outline));
            FactValues facts = FactsOf(piece);
            facts.Set("side.number", 0.0);
            mFramedLands.push_back(FramedLand{.mFrame = frame,
                                              .mLand = std::move(areaLand),
                                              .mFacts = std::move(facts),
                                              .mMarginM = MarginOf(frame),
                                              .mRingPiece = false,
                                              .mMiddle = true});
            Piece whole = WholePiece(frame, 0.0, frame.mDepthM);
            whole.mKey = KeyOfPart(restKey, area);
            whole.mBuilding = piece.mBuilding;
            whole.mFramedLand = mFramedLands.size() - 1;
            ApplyName(rule.mParts[*restPart].mShape, whole, source, level, here);
        }
        return true;
    }

    // Counts one more part on the Lot. Returns false, having failed with the case `here`, when
    // there are more than kMostPartsOnLot.
    bool CountPart(const CaseRef& here) {
        if (++mParts > kMostPartsOnLot) {
            Fail(here,
                 std::format("the rules make more than {} parts on one Lot", kMostPartsOnLot));
            return false;
        }
        return true;
    }

    // The sides of `land` for `around`: the edges of each of its rings, its straight points left
    // out, in the order of the rings.
    static std::vector<AroundSide> SidesOf(const Rings& land) {
        std::vector<AroundSide> sides;
        for (Ring ring : land) {
            DropStraightPoints(ring);
            if (ring.size() < kLeastCorners) {
                continue;
            }
            const std::size_t first = sides.size();
            for (std::size_t i = 0; i < ring.size(); ++i) {
                const std::size_t next = i + 1 < ring.size() ? first + i + 1 : first;
                sides.push_back(AroundSide{
                    .mFrom = ring[i], .mTo = ring[(i + 1) % ring.size()], .mNext = next});
            }
        }
        return sides;
    }

    // Cuts the ring `ring` of `around`, from `fromM` to `toM` in from the edge of `piece`'s land,
    // into one ring piece for each of `sides`, and makes `shape` of each: the part of the ring
    // within the band of its side and not within that of the next side, so that each owns its
    // first corner. `side.number` is 1 on the longest side, the first of them when two are as
    // long, and counts on round the rings. `partKey` keys the ring.
    void CutRing(const Rings& ring, std::span<const AroundSide> sides, double fromM, double toM,
                 const Name& shape, const Piece& piece, std::uint64_t partKey,
                 const RuleSource& source, std::size_t level, const CaseRef& here) {
        if (sides.empty()) {
            return;
        }
        std::size_t longest = 0;
        for (std::size_t i = 1; i < sides.size(); ++i) {
            if (SquaredLength(sides[i].mFrom, sides[i].mTo) >
                SquaredLength(sides[longest].mFrom, sides[longest].mTo)) {
                longest = i;
            }
        }
        const double beyondM = (2.0 * toM) + kBandBeyondM;
        Rings bands;
        for (const AroundSide& side : sides) {
            const LotFrame frame = FrameOfLine(side.mFrom, side.mTo, {side.mFrom, side.mTo});
            bands.push_back(RectangleIn(frame, -beyondM, frame.mRightM + beyondM, -beyondM, toM));
        }
        // Land of the ring in no band, which odd shapes may leave, stays green.
        const std::optional<Rings> outside = Boolean(BooleanOperation::Difference, ring, bands);
        if (outside.has_value() && !IsRounding(*outside)) {
            AddOpenLand(OpenLandKind::Green, *outside);
        }
        for (std::size_t i = 0; i < sides.size() && !mError.has_value(); ++i) {
            const AroundSide& side = sides[i];
            // When Clipper2 fails, which on the grid is our bug, the ring piece is left out.
            const std::optional<Rings> inBand =
                Boolean(BooleanOperation::Intersection, ring, One(bands[i]));
            std::vector<Rings> areas =
                inBand.has_value()
                    ? BooleanAreas(BooleanOperation::Difference, *inBand, One(bands[side.mNext]))
                          .value_or(std::vector<Rings>{})
                    : std::vector<Rings>{};
            const double number =
                static_cast<double>(((i + sides.size() - longest) % sides.size()) + 1);
            const std::uint64_t sideKey = KeyOfPart(partKey, i);
            for (std::size_t area = 0; area < areas.size(); ++area) {
                if (mError.has_value() || !CountPart(here)) {
                    return;
                }
                Rings areaLand = std::move(areas[area]);
                LotFrame frame = FrameOfLine(side.mFrom, side.mTo, areaLand.front());
                frame.mFrontM = fromM;
                frame.mBackM = toM;
                frame.mDepthM = toM - fromM;
                FactValues facts = FactsOf(piece);
                facts.Set("side.number", number);
                facts.Set("street.park",
                          mBlockSides != nullptr &&
                              EdgeFacesPark(*mBlockArea, *mBlockSides, side.mFrom, side.mTo));
                const bool middle = mFramedLands[piece.mFramedLand].mMiddle;
                mFramedLands.push_back(FramedLand{.mFrame = frame,
                                                  .mLand = std::move(areaLand),
                                                  .mFacts = std::move(facts),
                                                  .mMarginM = MarginOf(frame),
                                                  .mRingPiece = true,
                                                  .mMiddle = middle});
                Piece ringPiece = WholePiece(frame, fromM, toM);
                ringPiece.mKey = KeyOfPart(sideKey, area);
                ringPiece.mBuilding = piece.mBuilding;
                ringPiece.mFramedLand = mFramedLands.size() - 1;
                ApplyName(shape, ringPiece, source, level, here);
            }
        }
    }

    // The part of `piece` from `beginM` to `endM` along the way `across` or `back`, counted from
    // its right side when `fromRight`, else from its left side or its front. `atStart` and `atEnd`
    // say whether it reaches the piece's start and end, and then it takes the piece's side
    // exactly, so that no rounding leaves a sliver.
    static Piece Along(const Piece& piece, bool across, bool fromRight, double beginM, double endM,
                       bool atStart, bool atEnd) noexcept {
        Piece part = piece;
        if (!across) {
            part.mFrontM = atStart ? piece.mFrontM : piece.mFrontM + beginM;
            part.mBackM = atEnd ? piece.mBackM : piece.mFrontM + endM;
            part.mAtFront = piece.mAtFront && atStart;
            part.mAtBack = piece.mAtBack && atEnd;
        } else if (!fromRight) {
            part.mLeftM = atStart ? piece.mLeftM : piece.mLeftM + beginM;
            part.mRightM = atEnd ? piece.mRightM : piece.mLeftM + endM;
            part.mAtLeft = piece.mAtLeft && atStart;
            part.mAtRight = piece.mAtRight && atEnd;
        } else {
            part.mRightM = atStart ? piece.mRightM : piece.mRightM - beginM;
            part.mLeftM = atEnd ? piece.mLeftM : piece.mRightM - endM;
            part.mAtRight = piece.mAtRight && atStart;
            part.mAtLeft = piece.mAtLeft && atEnd;
        }
        return part;
    }

    // The rectangle of `piece` in the frame of its framed land as a counter-clockwise ring, with
    // its sides that lie at the framed land's sides pushed beyond it when `pushed`.
    [[nodiscard]] Ring RectangleOf(const Piece& piece, bool pushed) const noexcept {
        const FramedLand& land = mFramedLands[piece.mFramedLand];
        const LotFrame& frame = land.mFrame;
        const double marginM = land.mMarginM;
        double left = piece.mLeftM;
        double right = piece.mRightM;
        double front = piece.mFrontM;
        double back = piece.mBackM;
        if (pushed) {
            left = piece.mAtLeft ? frame.mLeftM - marginM : left;
            right = piece.mAtRight ? frame.mRightM + marginM : right;
            front = piece.mAtFront ? frame.mFrontM - marginM : front;
            back = piece.mAtBack ? frame.mBackM + marginM : back;
        }
        return RectangleIn(frame, left, right, front, back);
    }

    // Whether `piece` lies on the corner Lot's own land, where `back` measures from its whole
    // street front.
    [[nodiscard]] bool OnCornerLot(const Piece& piece) const noexcept {
        return mCorner.has_value() && piece.mFramedLand == 0;
    }

    // The band from `fromM` to `toM` along `back` of `frame`, as a ring that reaches beyond the Lot
    // both ways along `across`.
    [[nodiscard]] Ring StripOf(const LotFrame& frame, double fromM, double toM) const noexcept {
        const double marginM = mFramedLands.front().mMarginM;
        const double leftM = frame.mLeftM - marginM;
        const double rightM = frame.mRightM + marginM;
        return RectangleIn(frame, leftM, rightM, fromM, toM);
    }

    // The land of `piece` in its framed land, or none when Clipper2 fails. On a corner Lot, `back`
    // measures from all the edges of its street front together: the piece is the band between its
    // front and its back from all of them, within its `across` sides.
    [[nodiscard]] std::optional<Rings> LandOf(const Piece& piece) const {
        const Rings& framedLand = mFramedLands[piece.mFramedLand].mLand;
        // mCorner is tested here, not by OnCornerLot, so that clang-tidy sees it below.
        if (!mCorner.has_value() || piece.mFramedLand != 0) {
            const Ring rectangle = RectangleOf(piece, true);
            return Boolean(BooleanOperation::Intersection, One(rectangle), framedLand);
        }
        Piece sides = piece;
        sides.mAtFront = true;
        sides.mAtBack = true;
        const Ring rectangle = RectangleOf(sides, true);
        std::optional<Rings> land =
            Boolean(BooleanOperation::Intersection, One(rectangle), framedLand);
        Rings nearer;
        Rings before;
        for (const LotFrame& street : mCorner->mStreetFrames) {
            const double fromM = street.mFrontM - mFramedLands.front().mMarginM;
            nearer.push_back(StripOf(street, fromM, piece.mBackM));
            before.push_back(StripOf(street, fromM, piece.mFrontM));
        }
        if (land.has_value() && !piece.mAtBack) {
            land = Boolean(BooleanOperation::Intersection, *land, nearer);
        }
        if (land.has_value() && !piece.mAtFront) {
            land = Boolean(BooleanOperation::Difference, *land, before);
        }
        return land;
    }

    void MakeOpenLand(OpenLandKind kind, const Piece& piece) {
        // When Clipper2 fails, which on the grid is our bug, the piece is left out.
        const std::optional<Rings> land = LandOf(piece);
        if (land.has_value()) {
            AddOpenLand(kind, *land);
        }
    }

    // Adds `land` to the open land of kind `kind`.
    void AddOpenLand(OpenLandKind kind, std::span<const Ring> land) {
        std::vector<Ring>& rings = mOpenLand[static_cast<std::size_t>(kind)];
        rings.insert(rings.end(), land.begin(), land.end());
    }

    void MakeBuilding(std::string_view partWord, BuildingPart part, const Piece& piece,
                      const RuleSource& source) {
        // The building of an Amenity is a Main Building (GLOSSARY.md). A side wing or a rear
        // building stays what it is, unless the Lot has no Main Building (Finish).
        if (mLot.mAmenity.has_value() && part != BuildingPart::Bay &&
            !IsSideWingOrRearBuilding(part)) {
            partWord = "main_building";
            part = BuildingPart::MainBuilding;
        }
        const bool reachesAcross = piece.ReachesAcross();
        const bool largeEnough = Fits(kLeastBuildingSideM, piece.mRightM - piece.mLeftM) &&
                                 Fits(kLeastBuildingSideM, piece.mBackM - piece.mFrontM);
        std::optional<Ring> outline = largeEnough ? OutlineOf(piece) : std::nullopt;
        // On a Lot of a whole Block, the land of a piece at a sharp corner of the Block can be a
        // sliver, though its frame is large (#394).
        if (outline.has_value() && (Overlaps(*outline) || (mWholeBlock && IsThin(*outline)))) {
            outline.reset();
        }
        // On a corner Lot, a piece's land isn't a rectangle of the frame, so a rectangle on it
        // may leave some over.
        bool onPiece = !OnCornerLot(piece);
        if (!outline.has_value() && largeEnough && !reachesAcross) {
            outline = TriedRectangle(piece);
            onPiece = false;
        }
        if (outline.has_value() && mCorner.has_value() && piece.mFramedLand == 0 &&
            mCorner->mLimited.has_value()) {
            outline = CutBackAtCorner(*outline);
        }
        if (!outline.has_value()) {
            MakeOpenLand(OpenLandKind::Green, piece);
            return;
        }
        PlacedBuilding& placed =
            mBuildings.emplace_back(PlacedBuilding{.mOutline = *outline,
                                                   .mOwnLand = {*outline},
                                                   .mOffPiece = !onPiece,
                                                   .mFramedLand = piece.mFramedLand,
                                                   .mPartWord = partWord,
                                                   .mPart = part,
                                                   .mPlacedBy = source,
                                                   .mPlace = PlaceOf(piece)});
        if (onPiece) {
            return;
        }
        // The land of the piece that the building leaves stays green, and other open land gives
        // way to the building. When Clipper2 fails, which on the grid is our bug, that land is
        // left out.
        const std::optional<Rings> land = LandOf(piece);
        const std::optional<Rings> left =
            land.has_value() ? Boolean(BooleanOperation::Difference, *land, One(*outline))
                             : std::nullopt;
        const std::optional<Rings> own =
            land.has_value() ? Boolean(BooleanOperation::Intersection, *land, One(*outline))
                             : std::nullopt;
        placed.mOwnLand = own.value_or(Rings{});
        if (left.has_value() && !IsRounding(*left)) {
            AddOpenLand(OpenLandKind::Green, *left);
        }
    }

    // The one ring of `area` once tidied, and with the loops cut off that rounding explains, or
    // none when it isn't one simple ring of kLeastCorners to kMostCorners corners.
    static std::optional<Ring> OneOutline(Rings area) {
        TidyArea(area);
        if (area.size() == 1) {
            CutRoundingLoops(area.front());
            TidyArea(area);
        }
        if (area.size() != 1 || area.front().size() < kLeastCorners ||
            area.front().size() > kMostCorners || FindDefect(area.front()).has_value()) {
            return std::nullopt;
        }
        return area.front();
    }

    // Whether the ring `outline` lies on framed land `framedLand`, up to rounding. False when
    // Clipper2 fails.
    [[nodiscard]] bool OnLand(const Ring& outline, std::size_t framedLand) const {
        const std::optional<Rings> outside =
            Boolean(BooleanOperation::Difference, One(outline), mFramedLands[framedLand].mLand);
        return outside.has_value() && IsRounding(*outside);
    }

    // How far the rectangle of `piece` reaches beyond its framed land over its left, right, front
    // and back side, in metres, when what lies outside is no more than rounding. Each edge of the
    // land, as far as it lies within the rectangle, counts for the side it runs along, the nearest
    // to both ends of that part. Measured on the land itself: Clipper2 can lose a sliver a few grid
    // units wide from the difference of the two.
    [[nodiscard]] std::array<double, 4> BeyondLandM(const Piece& piece) const {
        const FramedLand& framedLand = mFramedLands[piece.mFramedLand];
        const LotFrame& frame = framedLand.mFrame;
        const auto insideM = [&](const GridPoint& point) {
            const double acrossM = frame.AcrossOf(point);
            const double backM = frame.BackOf(point);
            return std::array{acrossM - piece.mLeftM, piece.mRightM - acrossM,
                              backM - piece.mFrontM, piece.mBackM - backM};
        };
        std::array<double, 4> beyondM = {};
        for (const Ring& ring : framedLand.mLand) {
            for (std::size_t i = 0; i < ring.size(); ++i) {
                const std::array<double, 4> fromM = insideM(ring[i]);
                const std::array<double, 4> toM = insideM(ring[(i + 1) % ring.size()]);
                // Where the edge enters and leaves the rectangle, as shares of its length.
                double enters = 0.0;
                double leaves = 1.0;
                for (std::size_t side = 0; side < fromM.size(); ++side) {
                    const double startM = fromM.at(side);
                    const double endM = toM.at(side);
                    if (startM < 0.0 && endM < 0.0) {
                        leaves = 0.0;
                    } else if (startM < 0.0) {
                        enters = std::max(enters, startM / (startM - endM));
                    } else if (endM < 0.0) {
                        leaves = std::min(leaves, startM / (startM - endM));
                    }
                }
                if (enters >= leaves) {
                    continue;
                }
                std::array<double, 4> partM = {};
                std::ranges::transform(fromM, toM, partM.begin(), [&](double startM, double endM) {
                    return std::max(startM + ((endM - startM) * enters),
                                    startM + ((endM - startM) * leaves));
                });
                const auto nearest =
                    static_cast<std::size_t>(std::ranges::min_element(partM) - partM.begin());
                beyondM.at(nearest) = std::max(beyondM.at(nearest), partM.at(nearest));
            }
        }
        return beyondM;
    }

    // The rectangle of `piece` as a building that lies on its framed land, up to rounding, or none
    // when it doesn't. A side that reaches more than kMostBeyondLotGu beyond that land is pulled
    // back: two neighbours that each reach over the side they share by all that rounding explains
    // would overlap by twice as much.
    [[nodiscard]] std::optional<Ring> RectangleOnLand(const Piece& piece) const {
        if (!OnLand(RectangleOf(piece, false), piece.mFramedLand)) {
            return std::nullopt;
        }
        const std::array<double, 4> beyondM = BeyondLandM(piece);
        const auto pullM = [](double sideM) {
            return std::max(0.0, sideM - (kMostBeyondLotGu * GuToMetres(1)));
        };
        Piece pulled = piece;
        pulled.mLeftM += pullM(beyondM[0]);
        pulled.mRightM -= pullM(beyondM[1]);
        pulled.mFrontM += pullM(beyondM[2]);
        pulled.mBackM -= pullM(beyondM[3]);
        return RectangleOf(pulled, false);
    }

    // The outline of a building on `piece` where the piece puts it, or none when it fails the
    // basic checks: a piece that reaches across its framed land, or lies in a ring piece of
    // `around`, takes the shape of its land, and any other has to be a rectangle that lies on its
    // framed land.
    [[nodiscard]] std::optional<Ring> OutlineOf(const Piece& piece) const {
        if (piece.ReachesAcross() || mFramedLands[piece.mFramedLand].mRingPiece) {
            const std::optional<Rings> land = LandOf(piece);
            const std::optional<std::vector<Rings>> areas =
                land.has_value() ? BooleanAreas(BooleanOperation::Union, *land, {}) : std::nullopt;
            if (!areas.has_value() || areas->size() != 1) {
                return std::nullopt;
            }
            return OneOutline(areas->front());
        }
        const std::optional<Ring> rectangle = RectangleOnLand(piece);
        return rectangle.has_value() ? OneOutline(Rings{*rectangle}) : std::nullopt;
    }

    // The building of `piece` as a rectangle that lies on the Lot and overlaps no other building,
    // tried smaller and further back than its piece puts it, in the order of kTriedSizes and, at
    // each size, of kTriedShiftsM. It keeps the middle of its front. None when nothing fits.
    [[nodiscard]] std::optional<Ring> TriedRectangle(const Piece& piece) const {
        const double middleM = (piece.mLeftM + piece.mRightM) / 2.0;
        for (std::size_t sizeIndex = 0; sizeIndex < kTriedSizes.size(); ++sizeIndex) {
            const double size = kTriedSizes.at(sizeIndex);
            const double widthM = (piece.mRightM - piece.mLeftM) * size;
            const double depthM = (piece.mBackM - piece.mFrontM) * size;
            if (!Fits(kLeastBuildingSideM, widthM) || !Fits(kLeastBuildingSideM, depthM)) {
                return std::nullopt;
            }
            for (std::size_t shiftIndex = 0; shiftIndex < kTriedShiftsM.size(); ++shiftIndex) {
                const double shiftM = kTriedShiftsM.at(shiftIndex);
                // Where its piece puts it was tried first.
                if (sizeIndex == 0 && shiftIndex == 0) {
                    continue;
                }
                const Piece tried{.mLeftM = middleM - (widthM / 2.0),
                                  .mRightM = middleM + (widthM / 2.0),
                                  .mFrontM = piece.mFrontM + shiftM,
                                  .mBackM = piece.mFrontM + shiftM + depthM,
                                  .mFramedLand = piece.mFramedLand};
                const std::optional<Ring> rectangle = RectangleOnLand(tried);
                if (rectangle.has_value() && !Overlaps(*rectangle)) {
                    return OneOutline(Rings{*rectangle});
                }
            }
        }
        return std::nullopt;
    }

    // `outline` cut back to at most kOldTownCentreCornerM along each of the two streets at which
    // the corner Lot turns, keeping its end nearer the corner. None when what is left fails the
    // basic checks or overlaps another building.
    [[nodiscard]] std::optional<Ring> CutBackAtCorner(const Ring& outline) const {
        CITY_GRAMMAR_ASSERT(mCorner.has_value() && mCorner->mLimited.has_value(),
                            "the Lot is a corner Lot with a limit");
        Ring cut = outline;
        const double marginM = mFramedLands.front().mMarginM;
        for (const CornerStreet& street : *mCorner->mLimited) {
            const LotFrame& frame = street.mFrame;
            const auto [lowest, highest] = std::ranges::minmax(
                cut, {}, [&frame](const GridPoint& point) { return frame.AcrossOf(point); });
            const double lowestM = frame.AcrossOf(lowest);
            const double highestM = frame.AcrossOf(highest);
            if (Fits(highestM - lowestM, kOldTownCentreCornerM)) {
                continue;
            }
            const double fromM =
                street.mCornerAtStart ? frame.mLeftM - marginM : highestM - kOldTownCentreCornerM;
            const double toM =
                street.mCornerAtStart ? lowestM + kOldTownCentreCornerM : frame.mRightM + marginM;
            const double frontM = frame.mFrontM - marginM;
            const double backM = frame.mBackM + marginM;
            const Ring keep = RectangleIn(frame, fromM, toM, frontM, backM);
            const std::optional<std::vector<Rings>> kept =
                BooleanAreas(BooleanOperation::Intersection, One(cut), One(keep));
            if (!kept.has_value() || kept->size() != 1) {
                return std::nullopt;
            }
            std::optional<Ring> one = OneOutline(kept->front());
            if (!one.has_value()) {
                return std::nullopt;
            }
            cut = std::move(*one);
        }
        // At least kLeastBuildingSideM either way, as the Lot's frame measures.
        const LotFrame& lotFrame = mFramedLands.front().mFrame;
        const auto [left, right] = std::ranges::minmax(
            cut, {}, [&lotFrame](const GridPoint& point) { return lotFrame.AcrossOf(point); });
        const auto [front, back] = std::ranges::minmax(
            cut, {}, [&lotFrame](const GridPoint& point) { return lotFrame.BackOf(point); });
        if (!Fits(kLeastBuildingSideM, lotFrame.AcrossOf(right) - lotFrame.AcrossOf(left)) ||
            !Fits(kLeastBuildingSideM, lotFrame.BackOf(back) - lotFrame.BackOf(front)) ||
            Overlaps(cut)) {
            return std::nullopt;
        }
        return cut;
    }

    // Whether `outline` overlaps a building already placed by more than rounding explains, as
    // CheckLayout tells.
    [[nodiscard]] bool Overlaps(const Ring& outline) const {
        for (const PlacedBuilding& other : mBuildings) {
            const std::optional<Rings> common =
                Boolean(BooleanOperation::Intersection, One(outline), One(other.mOutline));
            if (!common.has_value() || !IsRounding(*common)) {
                return true;
            }
        }
        return false;
    }

    // The first number that the cases `cases` of the church give at `piece` that is finite and
    // that `usable` accepts; none when there is none. `key` keys their rolls.
    template <class Usable>
    std::optional<double> ChurchNumber(const Cases<Calculation>& cases, std::string_view key,
                                       const Piece& piece, Usable usable) {
        const FactValues& facts = FactsOf(piece);
        const Place place = PlaceOf(piece);
        std::optional<std::size_t> at = mEvaluator.FirstCase(cases, key, facts, place);
        while (at.has_value()) {
            const std::optional<double> number =
                mEvaluator.Calculate(cases[*at].mDo.mValue, facts, place);
            if (number.has_value() && std::isfinite(*number) && usable(*number)) {
                return number;
            }
            at = mEvaluator.FirstCase(cases, key, facts, place, *at + 1);
        }
        return std::nullopt;
    }

    // The `church` line of the District Kind's `amenities`, or null when it has none.
    [[nodiscard]] const AmenityDefinition* ChurchLine() const noexcept {
        const auto found =
            std::ranges::find(mKind.mAmenities, AmenityKind::Church, &AmenityDefinition::mKind);
        return found != mKind.mAmenities.end() ? &*found : nullptr;
    }

    // The size of a church on `piece`, from its line of `amenities`.
    ChurchSize SizeOfChurch(const Piece& piece) {
        const AmenityDefinition* line = ChurchLine();
        if (line == nullptr) {
            return {};
        }
        const auto aboveZero = [](double number) {
            return number > 0.0;
        };
        const std::optional<double> widthM =
            ChurchNumber(line->mWidthM, "church.width", piece, aboveZero);
        const std::optional<double> lengthM =
            ChurchNumber(line->mLengthM, "church.length", piece, aboveZero);
        if (widthM.has_value() || lengthM.has_value()) {
            return ChurchSize{.mWidthM = widthM.value_or(lengthM.value_or(0.0) / 2.0),
                              .mLengthM = lengthM.value_or(2.0 * widthM.value_or(0.0))};
        }
        const std::optional<double> areaSquareM =
            ChurchNumber(line->mAreaSquareM, "church.area", piece, aboveZero);
        if (areaSquareM.has_value()) {
            const double widthByAreaM = std::sqrt(*areaSquareM / 2.0);
            return ChurchSize{.mWidthM = widthByAreaM, .mLengthM = 2.0 * widthByAreaM};
        }
        return {};
    }

    // The outlines of a church of `size`, centred at `centreAcrossM` and `centreBackM` of
    // `frame`, whose `across` is its long axis: the nave, the tower, then any arms. None when one
    // of them fails the basic checks.
    [[nodiscard]] static std::optional<std::vector<Ring>> ChurchOutlines(const LotFrame& frame,
                                                                         double centreAcrossM,
                                                                         double centreBackM,
                                                                         const ChurchSize& size) {
        const double halfLengthM = size.mLengthM / 2.0;
        const double widthM = size.mWidthM;
        const double naveHalfWidthM = kChurchNaveShare * widthM;
        const double naveFromM = -halfLengthM + kChurchTowerM;
        const double choirFromM = halfLengthM - kChurchChoirM;
        if (!Fits(kLeastBuildingSideM, choirFromM - naveFromM)) {
            return std::nullopt;
        }
        const auto at = [&](double alongM, double asideM) {
            return frame.ToGrid(centreAcrossM + alongM, centreBackM + asideM);
        };
        const auto box = [&](double fromM, double toM, double rightM, double leftM) {
            return Ring{at(fromM, rightM), at(toM, rightM), at(toM, leftM), at(fromM, leftM)};
        };
        // Counter-clockwise, as `across` and `back` turn as east and north do.
        const Ring nave = {at(naveFromM, -naveHalfWidthM),
                           at(choirFromM, -naveHalfWidthM),
                           at(choirFromM, -kChurchChoirShare * widthM),
                           at(halfLengthM, -kChurchChoirEndShare * widthM),
                           at(halfLengthM, kChurchChoirEndShare * widthM),
                           at(choirFromM, kChurchChoirShare * widthM),
                           at(choirFromM, naveHalfWidthM),
                           at(naveFromM, naveHalfWidthM)};
        const double towerHalfM = kChurchTowerM / 2.0;
        std::vector<Ring> parts = {nave, box(-halfLengthM, naveFromM, -towerHalfM, towerHalfM)};
        if (size.mLengthM >= kChurchArmsFromM) {
            const double armsFromM = kChurchArmsAtShare * size.mLengthM;
            const double armsToM = armsFromM + (kChurchArmsAlongShare * widthM);
            parts.push_back(box(armsFromM, armsToM, -widthM / 2.0, -naveHalfWidthM));
            parts.push_back(box(armsFromM, armsToM, naveHalfWidthM, widthM / 2.0));
        }
        std::vector<Ring> outlines;
        for (Ring& part : parts) {
            std::optional<Ring> outline = OneOutline(Rings{std::move(part)});
            if (!outline.has_value()) {
                return std::nullopt;
            }
            outlines.push_back(std::move(*outline));
        }
        return outlines;
    }

    // A church on `piece`, the case of `source`: its nave, its tower and any arms. Its long axis
    // runs along the Lot's longest side, and it is centred on the centroid of the piece's land,
    // else tried smaller and further along the normal to the left of that side, in the order of
    // kTriedSizes and, at each size, of kTriedShiftsM, keeping the middle of its side to the right.
    // When nothing fits, all of that again with the axis turned a quarter to the left. When nothing
    // fits then either, the piece stays green.
    void MakeChurch(const Piece& piece, const RuleSource& source) {
        // When Clipper2 fails, which on the grid is our bug, the piece is left out.
        const std::optional<Rings> land = LandOf(piece);
        if (!land.has_value()) {
            return;
        }
        const std::optional<GridPoint> centre = Centroid(*land);
        const Ring& lotOutline = mLot.mArea.front();
        const std::size_t edge = LongestEdge(lotOutline);
        const GridPoint& from = lotOutline[edge];
        const GridPoint& to = lotOutline[(edge + 1) % lotOutline.size()];
        if (!centre.has_value() || from == to) {
            MakeOpenLand(OpenLandKind::Green, piece);
            return;
        }
        const ChurchSize size = SizeOfChurch(piece);
        // Along the longest side first, then at right angles to it, as across a churchyard whose
        // long sides follow a bending street in many short edges. The quarter turn is exact.
        const GridPoint turned{.mEast = from.mEast - (to.mNorth - from.mNorth),
                               .mNorth = from.mNorth + (to.mEast - from.mEast)};
        std::optional<std::vector<Ring>> outlines;
        for (const GridPoint& axisTo : {to, turned}) {
            const LotFrame frame = FrameOfLine(from, axisTo, lotOutline);
            const double centreAcrossM = frame.AcrossOf(*centre);
            const double sideBackM = frame.BackOf(*centre) - (size.mWidthM / 2.0);
            for (std::size_t sizeIndex = 0; sizeIndex < kTriedSizes.size() && !outlines;
                 ++sizeIndex) {
                const double share = kTriedSizes.at(sizeIndex);
                const ChurchSize tried{.mWidthM = size.mWidthM * share,
                                       .mLengthM = size.mLengthM * share};
                for (std::size_t shiftIndex = 0; shiftIndex < kTriedShiftsM.size() && !outlines;
                     ++shiftIndex) {
                    const double backM =
                        sideBackM + kTriedShiftsM.at(shiftIndex) + (tried.mWidthM / 2.0);
                    outlines = ChurchOutlines(frame, centreAcrossM, backM, tried);
                    if (outlines.has_value() &&
                        !std::ranges::all_of(*outlines, [&](const Ring& outline) {
                            return OnLand(outline, piece.mFramedLand) && !Overlaps(outline);
                        })) {
                        outlines.reset();
                    }
                }
            }
            if (outlines.has_value()) {
                break;
            }
        }
        if (!outlines.has_value()) {
            MakeOpenLand(OpenLandKind::Green, piece);
            return;
        }
        const AmenityDefinition* line = ChurchLine();
        const std::optional<double> towerHeightM =
            line != nullptr
                // So that the tower's walls have a height, as FootprintOf makes sure for others.
                ? ChurchNumber(line->mTowerHeightM, "church.tower_height", piece,
                               [](double heightM) { return MetresToGu(heightM) > 0; })
                : std::nullopt;
        const std::size_t nave = mBuildings.size();
        for (std::size_t i = 0; i < outlines->size(); ++i) {
            const Ring& outline = (*outlines)[i];
            // When Clipper2 fails, which on the grid is our bug, no land turns green with it.
            const std::optional<Rings> own =
                Boolean(BooleanOperation::Intersection, *land, One(outline));
            mBuildings.push_back(PlacedBuilding{
                .mOutline = outline,
                .mOwnLand = own.value_or(Rings{}),
                .mOffPiece = true,
                .mFramedLand = piece.mFramedLand,
                .mPartWord = "main_building",
                .mPart = i == 0 ? BuildingPart::MainBuilding : BuildingPart::SideWing,
                .mPlacedBy = source,
                .mPlace = PlaceOf(piece),
                .mChurchPart = i == 0
                                   ? std::nullopt
                                   : std::optional<ChurchPart>(ChurchPart{
                                         .mNave = nave,
                                         .mTower = i == 1,
                                         .mTowerHeightM = i == 1 ? towerHeightM : std::nullopt})});
        }
        // The land of the piece that the church leaves stays green. When Clipper2 fails, which on
        // the grid is our bug, that land is left out.
        const std::optional<Rings> left = Boolean(BooleanOperation::Difference, *land, *outlines);
        if (left.has_value() && !IsRounding(*left)) {
            AddOpenLand(OpenLandKind::Green, *left);
        }
    }

    // A wall line through the middle of `piece`, along its longer side, cut to the Lot, with a
    // gate in the middle when it is long enough. On a Lot that isn't a rectangle, the line across
    // its piece can reach beyond the Lot: of the parts left on it, the longest counts, the first of
    // them when two are as long. An end that the cut moves by no more than kRoundingGu stays where
    // it was, so a wall on a rectangle is the same as without the cut, and none reaches beyond its
    // Lot by more than rounding.
    void MakeWall(const Piece& piece) {
        const bool alongAcross = piece.mRightM - piece.mLeftM >= piece.mBackM - piece.mFrontM;
        const double startM = alongAcross ? piece.mLeftM : piece.mFrontM;
        const double endM = alongAcross ? piece.mRightM : piece.mBackM;
        const double middleM = alongAcross ? (piece.mFrontM + piece.mBackM) / 2.0
                                           : (piece.mLeftM + piece.mRightM) / 2.0;
        const LotFrame& frame = mFramedLands[piece.mFramedLand].mFrame;
        const auto at = [&](double alongM) {
            return alongAcross ? frame.ToGrid(alongM, middleM) : frame.ToGrid(middleM, alongM);
        };
        const auto alongOf = [&](const GridPoint& point) {
            return alongAcross ? frame.AcrossOf(point) : frame.BackOf(point);
        };
        const GridPoint start = at(startM);
        const GridPoint end = at(endM);
        if (start == end) {
            return;
        }
        const std::vector<Path> parts = PartsOnLand(start, end, mLot.mArea);
        const auto longest = std::ranges::max_element(parts, [](const Path& a, const Path& b) {
            return SquaredLength(a.front(), a.back()) < SquaredLength(b.front(), b.back());
        });
        if (longest == parts.end()) {
            return;
        }
        constexpr std::uint64_t kMovedGu = kRoundingGu;
        const auto moved = [](const GridPoint& from, const GridPoint& to) {
            return SquaredLength(from, to) > kMovedGu * kMovedGu;
        };
        const bool startMoved = moved(start, longest->front());
        const bool endMoved = moved(end, longest->back());
        const GridPoint first = startMoved ? longest->front() : start;
        const GridPoint last = endMoved ? longest->back() : end;
        const double firstM = startMoved ? alongOf(first) : startM;
        const double lastM = endMoved ? alongOf(last) : endM;
        const auto add = [&](const GridPoint& from, const GridPoint& to) {
            if (from != to) {
                mWallLines.push_back(Path{from, to});
            }
        };
        if (lastM - firstM > kLeastWallForGateM) {
            const double gateM = (firstM + lastM) / 2.0;
            add(first, at(gateM - (kGateM / 2.0)));
            add(at(gateM + (kGateM / 2.0)), last);
        } else {
            add(first, last);
        }
    }

    [[nodiscard]] Footprint FootprintOf(const PlacedBuilding& building) {
        const BuildingValues values = WorkOutBuildingValues(
            mEvaluator, mFile, mKindIndex, mFramedLands[building.mFramedLand].mFacts,
            building.mPartWord, building.mPlace);
        double baseM = values.mBaseHeightM;
        double groundFloorM = values.mGroundFloorHeightM;
        double storeyM = values.mStoreyHeightM;
        double eavesM = values.mEavesHeightM;
        if (MetresToGu(eavesM) == 0) {
            // So that its walls always have a height.
            baseM = 0.0;
            groundFloorM = kDefaultStoreyHeightM;
            storeyM = kDefaultStoreyHeightM;
            eavesM = kDefaultStoreyHeightM * static_cast<double>(values.mStoreys);
        }
        std::int64_t eavesGu = MetresToGu(eavesM);
        const std::optional<ChurchPart>& church = building.mChurchPart;
        if (church.has_value() && church->mTower) {
            // Twice the nave's eaves, exactly, as the Layout holds them.
            eavesGu = church->mTowerHeightM.has_value() ? MetresToGu(*church->mTowerHeightM)
                                                        : 2 * eavesGu;
        }
        const std::size_t edges = building.mOutline.size();
        const RuleSource storeysFrom =
            values.mStoreysFrom.has_value()
                ? RuleSource{.mDistrictKind = values.mStoreysFrom->mDistrictKind,
                             .mSection = values.mStoreysFrom->mSection,
                             .mName = values.mStoreysFrom->mName,
                             .mCase = values.mStoreysFrom->mCase}
                // A garage, a shed, or a District Kind without `storeys`: the rule that placed it
                // decided its one storey.
                : building.mPlacedBy;
        return Footprint{.mLot = mLotIndex,
                         .mOutline = building.mOutline,
                         .mSharedWalls = std::vector<bool>(edges, false),
                         .mStoreys = values.mStoreys,
                         .mEavesHeightGu = eavesGu,
                         .mRoofType = RoofTypeOf(values.mRoof),
                         .mPart = building.mPart,
                         .mMainBuilding = std::nullopt,
                         .mRoofPitch = values.mRoofPitch,
                         .mBaseHeightGu = MetresToGu(baseM),
                         .mGroundFloorHeightGu = MetresToGu(groundFloorM),
                         .mStoreyHeightGu = MetresToGu(storeyM),
                         .mFaces = std::vector<WallFace>(edges, WallFace::Courtyard),
                         .mNeighbourEavesGu =
                             std::vector<std::optional<std::int64_t>>(edges, std::nullopt),
                         .mBuildingKey = building.mPlace.mBuilding,
                         .mPlacedBy = building.mPlacedBy,
                         .mStoreysFrom = storeysFrom};
    }

    // Which buildings keep their place in a Block that stays whole, in the order of mBuildings. In
    // the order they were placed, a building nearer than kLeastGapM to an earlier kept one that it
    // doesn't touch is left out, unless a third kept building touches both, as at the corner of a
    // row; that runs again until it leaves out no more, since the third may be left out itself
    // later in the order. Two buildings touch when the gap between them is at most kRoundingGu, or
    // along a slanted wall less than 1 grid unit more. Then a building in the middle, in a framed
    // land of the `rest` of an `around`, is left out when it is nearer than kMiddleGapM to any
    // other kept building, of those in the middle the earlier ones. A church counts as one
    // building, whose nave stands for all its parts: they are always kept here and go with it
    // (Finish). A Bay belongs to the building it touches, so it is always kept here, and no
    // building is left out because of it. Every distance is compared exactly (RingsNearer).
    [[nodiscard]] std::vector<bool> KeptBySpacing() const {
        const std::int64_t leastGapGu = MetresToGu(kLeastGapM);
        const std::int64_t middleGapGu = MetresToGu(kMiddleGapM);
        std::vector<bool> kept(mBuildings.size(), true);
        const auto inMiddle = [this](std::size_t building) {
            return mFramedLands[mBuildings[building].mFramedLand].mMiddle;
        };
        // The buildings that each stands for: a nave for its church, and any other for itself. None
        // for the other parts of a church and for a Bay, which so come near nothing.
        std::vector<std::vector<std::size_t>> parts(mBuildings.size());
        for (std::size_t i = 0; i < mBuildings.size(); ++i) {
            if (mBuildings[i].mPart != BuildingPart::Bay) {
                const std::optional<ChurchPart>& church = mBuildings[i].mChurchPart;
                parts[church.has_value() ? church->mNave : i].push_back(i);
            }
        }
        const auto nearer = [this, &parts](std::size_t a, std::size_t b, std::int64_t distanceGu) {
            return std::ranges::any_of(parts[a], [&](std::size_t partOfA) {
                return std::ranges::any_of(parts[b], [&](std::size_t partOfB) {
                    return RingsNearer(mBuildings[partOfA].mOutline, mBuildings[partOfB].mOutline,
                                       distanceGu);
                });
            });
        };
        // At most kRoundingGu apart, as for a Bay (ShareWall).
        const auto touch = [&nearer](std::size_t a, std::size_t b) {
            return nearer(a, b, kRoundingGu + 1);
        };
        // The building at a corner that excuses two others may be left out itself, later in the
        // order, so the pass runs again until it leaves out no more (#394).
        bool leftOut = true;
        while (leftOut) {
            leftOut = false;
            for (std::size_t i = 0; i < mBuildings.size(); ++i) {
                for (std::size_t earlier = 0; earlier < i && !inMiddle(i) && kept[i]; ++earlier) {
                    if (!kept[earlier] || inMiddle(earlier) || touch(i, earlier) ||
                        !nearer(i, earlier, leastGapGu)) {
                        continue;
                    }
                    // Two buildings of one row, on either side of the building at a corner, are
                    // near each other, but no gap lies between them.
                    bool oneRow = false;
                    for (std::size_t third = 0; third < mBuildings.size() && !oneRow; ++third) {
                        oneRow = third != i && third != earlier && kept[third] && touch(third, i) &&
                                 touch(third, earlier);
                    }
                    kept[i] = oneRow;
                    leftOut = leftOut || !oneRow;
                }
            }
        }
        for (std::size_t i = 0; i < mBuildings.size(); ++i) {
            for (std::size_t other = 0; other < mBuildings.size() && inMiddle(i) && kept[i];
                 ++other) {
                const bool before = !inMiddle(other) || other < i;
                if (other != i && kept[other] && before && nearer(i, other, middleGapGu)) {
                    kept[i] = false;
                }
            }
        }
        return kept;
    }

    // For each Bay of the buildings that are `kept`, the index of the first other kept building
    // that isn't a Bay and that it touches (ShareWall). None for a Bay that touches none, and for
    // every other building.
    [[nodiscard]] std::vector<std::optional<std::size_t>>
    BuildingsUnderBays(const std::vector<bool>& kept) const {
        std::vector<std::optional<std::size_t>> under(mBuildings.size());
        for (std::size_t bay = 0; bay < mBuildings.size(); ++bay) {
            if (!kept[bay] || mBuildings[bay].mPart != BuildingPart::Bay) {
                continue;
            }
            for (std::size_t other = 0; other < mBuildings.size() && !under[bay].has_value();
                 ++other) {
                if (kept[other] && mBuildings[other].mPart != BuildingPart::Bay &&
                    ShareWall(mBuildings[bay].mOutline, mBuildings[other].mOutline)) {
                    under[bay] = other;
                }
            }
        }
        return under;
    }

    // The Footprint of the Bay `bay`, which stands on `under`, the Footprint at `underIndex`: with
    // its storeys, heights and roof, belonging to its Main Building.
    [[nodiscard]] static Footprint BayFootprint(const PlacedBuilding& bay, const Footprint& under,
                                                std::uint32_t underIndex) {
        const std::size_t edges = bay.mOutline.size();
        Footprint footprint = under;
        footprint.mOutline = bay.mOutline;
        footprint.mSharedWalls = std::vector<bool>(edges, false);
        footprint.mPart = BuildingPart::Bay;
        if (under.mPart == BuildingPart::MainBuilding) {
            footprint.mMainBuilding = underIndex;
        }
        footprint.mFaces = std::vector<WallFace>(edges, WallFace::Courtyard);
        footprint.mNeighbourEavesGu = std::vector<std::optional<std::int64_t>>(edges, std::nullopt);
        footprint.mBuildingKey = bay.mPlace.mBuilding;
        footprint.mPlacedBy = bay.mPlacedBy;
        return footprint;
    }

    // On a Lot with an Amenity where no building that is `kept` is a Main Building, makes each
    // kept side wing and rear building one, as the building of an Amenity is (GLOSSARY.md).
    void MakeMainBuildingsWhereNoneIsKept(const std::vector<bool>& kept) {
        for (std::size_t i = 0; i < mBuildings.size(); ++i) {
            if (kept[i] && mBuildings[i].mPart == BuildingPart::MainBuilding) {
                return;
            }
        }
        for (std::size_t i = 0; i < mBuildings.size(); ++i) {
            PlacedBuilding& building = mBuildings[i];
            if (kept[i] && IsSideWingOrRearBuilding(building.mPart)) {
                building.mPartWord = "main_building";
                building.mPart = BuildingPart::MainBuilding;
            }
        }
    }

    // Gives each building that isn't a Main Building, a Bay or one that already has its Main
    // Building, the Main Building it belongs to.
    static void AssignMainBuildings(std::vector<Footprint>& footprints) {
        std::vector<Rings> grown;
        std::vector<std::optional<GridPoint>> centroids;
        for (const Footprint& footprint : footprints) {
            grown.push_back(GrownByRounding(footprint.mOutline));
            centroids.push_back(Centroid(One(footprint.mOutline)));
        }
        // Whether the middle of an edge of `a` lies in `b` grown by kRoundingGu.
        const auto middleIn = [&](std::size_t a, std::size_t b) {
            return EdgeMiddleOn(footprints[a].mOutline, grown[b]);
        };
        for (std::size_t i = 0; i < footprints.size(); ++i) {
            if (footprints[i].mPart == BuildingPart::MainBuilding ||
                footprints[i].mPart == BuildingPart::Bay ||
                footprints[i].mMainBuilding.has_value()) {
                continue;
            }
            std::optional<std::size_t> touched;
            std::optional<std::size_t> nearest;
            double nearestM = std::numeric_limits<double>::infinity();
            for (std::size_t main = 0; main < footprints.size(); ++main) {
                if (footprints[main].mPart != BuildingPart::MainBuilding) {
                    continue;
                }
                if (!touched.has_value() && (middleIn(i, main) || middleIn(main, i))) {
                    touched = main;
                }
                const std::optional<GridPoint> own = centroids[i];
                const std::optional<GridPoint> other = centroids[main];
                if (own.has_value() && other.has_value()) {
                    const double distanceM = DistanceM(*own, *other);
                    if (distanceM < nearestM) {
                        nearest = main;
                        nearestM = distanceM;
                    }
                }
            }
            const std::optional<std::size_t> owner = touched.has_value() ? touched : nearest;
            if (owner.has_value()) {
                footprints[i].mMainBuilding = static_cast<std::uint32_t>(*owner);
            }
        }
    }

    std::uint32_t mLotIndex;
    const Lot& mLot;
    const RuleFile& mFile;
    std::size_t mKindIndex;
    const DistrictKind& mKind;
    Place mPlace;
    Evaluator mEvaluator;
    // Whether the side shared with the partner is the right one; none without a partner.
    std::optional<bool> mPairedSideIsRight = std::nullopt;
    // Set on a corner Lot.
    std::optional<CornerLot> mCorner;
    // Where the rules of the Lot cut it along `across` (RulesAcrossM).
    AcrossSpan mFrontAcross;
    // Whether the Lot is a whole Block, where buildings keep their distances (KeptBySpacing).
    bool mWholeBlock = false;
    // The Block's area and what its sides face, for `street.park` in `around` (SetBlockSides).
    const Rings* mBlockArea = nullptr;
    const SidesOfBlock* mBlockSides = nullptr;
    // The framed lands the pieces lie in, the whole Lot first. A deque, so that a reference to one
    // stays valid while more are added.
    std::deque<FramedLand> mFramedLands = {};
    std::size_t mParts = 0;
    std::optional<Error> mError = std::nullopt;
    std::vector<PlacedBuilding> mBuildings = {};
    // The rings of the open land of each kind, in the order of OpenLandKind.
    std::array<std::vector<Ring>, kOpenLandKinds.size()> mOpenLand = {};
    std::vector<Path> mWallLines = {};
};

// Whether District Kind `kind` of `file` is that of an old town centre: it has a `market_square`
// among its Amenities, also one it takes over through `based_on`. Never its name or Era.
bool IsOldTownCentre(const RuleFile& file, std::size_t kind) noexcept {
    const std::vector<AmenityDefinition>& amenities = file.mDistrictKinds[kind].mAmenities;
    return std::ranges::find(amenities, AmenityKind::MarketSquare, &AmenityDefinition::mKind) !=
           amenities.end();
}

// What a corner Lot with the outer ring `outline` adds to its frame: the edges `streets` of the
// street front that turns (StreetFront), of which `corner` are the two at which it turns, as
// CornerEdges gives them. `limited` when it lies in an old town centre.
CornerLot CornerOf(const Ring& outline, std::span<const std::size_t> streets,
                   const std::pair<std::size_t, std::size_t>& corner, bool limited) {
    CornerLot added;
    for (const std::size_t edge : streets) {
        added.mStreetFrames.push_back(FrameOfEdge(outline, edge));
    }
    if (limited) {
        added.mLimited = std::array{
            CornerStreet{.mFrame = FrameOfEdge(outline, corner.first), .mCornerAtStart = false},
            CornerStreet{.mFrame = FrameOfEdge(outline, corner.second), .mCornerAtStart = true}};
    }
    return added;
}

// The fact `lot.cut_for` of a Lot whose Draw is `draw`. CutForWords keeps the words in this order.
static_assert(static_cast<std::size_t>(DrawKind::SingleHouse) == 0 &&
              static_cast<std::size_t>(DrawKind::SemiDetached) == 1 &&
              static_cast<std::size_t>(DrawKind::SmallApartmentBuilding) == 2);
std::string_view CutForWord(const std::optional<LotDraw>& draw) noexcept {
    return CutForWords()[draw.has_value() ? 1 + static_cast<std::size_t>(draw->mCutFor) : 0];
}

// The whole Lot as green land, for a Lot that no rule can cut.
LotPlacement AllGreen(const Lot& lot, std::uint32_t lotIndex) {
    LotPlacement placement;
    if (!lot.mArea.empty()) {
        placement.mOpenLand.push_back(OpenLand{.mKind = OpenLandKind::Green,
                                               .mBlock = lot.mBlock,
                                               .mLot = lotIndex,
                                               .mArea = lot.mArea});
    }
    return placement;
}

} // namespace

Result<LotPlacement> PlaceLot(const Layout& layout, std::uint32_t lot, const RuleFile& file,
                              const PlacementSettings& settings) noexcept {
    // When Clipper2 fails, which on the grid is our bug, no edge is found at a street.
    const Rings reach = StreetReach(layout).value_or(Rings{});
    return PlaceLot(layout, lot, file, settings, reach);
}

Result<LotPlacement> PlaceLot(const Layout& layout, std::uint32_t lot, const RuleFile& file,
                              const PlacementSettings& settings,
                              std::span<const Ring> streetReach) noexcept {
    CITY_GRAMMAR_ASSERT(lot < layout.mLots.size(), "the Lot exists");
    const Lot& theLot = layout.mLots[lot];
    CITY_GRAMMAR_ASSERT(theLot.mBlock < layout.mBlocks.size(), "the Lot's Block exists");
    const Block& block = layout.mBlocks[theLot.mBlock];
    CITY_GRAMMAR_ASSERT(block.mDistrict < layout.mDistricts.size(), "the Block's District exists");
    const District& district = layout.mDistricts[block.mDistrict];
    const DistrictKind* kind = DistrictKindNamed(file, district.mDistrictKind);
    CITY_GRAMMAR_ASSERT(kind != nullptr, "the Rule File has the District Kind");
    if (kind == nullptr || theLot.mArea.empty()) {
        return AllGreen(theLot, lot);
    }
    // A rain basin and a playground have their land already (Placement/LotAmenities.hpp).
    if (theLot.mAmenity == AmenityKind::RainBasin || theLot.mAmenity == AmenityKind::Playground) {
        return LotPlacement{};
    }
    const auto lotRule =
        std::ranges::find(kind->mPlacementRules, std::string_view("Lot"), &RuleDefinition::mName);
    const Ring& outline = theLot.mArea.front();
    const LotFront front = FrontOfLot(theLot, block, streetReach);
    const std::optional<LotFrame>& frame = front.mFrame;
    if (lotRule == kind->mPlacementRules.end() || !frame.has_value()) {
        return AllGreen(theLot, lot);
    }

    // A Lot cut by draws is built on along its street front, which at the slanted end of a Block
    // can be much narrower than its frame (#299).
    const AcrossSpan frontAcross = RulesAcrossM(theLot, front);
    const Place place = PlaceOfLot(layout, lot, settings.mPhase);
    FactValues facts = LotsFactsOfLot(layout, lot, frame, settings.mPhaseFacts, settings.mCentre);
    facts.Set("lot.width", frontAcross.WidthM());
    facts.Set("lot.depth", frame->mDepthM);
    facts.Set("lot.area", TwiceAreaToSquareMetres(TwiceSignedArea(theLot.mArea)));
    // Outside a ring of `around`.
    facts.Set("side.number", 0.0);
    facts.Set("lot.corner", front.mCorner.has_value());
    facts.Set("lot.amenity",
              theLot.mAmenity.has_value()
                  ? std::string(AmenityNames()[static_cast<std::size_t>(*theLot.mAmenity)])
                  : std::string("none"));
    facts.Set("lot.cut_for", std::string(CutForWord(theLot.mDraw)));
    const SidesOfBlock* sides = theLot.mBlock < settings.mBlockSides.size()
                                    ? &settings.mBlockSides[theLot.mBlock]
                                    : nullptr;
    facts.Set("block.park", sides != nullptr && sides->mAtPark);
    facts.Set("street.park",
              sides != nullptr && EdgeFacesPark(block.mArea, *sides, outline[frame->mFrontEdge],
                                                outline[(frame->mFrontEdge + 1) % outline.size()]));

    const auto kindIndex = DistrictKindIndex(file, *kind);
    std::optional<CornerLot> cornerLot;
    if (front.mCorner.has_value() && !front.mWholeBlock) {
        cornerLot =
            CornerOf(outline, front.mFront, *front.mCorner, IsOldTownCentre(file, kindIndex));
    }
    Placer placer(layout, lot, file, kindIndex, settings, *frame, std::move(facts), place,
                  std::move(cornerLot), front.mWholeBlock, frontAcross);
    placer.SetBlockSides(block.mArea, sides);
    if (std::optional<Error> mistake =
            placer.Run(static_cast<std::size_t>(lotRule - kind->mPlacementRules.begin()))) {
        return Unexpected(std::move(*mistake));
    }
    LotPlacement placement = placer.Finish();
    // The shared courtyard of the Contemporary Era, laid out once the buildings stand.
    if (front.mWholeBlock && !theLot.mAmenity.has_value() && !placement.mFootprints.empty() &&
        CutsWholeBlocks(*kind)) {
        AddSharedCourtyard(placement, SharedCourtyardSite{.mLot = lot,
                                                          .mBlock = theLot.mBlock,
                                                          .mArea = theLot.mArea,
                                                          .mStreetEdges = front.mStreets,
                                                          .mSeed = settings.mSeed});
    }
    return placement;
}

void AddLotPlacement(Layout& layout, LotPlacement placement) noexcept {
    const auto offset = static_cast<std::uint32_t>(layout.mFootprints.size());
    for (Footprint& footprint : placement.mFootprints) {
        if (footprint.mMainBuilding.has_value()) {
            *footprint.mMainBuilding += offset;
        }
        layout.mFootprints.push_back(std::move(footprint));
    }
    for (OpenLand& land : placement.mOpenLand) {
        layout.mOpenLand.push_back(std::move(land));
    }
    for (WallLine& wall : placement.mWalls) {
        layout.mWalls.push_back(std::move(wall));
    }
    std::ranges::move(placement.mTrees, std::back_inserter(layout.mTrees));
    std::ranges::move(placement.mFootpaths, std::back_inserter(layout.mFootpaths));
}

} // namespace CityGrammar::Detail
