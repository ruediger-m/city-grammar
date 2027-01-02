#include "Objects/BuildingObjects.hpp"

#include "Basics/Assert.hpp"
#include "Basics/Logging.hpp"
#include "Basics/NotEnoughMemory.hpp"
#include "Basics/RunTasks.hpp"
#include "Basics/Stop.hpp"
#include "Buildings/BuildingMesh.hpp"
#include "Buildings/Gables.hpp"
#include "Buildings/Triangulate.hpp"
#include "Facades/Church.hpp"
#include "Facades/Facade.hpp"
#include "Facades/Station.hpp"
#include "Facades/WholeBuilding.hpp"
#include "Geometry/Bounds.hpp"
#include "Geometry/Grid.hpp"
#include "Geometry/Polygon.hpp"
#include "Geometry/Predicates.hpp"
#include "Layout/FootprintKinds.hpp"
#include "Layout/Layout.hpp"
#include "Layout/LotFrame.hpp"
#include "Layout/LotsFacts.hpp"
#include "Layout/StreetLand.hpp"
#include "Placement/LotPlace.hpp"
#include "Roofs/RoofProfiles.hpp"
#include "Rules/BuildingLook.hpp"
#include "Rules/Evaluation.hpp"
#include "Rules/Facts.hpp"
#include "Rules/Notation.hpp"
#include "Rules/RuleFile.hpp"

#include <CityGrammar/Executor.hpp>
#include <CityGrammar/Log.hpp>
#include <CityGrammar/Result.hpp>

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <format>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

namespace CityGrammar::Detail {

namespace {

// How much higher than the bottom of a Bay's walls, in metres, a triangle may reach and still lie
// wholly below them: meshes match to about a millimetre (ADR 0001).
constexpr double kBelowBayM = 0.001;

// The facts of the Phase of District `district`, as Placement has them.
PhaseFacts PhaseFactsOf(const Layout& layout, std::uint32_t district, Region region) {
    const std::uint32_t phase = layout.mDistricts[district].mPhase;
    CITY_GRAMMAR_ASSERT(phase < layout.mPhases.size(), "the District's Phase exists");
    double settlement = 0.0;
    for (std::uint32_t i = 0; i <= phase && i < layout.mPhases.size(); ++i) {
        settlement += static_cast<double>(layout.mPhases[i].mMainBuildingsAsked);
    }
    const Phase& own = layout.mPhases[phase];
    return PhaseFacts{.mRank = own.mRank,
                      .mRegion = std::string(RegionWord(region)),
                      .mMainBuildings = static_cast<double>(own.mMainBuildingsAsked),
                      .mSettlementMainBuildings = settlement};
}

// The facts of Section::Lots that Placement had on Lot `lot`, measured from its front (FrontOfLot).
// A Lot without one, which Placement leaves green, measures from its centroid.
FactValues LotFactsOf(const Layout& layout, std::uint32_t lot, Region region,
                      std::span<const Ring> reach) {
    const Lot& theLot = layout.mLots[lot];
    const Block& block = layout.mBlocks[theLot.mBlock];
    const std::optional<LotFrame> frame =
        theLot.mArea.empty() ? std::nullopt : FrontOfLot(theLot, block, reach).mFrame;
    return LotsFactsOfLot(layout, lot, frame, PhaseFactsOf(layout, block.mDistrict, region),
                          layout.mCentre);
}

// Where each edge of `footprint` stands.
std::vector<EdgeSide> SidesOf(const Footprint& footprint) {
    std::vector<EdgeSide> sides;
    sides.reserve(footprint.mOutline.size());
    for (std::size_t i = 0; i < footprint.mOutline.size(); ++i) {
        if (footprint.mSharedWalls[i]) {
            sides.push_back(EdgeSide::SharedWall);
        } else if (footprint.mFaces[i] == WallFace::Street) {
            sides.push_back(EdgeSide::Street);
        } else {
            sides.push_back(EdgeSide::Other);
        }
    }
    return sides;
}

// Whether two walls of `footprint` that aren't shared face a street and turn by more than 45°.
bool IsAtCorner(const Footprint& footprint) {
    const Ring& outline = footprint.mOutline;
    std::vector<GridPoint> directions;
    for (std::size_t i = 0; i < outline.size(); ++i) {
        const GridPoint& from = outline[i];
        const GridPoint& to = outline[(i + 1) % outline.size()];
        if (!footprint.mSharedWalls[i] && footprint.mFaces[i] == WallFace::Street && from != to) {
            directions.push_back(
                {.mEast = to.mEast - from.mEast, .mNorth = to.mNorth - from.mNorth});
        }
    }
    for (std::size_t a = 0; a < directions.size(); ++a) {
        for (std::size_t b = a + 1; b < directions.size(); ++b) {
            if (TurnsSharply(directions[a], directions[b]) != SharpTurn::None) {
                return true;
            }
        }
    }
    return false;
}

// The ridge of `footprint`, as MakeBuildingMesh finds it.
Ridge RidgeOfFootprint(const Footprint& footprint) {
    const std::vector<EdgeSide> sides = SidesAlongLines(footprint.mOutline, SidesOf(footprint));
    return RidgeOf(footprint.mOutline, sides);
}

// The depth of `ridge`, rounded to the grid, in metres.
double DepthM(const Ridge& ridge) {
    const double depthGu = static_cast<double>(ridge.mDepthTimesScaleSquareGu) /
                           std::sqrt(static_cast<double>(ridge.mScaleSquaredSquareGu));
    return GuToMetres(static_cast<std::int64_t>(std::floor(depthGu + 0.5)));
}

// FactsOfBuilding, with `lotFacts`, LotFactsOf of the Footprint's Lot.
FactValues BuildingFacts(const Layout& layout, const Footprint& footprint,
                         const FactValues& lotFacts) {
    FactValues facts;
    for (std::size_t i = 0; i < Facts().size(); ++i) {
        if (Facts()[i].ExistsIn(Section::Buildings) && lotFacts.mValues[i].has_value()) {
            facts.mValues[i] = lotFacts.mValues[i];
        }
    }
    const Lot& lot = layout.mLots[footprint.mLot];
    facts.Set("building.storeys", static_cast<double>(footprint.mStoreys));
    facts.Set("building.eaves_height", GuToMetres(footprint.mEavesHeightGu));
    facts.Set("building.corner", IsAtCorner(footprint));
    facts.Set("building.roof", std::string(RoofName(RoofKindOf(footprint.mRoofType))));
    facts.Set("building.part", std::string(PartWord(footprint.mPart)));
    facts.Set("building.amenity",
              lot.mAmenity.has_value()
                  ? std::string(AmenityNames()[static_cast<std::size_t>(*lot.mAmenity)])
                  : std::string("none"));
    facts.Set("building.base_height", GuToMetres(footprint.mBaseHeightGu));
    facts.Set("building.ground_floor_height", GuToMetres(footprint.mGroundFloorHeightGu));
    facts.Set("building.storey_height", GuToMetres(footprint.mStoreyHeightGu));
    facts.Set("building.depth", DepthM(RidgeOfFootprint(footprint)));
    return facts;
}

// The middle of the rectangle around `outline`, on the grid.
GridPoint MiddleOf(const Ring& outline) noexcept {
    const Bounds bounds = BoundsOf(outline);
    return {.mEast = bounds.mWest + ((bounds.mEast - bounds.mWest) / 2),
            .mNorth = bounds.mSouth + ((bounds.mNorth - bounds.mSouth) / 2)};
}

std::int64_t SquaredLengthOf(const GridPoint& from, const GridPoint& to) noexcept {
    const std::int64_t east = to.mEast - from.mEast;
    const std::int64_t north = to.mNorth - from.mNorth;
    return (east * east) + (north * north);
}

// The way out of edge `edge` of the counter-clockwise ring `outline`: to the right of the edge.
GridVector OutOf(const Ring& outline, std::size_t edge) {
    const GridPoint& from = outline[edge];
    const GridPoint& to = outline[(edge + 1) % outline.size()];
    return {.mEast = to.mNorth - from.mNorth, .mNorth = from.mEast - to.mEast};
}

// The way the front of `main` faces, as BuildingObject::mFacing says.
GridVector FacingOf(const Footprint& main) {
    const Ring& outline = main.mOutline;
    const auto longest = [&](auto counts) {
        std::optional<std::size_t> best;
        std::int64_t bestLength = 0;
        for (std::size_t i = 0; i < outline.size(); ++i) {
            const std::int64_t length =
                SquaredLengthOf(outline[i], outline[(i + 1) % outline.size()]);
            if (counts(i) && length > 0 && (!best.has_value() || length > bestLength)) {
                best = i;
                bestLength = length;
            }
        }
        return best;
    };
    std::optional<std::size_t> edge = longest(
        [&](std::size_t i) { return !main.mSharedWalls[i] && main.mFaces[i] == WallFace::Street; });
    if (!edge.has_value()) {
        edge = longest([&](std::size_t i) { return !main.mSharedWalls[i]; });
    }
    if (!edge.has_value()) {
        edge = longest([](std::size_t) { return true; });
    }
    if (!edge.has_value()) {
        return {};
    }
    return OutOf(outline, *edge);
}

// The way the front of a church faces: out of the side of its tower `tower` that faces away from
// its nave `nave`, the first of them in the tower's ring if two do as much.
GridVector ChurchFacingOf(const Ring& tower, const Ring& nave) {
    const GridPoint towerMiddle = MiddleOf(tower);
    const GridPoint naveMiddle = MiddleOf(nave);
    const std::int64_t towardsEast = naveMiddle.mEast - towerMiddle.mEast;
    const std::int64_t towardsNorth = naveMiddle.mNorth - towerMiddle.mNorth;
    GridVector best;
    std::optional<double> bestAway;
    for (std::size_t i = 0; i < tower.size(); ++i) {
        const GridPoint& from = tower[i];
        const GridPoint& to = tower[(i + 1) % tower.size()];
        if (from == to) {
            continue;
        }
        const GridVector out{.mEast = to.mNorth - from.mNorth, .mNorth = from.mEast - to.mEast};
        // As a share of the side's length, so that a longer side doesn't count for more.
        const double away =
            -((static_cast<double>(out.mEast) * static_cast<double>(towardsEast)) +
              (static_cast<double>(out.mNorth) * static_cast<double>(towardsNorth))) /
            std::sqrt(static_cast<double>(SquaredLengthOf(from, to)));
        if (!bestAway.has_value() || away > *bestAway) {
            best = out;
            bestAway = away;
        }
    }
    return best;
}

// Adds the parts of `mesh` to `byColour`, each colour's to the list of that colour.
void AddParts(const FacadeMesh& mesh, std::vector<std::vector<FacadeMesh>>& byColour) {
    for (const FacadePart& part : mesh.mParts) {
        FacadeMesh one;
        one.mPoints.assign(mesh.mPoints.begin() + static_cast<std::ptrdiff_t>(part.mFirstPoint),
                           mesh.mPoints.begin() +
                               static_cast<std::ptrdiff_t>(part.mFirstPoint + part.mPointCount));
        for (std::size_t t = part.mFirstTriangle; t < part.mFirstTriangle + part.mTriangleCount;
             ++t) {
            std::array<std::uint32_t, 3> triangle = mesh.mTriangles[t];
            for (std::uint32_t& index : triangle) {
                index -= static_cast<std::uint32_t>(part.mFirstPoint);
            }
            one.mTriangles.push_back(triangle);
        }
        if (part.mColour >= byColour.size()) {
            byColour.resize(part.mColour + 1);
        }
        byColour[part.mColour].push_back(std::move(one));
    }
}

// The meshes in `byColour` as one, one part for each colour, in the order of Colours().
FacadeMesh JoinParts(const std::vector<std::vector<FacadeMesh>>& byColour) {
    FacadeMesh joined;
    for (std::size_t colour = 0; colour < byColour.size(); ++colour) {
        FacadePart part{.mColour = colour,
                        .mFirstPoint = joined.mPoints.size(),
                        .mPointCount = 0,
                        .mFirstTriangle = joined.mTriangles.size(),
                        .mTriangleCount = 0};
        for (const FacadeMesh& one : byColour[colour]) {
            const auto offset = static_cast<std::uint32_t>(joined.mPoints.size());
            for (std::array<std::uint32_t, 3> triangle : one.mTriangles) {
                for (std::uint32_t& index : triangle) {
                    index += offset;
                }
                joined.mTriangles.push_back(triangle);
            }
            joined.mPoints.insert(joined.mPoints.end(), one.mPoints.begin(), one.mPoints.end());
        }
        part.mPointCount = joined.mPoints.size() - part.mFirstPoint;
        part.mTriangleCount = joined.mTriangles.size() - part.mFirstTriangle;
        if (part.mTriangleCount > 0) {
            joined.mParts.push_back(part);
        } else {
            joined.mPoints.resize(part.mFirstPoint);
        }
    }
    return joined;
}

// `mesh` without the triangles that lie wholly at or below `bottomM` metres up.
FacadeMesh WithoutBelow(const FacadeMesh& mesh, double bottomM) {
    FacadeMesh kept = mesh;
    kept.mTriangles.clear();
    for (FacadePart& part : kept.mParts) {
        const std::size_t first = kept.mTriangles.size();
        for (std::size_t t = part.mFirstTriangle; t < part.mFirstTriangle + part.mTriangleCount;
             ++t) {
            const std::array<std::uint32_t, 3>& triangle = mesh.mTriangles[t];
            const double highestM =
                std::max({static_cast<double>(mesh.mPoints[triangle[0]].mPosition[1]),
                          static_cast<double>(mesh.mPoints[triangle[1]].mPosition[1]),
                          static_cast<double>(mesh.mPoints[triangle[2]].mPosition[1])});
            if (highestM > bottomM + kBelowBayM) {
                kept.mTriangles.push_back(triangle);
            }
        }
        part.mFirstTriangle = first;
        part.mTriangleCount = kept.mTriangles.size() - first;
    }
    std::erase_if(kept.mParts, [](const FacadePart& part) { return part.mTriangleCount == 0; });
    return kept;
}

// The face underneath `building`, at the bottom of its walls, in `colour`, looking down.
FacadeMesh FaceUnderneath(const Building& building, std::size_t colour) {
    std::vector<PlanePoint> polygon;
    for (const GridPoint& point : building.mOutline) {
        polygon.push_back({.mX = GuToMetres(point.mEast - building.mZero.mEast),
                           .mY = GuToMetres(point.mNorth - building.mZero.mNorth)});
    }
    FacadeMesh face;
    const std::optional<std::vector<std::array<std::size_t, 3>>> triangles = Triangulate(polygon);
    if (!triangles.has_value()) {
        return face;
    }
    const auto upM = static_cast<float>(building.mWallBottomM);
    for (const PlanePoint& point : polygon) {
        face.mPoints.push_back(
            {.mPosition = {static_cast<float>(point.mX), upM, static_cast<float>(-point.mY)},
             .mNormal = {0.0F, -1.0F, 0.0F}});
    }
    for (const std::array<std::size_t, 3>& triangle : *triangles) {
        // Counter-clockwise from above is clockwise from below.
        face.mTriangles.push_back({static_cast<std::uint32_t>(triangle[0]),
                                   static_cast<std::uint32_t>(triangle[2]),
                                   static_cast<std::uint32_t>(triangle[1])});
    }
    face.mParts.push_back({.mColour = colour,
                           .mFirstPoint = 0,
                           .mPointCount = face.mPoints.size(),
                           .mFirstTriangle = 0,
                           .mTriangleCount = face.mTriangles.size()});
    return face;
}

// `mesh` turned about its zero point so that `facing` looks along +z.
void TurnToFront(FacadeMesh& mesh, const GridVector& facing) {
    const double east = static_cast<double>(facing.mEast);
    const double north = static_cast<double>(facing.mNorth);
    const double length = std::sqrt((east * east) + (north * north));
    if (!(length > 0.0)) {
        return;
    }
    // The front looks along (east, -north) in x and z; this turns that to (0, 1).
    const double cos = -north / length;
    const double sin = east / length;
    const auto turn = [&](std::array<float, 3>& vector) {
        const auto x = static_cast<double>(vector[0]);
        const auto z = static_cast<double>(vector[2]);
        vector[0] = static_cast<float>((x * cos) - (z * sin));
        vector[2] = static_cast<float>((x * sin) + (z * cos));
    };
    for (MeshPoint& point : mesh.mPoints) {
        turn(point.mPosition);
        turn(point.mNormal);
    }
}

// The top of a church's tower: the first case of `tower_top` of its line that applies, else by the
// tower's height.
TowerTop TopOf(Evaluator& evaluator, const DistrictKind& kind, const FactValues& facts,
               const Place& place, double towerHeightM) {
    const auto line =
        std::ranges::find(kind.mAmenities, AmenityKind::Church, &AmenityDefinition::mKind);
    if (line != kind.mAmenities.end()) {
        const Cases<WordOrShares<TowerTop>>& cases = line->mTowerTop;
        const std::optional<std::size_t> at =
            evaluator.FirstCase(cases, "church.tower_top", facts, place);
        if (at.has_value()) {
            const WordOrShares<TowerTop>& value = cases[*at].mDo.mValue;
            if (const TowerTop* top = std::get_if<TowerTop>(&value)) {
                return *top;
            }
            const Shares* shares = std::get_if<Shares>(&value);
            const std::optional<NumberOrWord> picked =
                shares != nullptr ? std::optional<NumberOrWord>(
                                        evaluator.Pick(*shares, "church.tower_top", *at, place))
                                  : std::nullopt;
            const std::string* word =
                picked.has_value() ? std::get_if<std::string>(&*picked) : nullptr;
            if (word != nullptr) {
                const std::span<const std::string_view> names = TowerTopNames();
                const auto found = std::ranges::find(names, *word);
                if (found != names.end()) {
                    return static_cast<TowerTop>(found - names.begin());
                }
            }
        }
    }
    if (towerHeightM < kTownChurchM) {
        return TowerTop::SaddleRoof;
    }
    return towerHeightM < kGruenderzeitChurchM ? TowerTop::Pyramid : TowerTop::Spire;
}

// Where an object's rules are: its District Kind and the file that has it. The station has none
// (StationOf).
struct KindOf {
    const RuleFile* mFile = nullptr;
    std::size_t mKind = 0;
};

// What one task makes of one object.
struct Made {
    BuildingObject mObject;
    std::size_t mSimplerRoofs = 0;
};

// Makes one object, with `kind` the rules of its District.
class ObjectMaker {
public:
    ObjectMaker(const Layout& layout, const BuildingObjectsSettings& settings,
                std::span<const Ring> reach, const KindOf& kind,
                std::vector<std::uint32_t> footprints)
        : mLayout(layout), mSettings(settings), mKind(kind.mFile->mDistrictKinds[kind.mKind]),
          mEvaluator(*kind.mFile, kind.mKind, settings.mSeed), mFootprints(std::move(footprints)) {
        const Footprint& main = layout.mFootprints[mFootprints.front()];
        mLotIndex = main.mLot;
        mLotFacts = LotFactsOf(layout, mLotIndex, settings.mRegion, reach);
        const Lot& lot = layout.mLots[mLotIndex];
        mLotPlace = PlaceOfLot(layout, mLotIndex,
                               layout.mDistricts[layout.mBlocks[lot.mBlock].mDistrict].mPhase);
        // The Footprints of the Lot, for the number that keys each building's piece.
        for (std::uint32_t i = 0; i < layout.mFootprints.size(); ++i) {
            if (layout.mFootprints[i].mLot == mLotIndex) {
                mLotFootprints.push_back(i);
            }
        }
    }

    Result<Made> Make() {
        KeepChoices();
        Made made;
        made.mObject.mFootprints = mFootprints;
        const Footprint& main = mLayout.mFootprints[mFootprints.front()];
        made.mObject.mZero = MiddleOf(main.mOutline);
        made.mObject.mFacing = FacingOf(main);
        std::vector<std::vector<FacadeMesh>> byColour;
        std::vector<bool> done(mFootprints.size(), false);
        if (const std::optional<std::vector<std::size_t>> church = ChurchParts()) {
            const Ring& nave = mLayout.mFootprints[mFootprints[(*church)[0]]].mOutline;
            const Ring& tower = mLayout.mFootprints[mFootprints[(*church)[1]]].mOutline;
            made.mObject.mFacing = ChurchFacingOf(tower, nave);
            AddParts(MakeChurchOf(*church, made.mObject.mZero), byColour);
            for (const std::size_t part : *church) {
                done[part] = true;
            }
        }
        for (std::size_t i = 0; i < mFootprints.size(); ++i) {
            if (done[i]) {
                continue;
            }
            Result<WholeBuilding> whole = MakeOne(mFootprints[i], made.mObject.mZero);
            if (!whole.has_value()) {
                return Unexpected(std::move(whole).error());
            }
            if (whole->mIsSimplerRoof) {
                ++made.mSimplerRoofs;
            }
            AddParts(whole->mMesh, byColour);
        }
        made.mObject.mMesh = JoinParts(byColour);
        TurnToFront(made.mObject.mMesh, made.mObject.mFacing);
        return made;
    }

private:
    // The Place of Footprint `footprint`, as Placement had it.
    [[nodiscard]] Place PlaceOf(std::uint32_t footprint) const {
        Place place = mLotPlace;
        const Footprint& building = mLayout.mFootprints[footprint];
        place.mBuilding = building.mBuildingKey;
        const auto number = static_cast<std::size_t>(std::ranges::find(mLotFootprints, footprint) -
                                                     mLotFootprints.begin());
        place.mPiece = KeyOfPart(building.mBuildingKey, number);
        return place;
    }

    // Keeps what the Lots step rolled, as Placement does, then rolls every Choice for each
    // building with the facts Placement had, so that each gets the result it got in Placement.
    void KeepChoices() {
        KeepChoicesOfLot(mEvaluator, mKind, mLayout.mLots[mLotIndex], mLotPlace);
        for (const std::uint32_t footprint : mFootprints) {
            const Place place = PlaceOf(footprint);
            for (std::size_t choice = 0; choice < mKind.mChoices.size(); ++choice) {
                static_cast<void>(mEvaluator.ChoiceResult(choice, mLotFacts, place));
            }
        }
    }

    // The Building of Footprint `footprint`, measured from `zero`.
    [[nodiscard]] Building BuildingOf(const Footprint& footprint, const GridPoint& zero) const {
        const RoofKind roof = RoofKindOf(footprint.mRoofType);
        Building building{.mOutline = footprint.mOutline,
                          .mSides = SidesOf(footprint),
                          .mWallBottomM = 0.0,
                          .mEavesM = GuToMetres(footprint.mEavesHeightGu),
                          .mRoof = roof,
                          .mSlope = footprint.mRoofPitch > 0.0 ? footprint.mRoofPitch : 1.0,
                          .mParapetM = roof != RoofKind::Flat                    ? 0.0
                                       : footprint.mPart == BuildingPart::Garage ? kGarageParapetM
                                                                                 : kParapetM,
                          .mZero = zero};
        if (footprint.mPart == BuildingPart::Bay) {
            const double secondFloorM =
                GuToMetres(footprint.mBaseHeightGu + footprint.mGroundFloorHeightGu);
            if (secondFloorM < building.mEavesM) {
                building.mWallBottomM = secondFloorM;
            }
        }
        return building;
    }

    // Footprint `footprint` made whole, measured from `zero`.
    Result<WholeBuilding> MakeOne(std::uint32_t footprint, const GridPoint& zero) {
        const Footprint& building = mLayout.mFootprints[footprint];
        const Lot& lot = mLayout.mLots[building.mLot];
        const WholeBuildingInput input{
            .mBuilding = BuildingOf(building, zero),
            .mFacts = BuildingFacts(mLayout, building, mLotFacts),
            .mPlace = PlaceOf(footprint),
            .mTownHallTurret =
                lot.mAmenity == AmenityKind::TownHall &&
                building.mPart == BuildingPart::MainBuilding &&
                !IsDeeperThan(RidgeOfFootprint(building), MetresToGu(kDeepestTurretHallM)),
            .mDetail = mSettings.mDetail};
        Result<WholeBuilding> whole = MakeWholeBuilding(input, mEvaluator, mKind);
        if (!whole.has_value() || building.mPart != BuildingPart::Bay ||
            !(input.mBuilding.mWallBottomM > 0.0)) {
            return whole;
        }
        const BuildingLook look =
            WorkOutBuildingLook(mEvaluator, mKind, input.mFacts, input.mPlace);
        std::vector<std::vector<FacadeMesh>> byColour;
        AddParts(WithoutBelow(whole->mMesh, input.mBuilding.mWallBottomM), byColour);
        AddParts(FaceUnderneath(input.mBuilding, look.mWallColour), byColour);
        whole->mMesh = JoinParts(byColour);
        return whole;
    }

    // The numbers in mFootprints of the nave, the tower and the arms, when the object is a church
    // that MakeChurch can make.
    [[nodiscard]] std::optional<std::vector<std::size_t>> ChurchParts() const {
        const Footprint& main = mLayout.mFootprints[mFootprints.front()];
        if (main.mPart != BuildingPart::MainBuilding ||
            mLayout.mLots[main.mLot].mAmenity != AmenityKind::Church) {
            return std::nullopt;
        }
        std::vector<std::size_t> parts = {0};
        for (std::size_t i = 1; i < mFootprints.size(); ++i) {
            if (mLayout.mFootprints[mFootprints[i]].mPart == BuildingPart::SideWing) {
                parts.push_back(i);
            }
        }
        const bool rectangles =
            std::ranges::all_of(parts.begin() + 1, parts.end(), [&](std::size_t i) {
                return mLayout.mFootprints[mFootprints[i]].mOutline.size() == 4;
            });
        if ((parts.size() != 2 && parts.size() != 4) || !rectangles) {
            return std::nullopt;
        }
        return parts;
    }

    // The church of the parts `parts`, measured from `zero`.
    FacadeMesh MakeChurchOf(const std::vector<std::size_t>& parts, const GridPoint& zero) {
        const std::uint32_t naveIndex = mFootprints[parts[0]];
        const Footprint& nave = mLayout.mFootprints[naveIndex];
        const Footprint& tower = mLayout.mFootprints[mFootprints[parts[1]]];
        const FactValues facts = BuildingFacts(mLayout, nave, mLotFacts);
        const Place place = PlaceOf(naveIndex);
        const double towerHeightM = GuToMetres(tower.mEavesHeightGu);
        Church church{.mTower = tower.mOutline,
                      .mNaveAndChoir = nave.mOutline,
                      .mArms = {},
                      .mTowerHeightM = towerHeightM,
                      .mTop = TopOf(mEvaluator, mKind, mLotFacts, place, towerHeightM),
                      .mLook = WorkOutBuildingLook(mEvaluator, mKind, facts, place),
                      .mZero = zero};
        for (std::size_t i = 2; i < parts.size(); ++i) {
            church.mArms.push_back(mLayout.mFootprints[mFootprints[parts[i]]].mOutline);
        }
        return MakeChurch(church, mSettings.mDetail);
    }

    const Layout& mLayout;
    const BuildingObjectsSettings& mSettings;
    const DistrictKind& mKind;
    Evaluator mEvaluator;
    std::vector<std::uint32_t> mFootprints;
    std::uint32_t mLotIndex = 0;
    FactValues mLotFacts;
    Place mLotPlace;
    std::vector<std::uint32_t> mLotFootprints;
};

// The building of `station`, the object of `footprints`, made by MakeStation in `detail`.
Made MakeStationObject(const Layout& layout, const Station& station,
                       const std::vector<std::uint32_t>& footprints, LevelOfDetail detail) {
    const Footprint& main = layout.mFootprints[footprints.front()];
    const std::uint32_t front = station.mFront;
    Made made;
    made.mObject.mFootprints = footprints;
    made.mObject.mZero = MiddleOf(main.mOutline);
    made.mObject.mFacing = OutOf(main.mOutline, front);
    made.mObject.mMesh = MakeStation({.mOutline = main.mOutline,
                                      .mFront = front,
                                      .mZero = made.mObject.mZero,
                                      .mDetail = detail});
    TurnToFront(made.mObject.mMesh, made.mObject.mFacing);
    return made;
}

// The station whose building is the object whose first Footprint is `footprint`, or nothing when
// it is another building.
const Station* StationOf(const Layout& layout, std::uint32_t footprint) {
    const Footprint& main = layout.mFootprints[footprint];
    if (!layout.mStation.has_value() || main.mPart != BuildingPart::MainBuilding ||
        main.mLot != layout.mStation->mLot) {
        return nullptr;
    }
    return &*layout.mStation;
}

// The Footprints of each object, in the order of their first Footprint.
std::vector<std::vector<std::uint32_t>> GroupsOf(const Layout& layout) {
    std::vector<std::vector<std::uint32_t>> groups;
    std::vector<std::optional<std::size_t>> groupOf(layout.mFootprints.size());
    for (std::uint32_t i = 0; i < layout.mFootprints.size(); ++i) {
        const Footprint& footprint = layout.mFootprints[i];
        const std::optional<std::uint32_t> main = footprint.mMainBuilding;
        if (footprint.mPart != BuildingPart::MainBuilding && main.has_value() &&
            *main < layout.mFootprints.size() &&
            layout.mFootprints[*main].mPart == BuildingPart::MainBuilding) {
            continue;
        }
        groupOf[i] = groups.size();
        groups.push_back({i});
    }
    // The others belong to a Main Building, which has a group.
    for (std::uint32_t i = 0; i < layout.mFootprints.size(); ++i) {
        const std::optional<std::uint32_t> main = layout.mFootprints[i].mMainBuilding;
        if (!groupOf[i].has_value() && main.has_value()) {
            const std::optional<std::size_t> group = groupOf[*main];
            if (group.has_value()) {
                groups[*group].push_back(i);
            }
        }
    }
    return groups;
}

// Makes the objects as MakeBuildingObjects says, but throws when there isn't enough memory outside
// its tasks.
Result<std::vector<BuildingObject>> MakeObjects(const Layout& layout,
                                                const BuildingObjectsSettings& settings,
                                                Executor* executor, LogSink* logSink,
                                                const std::atomic<bool>* stop) {
    std::vector<std::vector<std::uint32_t>> groups = GroupsOf(layout);
    if (settings.mDistricts != nullptr) {
        CITY_GRAMMAR_ASSERT(settings.mDistricts->size() == layout.mDistricts.size(),
                            "one flag for each District");
        std::erase_if(groups, [&](const std::vector<std::uint32_t>& group) {
            const Footprint& main = layout.mFootprints[group.front()];
            return !(
                *settings.mDistricts)[layout.mBlocks[layout.mLots[main.mLot].mBlock].mDistrict];
        });
    }
    std::vector<KindOf> kinds;
    kinds.reserve(groups.size());
    for (const std::vector<std::uint32_t>& group : groups) {
        if (StationOf(layout, group.front()) != nullptr) {
            // MakeStation needs no Rule File.
            kinds.emplace_back();
            continue;
        }
        const Footprint& main = layout.mFootprints[group.front()];
        const std::uint32_t districtIndex =
            layout.mBlocks[layout.mLots[main.mLot].mBlock].mDistrict;
        const District& district = layout.mDistricts[districtIndex];
        const RulesOfDistrict rules = RulesFor(settings.mFiles, district);
        if (rules.mFile == nullptr) {
            return Unexpected(
                Error{.mCode = ErrorCode::OutOfRange,
                      .mMessage = std::format("no Rule File has the Era `{}` of District {}",
                                              district.mEra, districtIndex)});
        }
        if (rules.mKind == nullptr) {
            return Unexpected(Error{
                .mCode = ErrorCode::OutOfRange,
                .mMessage = std::format("the Rule File of the Era `{}` has no District Kind `{}`, "
                                        "which District {} is",
                                        district.mEra, district.mDistrictKind, districtIndex)});
        }
        kinds.push_back(
            KindOf{.mFile = rules.mFile, .mKind = DistrictKindIndex(*rules.mFile, *rules.mKind)});
    }
    if (IsStopped(stop)) {
        return Unexpected(StoppedError());
    }
    // This fails only through a bug of ours, which would have shown in Placement before, since it
    // works out the same land. Going on without it would turn the buildings from the streets, and
    // no ErrorCode names a bug of ours, so the host hears of it as NotEnoughMemory. Memory that
    // runs out in it throws, and the try of MakeBuildingObjects catches it.
    const std::optional<Rings> reach = StreetReach(layout);
    if (!reach.has_value()) {
        return Unexpected(NotEnoughMemory("make the buildings"));
    }
    std::vector<std::optional<Result<Made>>> made(groups.size());
    const bool enoughMemory = TryTasks(executor, groups.size(), [&](std::size_t task) {
        if (IsStopped(stop)) {
            return;
        }
        if (const Station* station = StationOf(layout, groups[task].front())) {
            made[task] = MakeStationObject(layout, *station, groups[task], settings.mDetail);
            return;
        }
        ObjectMaker maker(layout, settings, *reach, kinds[task], groups[task]);
        made[task] = maker.Make();
    });
    // Tasks that saw the flag made nothing.
    if (IsStopped(stop)) {
        return Unexpected(StoppedError());
    }
    if (!enoughMemory) {
        return Unexpected(NotEnoughMemory("make the buildings"));
    }
    std::vector<BuildingObject> objects;
    objects.reserve(groups.size());
    std::size_t simplerRoofs = 0;
    for (std::optional<Result<Made>>& one : made) {
        CITY_GRAMMAR_ASSERT(one.has_value(), "every task ran");
        if (!one->has_value()) {
            return Unexpected(std::move(*one).error());
        }
        simplerRoofs += (*one)->mSimplerRoofs;
        objects.push_back(std::move((*one)->mObject));
    }
    if (simplerRoofs > 0) {
        Log(logSink, LogLevel::Info, LogSource::Settlement,
            "{} of the buildings got a simpler roof than the one asked for, because it couldn't be "
            "made",
            simplerRoofs);
    }
    return objects;
}

} // namespace

FactValues FactsOfBuilding(const Layout& layout, std::uint32_t footprint, Region region,
                           std::span<const Ring> reach) {
    CITY_GRAMMAR_ASSERT(footprint < layout.mFootprints.size(), "the Footprint exists");
    const Footprint& building = layout.mFootprints[footprint];
    return BuildingFacts(layout, building, LotFactsOf(layout, building.mLot, region, reach));
}

FactValues FactsOfLot(const Layout& layout, std::uint32_t lot, Region region,
                      std::span<const Ring> reach) {
    CITY_GRAMMAR_ASSERT(lot < layout.mLots.size(), "the Lot exists");
    return LotFactsOf(layout, lot, region, reach);
}

RulesOfDistrict RulesFor(std::span<const RuleFile> files, const District& district) noexcept {
    const auto file = std::ranges::find(files, district.mEra, &RuleFile::mEra);
    if (file == files.end()) {
        return {};
    }
    return {.mFile = &*file, .mKind = DistrictKindNamed(*file, district.mDistrictKind)};
}

std::vector<std::vector<std::uint32_t>> ObjectFootprints(const Layout& layout) {
    return GroupsOf(layout);
}

Result<std::vector<BuildingObject>> MakeBuildingObjects(const Layout& layout,
                                                        const BuildingObjectsSettings& settings,
                                                        Executor* executor, LogSink* logSink,
                                                        const std::atomic<bool>* stop) noexcept {
    try {
        return MakeObjects(layout, settings, executor, logSink, stop);
    } catch (...) {
        return Unexpected(NotEnoughMemory("make the buildings"));
    }
}

} // namespace CityGrammar::Detail
