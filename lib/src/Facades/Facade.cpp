#include "Facades/Facade.hpp"

#include "Basics/Assert.hpp"
#include "Buildings/BuildingMesh.hpp"
#include "Facades/FacadeShapes.hpp"
#include "Geometry/Grid.hpp"
#include "Roofs/RoofProfiles.hpp"
#include "Rules/BuildingLook.hpp"
#include "Rules/CutSizes.hpp"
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
#include <format>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

namespace CityGrammar::Detail {

namespace {

// A rectangle of a wall that a rule is applied to, in metres in the wall's frame, with its key.
struct Piece {
    double mLeftM = 0.0;
    double mRightM = 0.0;
    double mBottomM = 0.0;
    double mTopM = 0.0;
    // KeyOfPart and KeyOfRepeatedPart: the whole wall has the key of the Place.
    std::uint64_t mKey = 0;
};

// Where the case of a rule stands in the Rule File, for a mistake found while carrying it out.
struct CaseRef {
    FilePosition mPosition = {};
    std::string_view mKeyPath = {};
};

// A number fact of the building, which the caller has set.
double NumberFact(const FactValues& facts, std::string_view name) noexcept {
    const auto* value = std::get_if<double>(&facts.Get(name));
    CITY_GRAMMAR_ASSERT(value != nullptr, "the fact is a number");
    return value != nullptr ? *value : 0.0;
}

// The heights of the storeys of a building, in metres.
struct Storeys {
    // Where the ground floor ends, and the floor it stands on.
    double mGroundFloorTopM = 0.0;
    double mGroundFloorM = 0.0;
    double mStoreyHeightM = 0.0;
    std::size_t mCount = 1;

    // The number of the storey that the height `upM` lies in.
    [[nodiscard]] std::size_t NumberAt(double upM) const noexcept {
        if (upM < mGroundFloorTopM) {
            return 1;
        }
        if (!(mStoreyHeightM > 0.0)) {
            return mCount;
        }
        const double above = std::floor((upM - mGroundFloorTopM) / mStoreyHeightM);
        if (above >= static_cast<double>(mCount)) {
            return mCount;
        }
        return std::min(mCount, 2 + static_cast<std::size_t>(above));
    }

    // The height of the floor of storey `number`, in metres.
    [[nodiscard]] double FloorOf(std::size_t number) const noexcept {
        if (number <= 1) {
            return mGroundFloorM;
        }
        return mGroundFloorTopM + (static_cast<double>(number - 2) * mStoreyHeightM);
    }
};

Storeys StoreysOf(const FactValues& facts) noexcept {
    const double baseM = NumberFact(facts, "building.base_height");
    const double storeys = std::floor(NumberFact(facts, "building.storeys"));
    return Storeys{.mGroundFloorTopM = baseM + NumberFact(facts, "building.ground_floor_height"),
                   .mGroundFloorM = baseM,
                   .mStoreyHeightM = NumberFact(facts, "building.storey_height"),
                   .mCount = storeys >= 1.0 ? static_cast<std::size_t>(storeys) : 1};
}

// Carries out the rules of `buildings` on one wall, and collects the faces of its Shapes. The way
// it tries the cases of a rule, reports a mistake and reads a side follows Placement's Lot, which
// keeps its own copy for now: Placement comes after Facades among the layers, and may share this
// once it uses CutSizesOf too.
class WallRules {
public:
    WallRules(Evaluator& evaluator, const DistrictKind& kind, const FactValues& facts,
              const Place& place, const ShapeSettings& settings, bool atStreet) noexcept
        : mEvaluator(evaluator), mKind(kind), mFacts(facts), mPlace(place), mSettings(settings),
          mStoreys(StoreysOf(facts)), mWallFaces(atStreet ? "street" : "courtyard") {}

    // Carries out the rule at `rule` on the whole wall. Returns the mistake in the file, if any.
    std::optional<Error> Run(std::size_t rule, const Piece& wall) {
        ApplyRule(rule, wall, 1, nullptr);
        return mError;
    }

    // The faces of the Shapes.
    std::vector<WallFace>& Faces() noexcept { return mFaces; }

private:
    // The facts on `piece`: the building's, and those of its storey and wall.
    [[nodiscard]] FactValues FactsOf(const Piece& piece) const {
        FactValues facts = mFacts;
        const std::size_t storey = StoreyOf(piece);
        facts.Set("wall.faces", std::string(mWallFaces));
        facts.Set("storey.number", static_cast<double>(storey));
        facts.Set("storey.top", storey == mStoreys.mCount);
        return facts;
    }

    [[nodiscard]] std::size_t StoreyOf(const Piece& piece) const noexcept {
        return mStoreys.NumberAt((piece.mBottomM + piece.mTopM) / 2.0);
    }

    [[nodiscard]] Place PlaceOf(std::uint64_t key) const noexcept {
        Place place = mPlace;
        place.mPiece = key;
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

    // Counts one more part on the wall. Returns false, having failed with the case `here`, when
    // there are more than kMostPartsOnWall.
    bool CountPart(const CaseRef& here) {
        if (++mParts > kMostPartsOnWall) {
            Fail(here,
                 std::format("the rules make more than {} parts on one wall", kMostPartsOnWall));
            return false;
        }
        return true;
    }

    // Carries out the rule at `rule` on `piece`, `level` rules deep, named by the case `caller`.
    void ApplyRule(std::size_t rule, const Piece& piece, std::size_t level, const CaseRef* caller) {
        if (mError.has_value()) {
            return;
        }
        if (level > kMostFacadeRuleLevels) {
            CITY_GRAMMAR_ASSERT(caller != nullptr, "a rule deeper than the first has a caller");
            Fail(caller != nullptr ? *caller : CaseRef{},
                 std::format("the rules call each other more than {} levels deep",
                             kMostFacadeRuleLevels));
            return;
        }
        CITY_GRAMMAR_ASSERT(rule < mKind.mBuildingsRules.size(), "the rule exists");
        const RuleDefinition& definition = mKind.mBuildingsRules[rule];
        const Place place = PlaceOf(piece.mKey);
        const FactValues facts = FactsOf(piece);
        std::optional<std::size_t> at =
            mEvaluator.FirstCase(definition.mCases, definition.mName, facts, place);
        while (at.has_value()) {
            const Located<Rule>& what = definition.mCases[*at].mDo;
            const CaseRef here{.mPosition = what.mPosition,
                               .mKeyPath = *at < definition.mCaseKeyPaths.size()
                                               ? std::string_view(definition.mCaseKeyPaths[*at])
                                               : std::string_view{}};
            if (what.mValue.mKind == RuleKind::Shape) {
                ApplyName(what.mValue.mShape, piece, level, here);
                return;
            }
            if (TryCut(what.mValue, piece, facts, level, here)) {
                return;
            }
            at = mEvaluator.FirstCase(definition.mCases, definition.mName, facts, place, *at + 1);
        }
        // No case applies: the piece stays plain, which is no mistake.
    }

    // Makes `name`, a rule or a Shape, of `piece`, which the case `here` gave.
    void ApplyName(const Name& name, const Piece& piece, std::size_t level, const CaseRef& here) {
        if (mError.has_value()) {
            return;
        }
        if (name.mKind == NameKind::Rule) {
            ApplyRule(name.mIndex, piece, level + 1, &here);
            return;
        }
        CITY_GRAMMAR_ASSERT(name.mKind == NameKind::Shape && name.mIndex < Shapes().size(),
                            "a rule names rules and Shapes");
        if (name.mIndex >= Shapes().size()) {
            return;
        }
        const std::size_t storey = StoreyOf(piece);
        const ShapePiece shapePiece{.mLeftM = piece.mLeftM,
                                    .mRightM = piece.mRightM,
                                    .mBottomM = piece.mBottomM,
                                    .mTopM = piece.mTopM,
                                    .mFloorM = std::max(mStoreys.FloorOf(storey), piece.mBottomM),
                                    .mStorey = storey};
        AddShape(Shapes()[name.mIndex].mName, shapePiece, mSettings, mFaces);
    }

    // Which side an `across` cut starts from: whether it is the right one. None when the cut
    // doesn't apply.
    std::optional<bool> FromRight(const std::optional<Side>& side, const FactValues& facts,
                                  const Place& place) {
        if (!side.has_value()) {
            return false;
        }
        switch (side->mKind) {
        case SideKind::Left:
            return false;
        case SideKind::Right:
            return true;
        case SideKind::PairedSide:
            // A wall has no partner.
            return std::nullopt;
        case SideKind::Choice:
            break;
        }
        const std::optional<NumberOrWord> result =
            mEvaluator.ChoiceResult(side->mChoice.mIndex, facts, place);
        const std::string* word = result.has_value() ? std::get_if<std::string>(&*result) : nullptr;
        if (word == nullptr) {
            return std::nullopt;
        }
        return *word == "right";
    }

    // Carries out the cut `rule` on `piece`, whose facts are `facts`, the case `here`. Returns
    // whether it applies; when it doesn't, it has made nothing.
    bool TryCut(const Rule& rule, const Piece& piece, const FactValues& facts, std::size_t level,
                const CaseRef& here) {
        if (rule.mDirection != CutDirection::Across && rule.mDirection != CutDirection::Up) {
            // `back` and `around` mean nothing on a wall.
            return false;
        }
        const bool across = rule.mDirection == CutDirection::Across;
        const Place place = PlaceOf(piece.mKey);
        const std::optional<bool> fromRight = FromRight(rule.mFrom, facts, place);
        if (!fromRight.has_value()) {
            return false;
        }
        // `from right` turns only `across` round.
        const bool reversed = across && *fromRight;
        const double lengthM = across ? piece.mRightM - piece.mLeftM : piece.mTopM - piece.mBottomM;
        const double widthM = across ? piece.mTopM - piece.mBottomM : piece.mRightM - piece.mLeftM;
        const double toleranceM = GuToMetres(kFacadeRoundingGu);
        const auto size = [&](const SizeRequest& request) -> std::optional<double> {
            const Place at =
                request.mCopy.has_value()
                    ? PlaceOf(KeyOfRepeatedPart(piece.mKey, request.mPart, *request.mCopy))
                    : place;
            return mEvaluator.Calculate(*request.mCalculation, facts, at);
        };
        const std::size_t mostParts = kMostPartsOnWall - std::min(mParts, kMostPartsOnWall);
        const CutSizes sizes =
            CutSizesOf(rule.mParts, lengthM, widthM, toleranceM, mostParts, SizeRef(size));
        if (sizes.mOutcome == CutOutcome::TooManyParts) {
            Fail(here,
                 std::format("the rules make more than {} parts on one wall", kMostPartsOnWall));
            return true;
        }
        if (sizes.mOutcome == CutOutcome::DoesNotFit) {
            return false;
        }

        // Lay the parts out from the start side. The last part takes a strip at the end that is
        // as thin as rounding.
        std::size_t last = sizes.mParts.size();
        for (std::size_t i = 0; i < sizes.mParts.size(); ++i) {
            last = sizes.mParts[i].mSizeM > 0.0 ? i : last;
        }
        const bool fillsEnd = sizes.mLeftOverM <= toleranceM;
        double atM = 0.0;
        for (std::size_t i = 0; i < sizes.mParts.size() && !mError.has_value(); ++i) {
            const SizedPart& one = sizes.mParts[i];
            // Never beyond the piece, where fixed sizes are too long by rounding.
            const double beginM = std::min(atM, lengthM);
            atM = std::min(atM + one.mSizeM, lengthM);
            if (one.mSizeM <= 0.0) {
                continue;
            }
            if (!CountPart(here)) {
                return true;
            }
            const bool atEnd = i == last && fillsEnd;
            Piece sub = Along(piece, across, reversed, beginM, atEnd ? lengthM : atM);
            sub.mKey = one.mCopy.has_value() ? KeyOfRepeatedPart(piece.mKey, one.mPart, *one.mCopy)
                                             : KeyOfPart(piece.mKey, one.mPart);
            if (one.mCrossM.has_value()) {
                // `a x b` puts b across the cut, from the bottom or the left. The rest is plain.
                const double crossM = *one.mCrossM;
                if (crossM <= 0.0) {
                    continue;
                }
                if (widthM - crossM > toleranceM) {
                    sub = Along(sub, !across, false, 0.0, crossM);
                }
            }
            ApplyName(rule.mParts[one.mPart].mShape, sub, level, here);
        }
        return true;
    }

    // The part of `piece` from `beginM` to `endM` along `across` or up, counted from its right
    // side when `reversed`. An end at 0 or at the piece's length takes the piece's side exactly.
    static Piece Along(const Piece& piece, bool across, bool reversed, double beginM,
                       double endM) noexcept {
        Piece part = piece;
        if (!across) {
            const double heightM = piece.mTopM - piece.mBottomM;
            part.mBottomM = beginM <= 0.0 ? piece.mBottomM : piece.mBottomM + beginM;
            part.mTopM = endM >= heightM ? piece.mTopM : piece.mBottomM + endM;
            return part;
        }
        const double widthM = piece.mRightM - piece.mLeftM;
        if (!reversed) {
            part.mLeftM = beginM <= 0.0 ? piece.mLeftM : piece.mLeftM + beginM;
            part.mRightM = endM >= widthM ? piece.mRightM : piece.mLeftM + endM;
        } else {
            part.mRightM = beginM <= 0.0 ? piece.mRightM : piece.mRightM - beginM;
            part.mLeftM = endM >= widthM ? piece.mLeftM : piece.mRightM - endM;
        }
        return part;
    }

    Evaluator& mEvaluator;
    const DistrictKind& mKind;
    const FactValues& mFacts;
    Place mPlace;
    const ShapeSettings& mSettings;
    Storeys mStoreys;
    std::string_view mWallFaces;
    std::vector<WallFace> mFaces = {};
    std::size_t mParts = 0;
    std::optional<Error> mError = std::nullopt;
};

// The index of the rule of `buildings` called `name`, or none.
std::optional<std::size_t> FindRule(const DistrictKind& kind, std::string_view name) noexcept {
    for (std::size_t i = 0; i < kind.mBuildingsRules.size(); ++i) {
        if (kind.mBuildingsRules[i].mName == name) {
            return i;
        }
    }
    return std::nullopt;
}

// Turns points of a wall's frame into positions of the mesh, and its sides into normals.
class WallFrame {
public:
    explicit WallFrame(const FacadeWall& wall) noexcept
        : mStartEastM(GuToMetres(wall.mStart.mEast - wall.mZero.mEast)),
          mStartNorthM(GuToMetres(wall.mStart.mNorth - wall.mZero.mNorth)) {
        const double eastM = GuToMetres(wall.mEnd.mEast - wall.mStart.mEast);
        const double northM = GuToMetres(wall.mEnd.mNorth - wall.mStart.mNorth);
        mLengthM = std::sqrt((eastM * eastM) + (northM * northM));
        CITY_GRAMMAR_ASSERT(mLengthM > 0.0, "a wall has a length");
        if (mLengthM > 0.0) {
            mAlongEast = eastM / mLengthM;
            mAlongNorth = northM / mLengthM;
        }
    }

    [[nodiscard]] double LengthM() const noexcept { return mLengthM; }

    // The position of `point`: x east, y up, z south. The outline runs counter-clockwise, so out
    // is to the right of the way along.
    [[nodiscard]] std::array<float, 3> PositionOf(const WallPoint& point) const noexcept {
        const double eastM =
            mStartEastM + (point.mAlongM * mAlongEast) + (point.mOutM * mAlongNorth);
        const double northM =
            mStartNorthM + (point.mAlongM * mAlongNorth) - (point.mOutM * mAlongEast);
        return {static_cast<float>(eastM), static_cast<float>(point.mUpM),
                static_cast<float>(-northM)};
    }

    // The normal of a face that looks so.
    [[nodiscard]] std::array<float, 3> NormalOf(FaceSide side) const noexcept {
        const auto alongX = static_cast<float>(mAlongEast);
        const auto alongZ = static_cast<float>(-mAlongNorth);
        switch (side) {
        case FaceSide::Front:
            // Out is (north, -east) of the way along, on the ground.
            return {static_cast<float>(mAlongNorth), 0.0F, static_cast<float>(mAlongEast)};
        case FaceSide::Top:
            return {0.0F, 1.0F, 0.0F};
        case FaceSide::Bottom:
            return {0.0F, -1.0F, 0.0F};
        case FaceSide::Left:
            return {-alongX, 0.0F, -alongZ};
        case FaceSide::Right:
            break;
        }
        return {alongX, 0.0F, alongZ};
    }

private:
    double mStartEastM = 0.0;
    double mStartNorthM = 0.0;
    double mLengthM = 0.0;
    double mAlongEast = 1.0;
    double mAlongNorth = 0.0;
};

// The mesh of `faces`, joined by colour in the order of Colours(), and in their own order within a
// colour.
FacadeMesh MeshOf(std::vector<WallFace>& faces, const WallFrame& frame) {
    std::ranges::stable_sort(faces, {}, &WallFace::mColour);
    FacadeMesh mesh;
    mesh.mPoints.reserve(faces.size() * 4);
    mesh.mTriangles.reserve(faces.size() * 2);
    for (const WallFace& face : faces) {
        if (mesh.mParts.empty() || mesh.mParts.back().mColour != face.mColour) {
            mesh.mParts.push_back(FacadePart{.mColour = face.mColour,
                                             .mFirstPoint = mesh.mPoints.size(),
                                             .mFirstTriangle = mesh.mTriangles.size()});
        }
        const auto first = static_cast<std::uint32_t>(mesh.mPoints.size());
        const std::array<float, 3> normal = frame.NormalOf(face.mSide);
        for (const WallPoint& corner : face.mCorners) {
            mesh.mPoints.push_back(
                MeshPoint{.mPosition = frame.PositionOf(corner), .mNormal = normal});
        }
        mesh.mTriangles.push_back({first, first + 1, first + 2});
        mesh.mTriangles.push_back({first, first + 2, first + 3});
        FacadePart& part = mesh.mParts.back();
        part.mPointCount += 4;
        part.mTriangleCount += 2;
    }
    return mesh;
}

} // namespace

Result<FacadeMesh> MakeFacade(const FacadeWall& wall, Evaluator& evaluator,
                              const DistrictKind& kind, const FactValues& facts,
                              const BuildingLook& look, const Place& place,
                              LevelOfDetail detail) noexcept {
    CITY_GRAMMAR_ASSERT(wall.mEavesM > 0.0, "a wall has a height");
    if (wall.mSide == EdgeSide::SharedWall || detail == LevelOfDetail::WallsAndRoofs) {
        return FacadeMesh{};
    }
    const bool atStreet = wall.mSide == EdgeSide::Street;
    const std::optional<std::size_t> rule =
        FindRule(kind, atStreet ? "StreetWall" : "CourtyardWall");
    if (!rule.has_value()) {
        return FacadeMesh{};
    }
    const WallFrame frame(wall);
    const ShapeSettings settings{.mDetail = detail,
                                 .mAtStreet = atStreet,
                                 .mLook = look,
                                 .mGroundFloorHeightM =
                                     NumberFact(facts, "building.ground_floor_height")};
    WallRules rules(evaluator, kind, facts, place, settings, atStreet);
    const Piece whole{.mLeftM = 0.0,
                      .mRightM = frame.LengthM(),
                      .mBottomM = 0.0,
                      .mTopM = wall.mEavesM,
                      .mKey = place.mPiece};
    if (std::optional<Error> error = rules.Run(*rule, whole)) {
        return Unexpected(std::move(*error));
    }
    return MeshOf(rules.Faces(), frame);
}

} // namespace CityGrammar::Detail
