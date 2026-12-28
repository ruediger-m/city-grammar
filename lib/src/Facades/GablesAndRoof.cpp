#include "Facades/GablesAndRoof.hpp"

#include "Basics/Assert.hpp"
#include "Buildings/BuildingMesh.hpp"
#include "Buildings/Gables.hpp"
#include "Facades/Facade.hpp"
#include "Facades/FacadeShapes.hpp"
#include "Facades/RoofSide.hpp"
#include "Facades/SurfaceRules.hpp"
#include "Facades/WallFrame.hpp"
#include "Geometry/Grid.hpp"
#include "Geometry/Int128.hpp"
#include "Roofs/RoofProfiles.hpp"
#include "Rules/BuildingLook.hpp"
#include "Rules/Colours.hpp"
#include "Rules/Evaluation.hpp"
#include "Rules/RuleFile.hpp"

#include <CityGrammar/Result.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

namespace CityGrammar::Detail {

namespace {

// The sizes of the Shapes of a roof, in metres.

// A dormer: its width as a share of its piece, its narrowest and widest; how far its front stands
// from the bottom of its piece, seen from above, on a mansard, on the street side of a roof steep
// to the street, and on any other roof; how high its front is up to its eaves on a mansard and on
// any other roof; how much higher its ridge lies; how far its roof sticks out; where its window
// lies; how much room it needs beside it; and how far its front and sides reach below the roof,
// where nobody sees them, so that no gap opens along its foot.
constexpr double kDormerWidthShare = 0.5;
constexpr double kNarrowestDormerM = 1.3;
constexpr double kWidestDormerM = 1.6;
constexpr double kDormerOnMansardM = 0.35;
constexpr double kDormerOnSteepStreetM = 0.6;
constexpr double kDormerOnRoofM = 1.2;
constexpr double kDormerFrontOnMansardM = 1.75;
constexpr double kDormerFrontM = 1.5;
constexpr double kDormerRidgeM = 0.45;
constexpr double kDormerOverhangM = 0.15;
constexpr double kDormerWindowSideM = 0.2;
constexpr double kDormerWindowBottomM = 0.3;
constexpr double kDormerWindowTopM = 0.12;
constexpr double kDormerRoomM = 0.3;
constexpr double kDormerFootM = 0.1;
// A chimney: its size along the eaves and across, how far its middle lies from the highest point
// of its side, how far it begins below the roof and ends above that point, and its slab.
constexpr double kChimneyAlongM = 0.7;
constexpr double kChimneyAcrossM = 0.45;
constexpr double kChimneyFromTopM = 0.7;
constexpr double kChimneyBelowM = 0.3;
constexpr double kChimneyAboveM = 0.8;
constexpr double kChimneySlabM = 0.12;
constexpr double kChimneySlabOutM = 0.06;
// Solar panels: one panel, the gaps between them, the room they keep from the edges of their side,
// and how far above the roof they lie.
constexpr double kPanelWidthM = 1.02;
constexpr double kPanelLengthM = 1.7;
constexpr double kPanelGapM = 0.08;
constexpr double kPanelRoomM = 0.5;
constexpr double kPanelAboveM = 0.07;

// Twice the area of the smallest triangle the mesh keeps, in square metres. Smaller ones, which
// cutting the timber framing off along a gable can leave, can't be seen, and `float` would turn
// them the wrong way.
constexpr double kLeastTwiceAreaSquareM = 1e-6;

// A flat face in a wall's frame, of three or more corners, counter-clockwise as seen from the way
// it looks, with its normal of unit length in that frame.
struct Face {
    std::size_t mColour = 0;
    WallPoint mNormal;
    std::vector<WallPoint> mCorners;
};

Face FaceOf(const WallFace& face, double outByM = 0.0) {
    Face made{.mColour = face.mColour, .mNormal = DirectionOf(face.mSide), .mCorners = {}};
    for (const WallPoint& corner : face.mCorners) {
        made.mCorners.push_back(
            {.mAlongM = corner.mAlongM, .mUpM = corner.mUpM, .mOutM = corner.mOutM + outByM});
    }
    return made;
}

// A face of `colour` with `corners`, which turns towards `towards`: its corners go round the other
// way when they don't. Its normal is Newell's, from all its corners.
Face Oriented(std::size_t colour, std::vector<WallPoint> corners, const WallPoint& towards) {
    WallPoint normal{.mAlongM = 0.0, .mUpM = 0.0, .mOutM = 0.0};
    for (std::size_t i = 0; i < corners.size(); ++i) {
        const WallPoint& a = corners[i];
        const WallPoint& b = corners[(i + 1) % corners.size()];
        normal.mAlongM += (a.mUpM - b.mUpM) * (a.mOutM + b.mOutM);
        normal.mUpM += (a.mOutM - b.mOutM) * (a.mAlongM + b.mAlongM);
        normal.mOutM += (a.mAlongM - b.mAlongM) * (a.mUpM + b.mUpM);
    }
    if ((normal.mAlongM * towards.mAlongM) + (normal.mUpM * towards.mUpM) +
            (normal.mOutM * towards.mOutM) <
        0.0) {
        std::ranges::reverse(corners);
        normal = {.mAlongM = -normal.mAlongM, .mUpM = -normal.mUpM, .mOutM = -normal.mOutM};
    }
    const double length = std::sqrt((normal.mAlongM * normal.mAlongM) +
                                    (normal.mUpM * normal.mUpM) + (normal.mOutM * normal.mOutM));
    if (length > 0.0) {
        normal = {.mAlongM = normal.mAlongM / length,
                  .mUpM = normal.mUpM / length,
                  .mOutM = normal.mOutM / length};
    }
    return {.mColour = colour, .mNormal = normal, .mCorners = std::move(corners)};
}

constexpr WallPoint kOut{.mAlongM = 0.0, .mUpM = 0.0, .mOutM = 1.0};
constexpr WallPoint kUp{.mAlongM = 0.0, .mUpM = 1.0, .mOutM = 0.0};
constexpr WallPoint kLeft{.mAlongM = -1.0, .mUpM = 0.0, .mOutM = 0.0};
constexpr WallPoint kRight{.mAlongM = 1.0, .mUpM = 0.0, .mOutM = 0.0};
constexpr WallPoint kIn{.mAlongM = 0.0, .mUpM = 0.0, .mOutM = -1.0};
constexpr WallPoint kDown{.mAlongM = 0.0, .mUpM = -1.0, .mOutM = 0.0};

// A point above a side of a roof: across along the eaves, `inM` from the wall inwards and `upM`
// above the ground, in its wall's frame.
WallPoint Above(double acrossM, double inM, double upM) noexcept {
    return {.mAlongM = acrossM, .mUpM = upM, .mOutM = -inM};
}

// Adds a box of `colour` that is `rect` seen from above, from `bottomM` to `topM`, with or without
// its bottom.
void AddBox(std::size_t colour, const FlatRect& rect, double bottomM, double topM, bool bottom,
            std::vector<Face>& faces) {
    const double nearM = rect.mMinY;
    const double farM = rect.mMaxY;
    const double leftM = rect.mMinX;
    const double rightM = rect.mMaxX;
    faces.push_back(Oriented(colour,
                             {Above(leftM, nearM, bottomM), Above(rightM, nearM, bottomM),
                              Above(rightM, nearM, topM), Above(leftM, nearM, topM)},
                             kOut));
    faces.push_back(Oriented(colour,
                             {Above(leftM, farM, bottomM), Above(rightM, farM, bottomM),
                              Above(rightM, farM, topM), Above(leftM, farM, topM)},
                             kIn));
    faces.push_back(Oriented(colour,
                             {Above(leftM, nearM, bottomM), Above(leftM, farM, bottomM),
                              Above(leftM, farM, topM), Above(leftM, nearM, topM)},
                             kLeft));
    faces.push_back(Oriented(colour,
                             {Above(rightM, nearM, bottomM), Above(rightM, farM, bottomM),
                              Above(rightM, farM, topM), Above(rightM, nearM, topM)},
                             kRight));
    faces.push_back(Oriented(colour,
                             {Above(leftM, nearM, topM), Above(rightM, nearM, topM),
                              Above(rightM, farM, topM), Above(leftM, farM, topM)},
                             kUp));
    if (bottom) {
        faces.push_back(Oriented(colour,
                                 {Above(leftM, nearM, bottomM), Above(rightM, nearM, bottomM),
                                  Above(rightM, farM, bottomM), Above(leftM, farM, bottomM)},
                                 kDown));
    }
}

// What a side of a roof needs to know about the building.
struct RoofSideSettings {
    LevelOfDetail mDetail = LevelOfDetail::Full;
    // Whether the side stands above an edge at the street.
    bool mAtStreet = false;
    // How far a dormer's front stands from the bottom of its piece, and how high it is.
    double mDormerSetBackM = kDormerOnRoofM;
    double mDormerFrontM = kDormerFrontM;
    // Whether solar panels may lie on it.
    bool mSouthern = false;
    // The height of the highest point of the roof, in metres.
    double mRidgeM = 0.0;
    BuildingLook mLook = {};
};

// The side of a roof above one edge that the rules are carried out on, making its dormers,
// chimneys and solar panels.
class RoofSurface final : public Surface {
public:
    RoofSurface(const FactValues& facts, const RoofSideSettings& settings, const RoofSide& side,
                std::vector<Face>& faces) noexcept
        : mFacts(facts), mSettings(settings), mSide(side), mFaces(faces) {}

    [[nodiscard]] FactValues FactsOf(const RulePiece& /*piece*/) const override { return mFacts; }

    void MakeShape(std::string_view shape, const RulePiece& piece) override {
        const FlatRect rect{.mMinX = piece.mLeftM,
                            .mMaxX = piece.mRightM,
                            .mMinY = piece.mBottomM,
                            .mMaxY = piece.mTopM};
        if (shape == "Dormer") {
            AddDormer(rect);
        } else if (shape == "Chimney") {
            AddChimney(rect);
        } else if (shape == "SolarPanels" && mSettings.mSouthern) {
            AddPanels(rect);
        }
    }

private:
    [[nodiscard]] bool Full() const noexcept { return mSettings.mDetail == LevelOfDetail::Full; }

    // A dormer in the middle of `piece`, or nothing when it doesn't fit.
    void AddDormer(const FlatRect& piece) {
        const double middleM = (piece.mMinX + piece.mMaxX) / 2.0;
        const double widthM = std::clamp(kDormerWidthShare * (piece.mMaxX - piece.mMinX),
                                         kNarrowestDormerM, kWidestDormerM);
        const double leftM = middleM - (widthM / 2.0);
        const double rightM = middleM + (widthM / 2.0);
        const double frontM = piece.mMinY + mSettings.mDormerSetBackM;
        const std::optional<double> footM = mSide.UpAt({.mX = middleM, .mY = frontM});
        if (!footM.has_value()) {
            return;
        }
        const double eavesM = *footM + mSettings.mDormerFrontM;
        const double ridgeM = eavesM + kDormerRidgeM;
        if (ridgeM > mSettings.mRidgeM) {
            return;
        }
        // Its ridge runs back level until it meets this side of the roof.
        const std::optional<double> backM = mSide.MeetAt(middleM, frontM, ridgeM);
        if (!backM.has_value()) {
            return;
        }
        // Its roof in the full level decides whether it fits, so that both levels have the same
        // dormers.
        const FlatRect made{.mMinX = leftM - kDormerOverhangM,
                            .mMaxX = rightM + kDormerOverhangM,
                            .mMinY = frontM - kDormerOverhangM,
                            .mMaxY = *backM};
        const FlatRect room{.mMinX = leftM - kDormerRoomM,
                            .mMaxX = rightM + kDormerRoomM,
                            .mMinY = frontM,
                            .mMaxY = *backM};
        if (!piece.Holds(made) || !mSide.All().Holds(made, 0.0) || !mSide.All().Holds(room, 0.0)) {
            return;
        }
        const BuildingLook& look = mSettings.mLook;
        const std::size_t roof = look.mRoofColour;
        const std::size_t walls = roof == ColourIndex("slate") ? roof : ColourIndex("white");
        const double bottomM = *footM - kDormerFootM;
        mFaces.push_back(Oriented(walls,
                                  {Above(leftM, frontM, bottomM), Above(rightM, frontM, bottomM),
                                   Above(rightM, frontM, eavesM), Above(middleM, frontM, ridgeM),
                                   Above(leftM, frontM, eavesM)},
                                  kOut));
        for (const double sideM : {leftM, rightM}) {
            mFaces.push_back(Oriented(walls,
                                      {Above(sideM, frontM, bottomM), Above(sideM, *backM, bottomM),
                                       Above(sideM, *backM, eavesM), Above(sideM, frontM, eavesM)},
                                      sideM == leftM ? kLeft : kRight));
        }
        // Its roof, from the ridge down to beyond its eaves, in the slope of the dormer's gable.
        const double overhangM = Full() ? kDormerOverhangM : 0.0;
        const double dropM = overhangM * kDormerRidgeM / (widthM / 2.0);
        const double roofFrontM = frontM - overhangM;
        for (const double sideM : {leftM - overhangM, rightM + overhangM}) {
            mFaces.push_back(Oriented(
                roof,
                {Above(sideM, roofFrontM, eavesM - dropM), Above(middleM, roofFrontM, ridgeM),
                 Above(middleM, *backM, ridgeM), Above(sideM, *backM, eavesM - dropM)},
                {.mAlongM = sideM < middleM ? -1.0 : 1.0, .mUpM = 1.0, .mOutM = 0.0}));
        }
        // Its window, in front of its front.
        const ShapeSettings window{.mDetail = mSettings.mDetail,
                                   .mAtStreet = mSettings.mAtStreet,
                                   .mLook = look,
                                   .mGroundFloorHeightM = 0.0};
        std::vector<WallFace> windowFaces;
        AddWindowAt(leftM + kDormerWindowSideM, rightM - kDormerWindowSideM,
                    *footM + kDormerWindowBottomM, eavesM - kDormerWindowTopM, window, windowFaces);
        for (const WallFace& face : windowFaces) {
            mFaces.push_back(FaceOf(face, -frontM));
        }
    }

    // A chimney in the middle of `piece`, or nothing when it doesn't fit.
    void AddChimney(const FlatRect& piece) {
        const double middleM = (piece.mMinX + piece.mMaxX) / 2.0;
        const std::optional<SidePoint> top = mSide.FurthestAt(middleM);
        if (!top.has_value()) {
            return;
        }
        const double halfAcrossM = kChimneyAcrossM / 2.0;
        const double centreM = std::min(top->mInM - kChimneyFromTopM, piece.mMaxY - halfAcrossM);
        const FlatRect box{.mMinX = middleM - (kChimneyAlongM / 2.0),
                           .mMaxX = middleM + (kChimneyAlongM / 2.0),
                           .mMinY = centreM - halfAcrossM,
                           .mMaxY = centreM + halfAcrossM};
        // The box decides whether it fits, so that it stands in the same place in both levels.
        if (!piece.Holds(box) || !mSide.All().Holds(box, 0.0)) {
            return;
        }
        double lowestM = top->mUpM;
        for (const FlatPoint& corner : box.Corners()) {
            const std::optional<double> upM = mSide.UpAt(corner);
            if (!upM.has_value()) {
                return;
            }
            lowestM = std::min(lowestM, *upM);
        }
        const double topM = top->mUpM + kChimneyAboveM;
        AddBox(ColourIndex("chimney"), box, lowestM - kChimneyBelowM, topM, false, mFaces);
        if (Full()) {
            AddBox(ColourIndex("plinth"), box.Grown(kChimneySlabOutM), topM, topM + kChimneySlabM,
                   true, mFaces);
        }
    }

    // As many rows and columns of solar panels as fit in the middle of `piece`, or nothing. They
    // lie on the lower slope of the side, or on the upper one when the piece lies on it alone.
    void AddPanels(const FlatRect& piece) {
        const bool upper = mSide.Upper().mPlane.has_value() &&
                           piece.mMinY >= mSide.Lower().mToM - GuToMetres(kFacadeRoundingGu);
        const SlopeBand& band = upper ? mSide.Upper() : mSide.Lower();
        const std::optional<Plane>& plane = band.mPlane;
        if (!plane.has_value()) {
            return;
        }
        // Along the slope, `in` grows by this much for each metre seen from above.
        const double scale = std::sqrt(1.0 + (plane->mRiseIn * plane->mRiseIn));
        const FlatRings slope = band.mRings.Scaled(scale);
        const FlatRings all = mSide.All().Scaled(scale);
        const FlatRect scaled{.mMinX = piece.mMinX,
                              .mMaxX = piece.mMaxX,
                              .mMinY = std::max(piece.mMinY, band.mFromM) * scale,
                              .mMaxY = std::min(piece.mMaxY, band.mToM) * scale};
        if (!(scaled.mMaxY > scaled.mMinY)) {
            return;
        }
        const double middleX = (scaled.mMinX + scaled.mMaxX) / 2.0;
        const double middleY = (scaled.mMinY + scaled.mMaxY) / 2.0;
        // Too short by rounding only, a piece gets no panel less.
        const auto most = [](double lengthM, double panelM) {
            return static_cast<std::size_t>(
                std::floor((lengthM + kLimitRoundingM + kPanelGapM) / (panelM + kPanelGapM)));
        };
        const std::size_t mostRows = most(scaled.mMaxY - scaled.mMinY, kPanelLengthM);
        const std::size_t mostColumns = most(scaled.mMaxX - scaled.mMinX, kPanelWidthM);
        std::optional<FlatRect> best;
        std::size_t bestCount = 0;
        std::size_t bestColumns = 0;
        for (std::size_t rows = 1; rows <= mostRows; ++rows) {
            for (std::size_t columns = mostColumns; columns >= 1 && rows * columns > bestCount;
                 --columns) {
                const double widthM =
                    (static_cast<double>(columns) * (kPanelWidthM + kPanelGapM)) - kPanelGapM;
                const double lengthM =
                    (static_cast<double>(rows) * (kPanelLengthM + kPanelGapM)) - kPanelGapM;
                const FlatRect panels{.mMinX = middleX - (widthM / 2.0),
                                      .mMaxX = middleX + (widthM / 2.0),
                                      .mMinY = middleY - (lengthM / 2.0),
                                      .mMaxY = middleY + (lengthM / 2.0)};
                if (scaled.Holds(panels) && slope.Holds(panels, 0.0) &&
                    all.Holds(panels, kPanelRoomM)) {
                    best = panels;
                    bestCount = rows * columns;
                    bestColumns = columns;
                    break;
                }
            }
        }
        if (!best.has_value()) {
            return;
        }
        const std::size_t solar = ColourIndex("solar");
        const auto add = [&](double leftM, double rightM, double nearM, double farM) {
            const double nearInM = nearM / scale;
            const double farInM = farM / scale;
            const auto at = [&](double acrossM, double inM) {
                return Above(acrossM, inM, plane->UpAt({.mX = acrossM, .mY = inM}) + kPanelAboveM);
            };
            mFaces.push_back(Oriented(
                solar,
                {at(leftM, nearInM), at(rightM, nearInM), at(rightM, farInM), at(leftM, farInM)},
                kUp));
        };
        if (!Full()) {
            add(best->mMinX, best->mMaxX, best->mMinY, best->mMaxY);
            return;
        }
        const std::size_t rows = bestCount / bestColumns;
        for (std::size_t row = 0; row < rows; ++row) {
            const double nearM =
                best->mMinY + (static_cast<double>(row) * (kPanelLengthM + kPanelGapM));
            for (std::size_t column = 0; column < bestColumns; ++column) {
                const double leftM =
                    best->mMinX + (static_cast<double>(column) * (kPanelWidthM + kPanelGapM));
                add(leftM, leftM + kPanelWidthM, nearM, nearM + kPanelLengthM);
            }
        }
    }

    const FactValues& mFacts;
    const RoofSideSettings& mSettings;
    const RoofSide& mSide;
    std::vector<Face>& mFaces;
};

// The gable above one edge that the rules are carried out on, making the Shapes of a wall that lie
// inside it.
class GableSurface final : public Surface {
public:
    GableSurface(const FactValues& facts, const ShapeSettings& settings, std::size_t topStorey,
                 const FlatRings& gable, std::span<const std::array<FlatPoint, 3>> triangles,
                 std::vector<Face>& faces) noexcept
        : mFacts(facts), mSettings(settings), mTopStorey(topStorey), mGable(gable),
          mTriangles(triangles), mFaces(faces) {}

    [[nodiscard]] FactValues FactsOf(const RulePiece& /*piece*/) const override { return mFacts; }

    void MakeShape(std::string_view shape, const RulePiece& piece) override {
        const ShapePiece shapePiece{.mLeftM = piece.mLeftM,
                                    .mRightM = piece.mRightM,
                                    .mBottomM = piece.mBottomM,
                                    .mTopM = piece.mTopM,
                                    .mFloorM = piece.mBottomM,
                                    .mStorey = mTopStorey};
        std::vector<WallFace> made;
        AddShape(shape, shapePiece, mSettings, made);
        const bool timber = shape == "TimberWall" || shape == "TimberWindow";
        const std::size_t timberColour = ColourIndex("timber");
        // Its faces in the full level decide whether it fits, so that both levels have the same
        // Shapes.
        std::vector<WallFace> full;
        if (mSettings.mDetail != LevelOfDetail::Full) {
            ShapeSettings settings = mSettings;
            settings.mDetail = LevelOfDetail::Full;
            AddShape(shape, shapePiece, settings, full);
        }
        std::optional<FlatRect> box;
        for (const WallFace& face : full.empty() ? made : full) {
            if (timber && face.mColour == timberColour) {
                continue;
            }
            for (const WallPoint& corner : face.mCorners) {
                const FlatPoint point{.mX = corner.mAlongM, .mY = corner.mUpM};
                box = box.has_value() ? box->With(point) : FlatRect::Of(point);
            }
        }
        const bool fits = box.has_value() && mGable.Holds(*box, kGableMarginM);
        for (const WallFace& face : made) {
            if (timber && face.mColour == timberColour) {
                AddCutOff(face);
            } else if (fits) {
                mFaces.push_back(FaceOf(face));
            }
        }
    }

private:
    // Adds what of `face`, a front face, lies inside the gable.
    void AddCutOff(const WallFace& face) {
        std::vector<FlatPoint> ring;
        for (const WallPoint& corner : face.mCorners) {
            ring.push_back({.mX = corner.mAlongM, .mY = corner.mUpM});
        }
        const double outM = face.mCorners[0].mOutM;
        for (const std::array<FlatPoint, 3>& triangle : mTriangles) {
            const std::vector<FlatPoint> inside = CutToTriangle(ring, triangle);
            if (inside.size() < 3) {
                continue;
            }
            Face cut{.mColour = face.mColour, .mNormal = DirectionOf(face.mSide), .mCorners = {}};
            for (const FlatPoint& point : inside) {
                cut.mCorners.push_back({.mAlongM = point.mX, .mUpM = point.mY, .mOutM = outM});
            }
            mFaces.push_back(std::move(cut));
        }
    }

    const FactValues& mFacts;
    const ShapeSettings& mSettings;
    std::size_t mTopStorey;
    const FlatRings& mGable;
    std::span<const std::array<FlatPoint, 3>> mTriangles;
    std::vector<Face>& mFaces;
};

// A face of the mesh: its positions and normal.
struct MeshFace {
    std::size_t mColour = 0;
    std::vector<std::array<float, 3>> mPositions;
    std::array<float, 3> mNormal{};
};

MeshFace MeshFaceOf(const Face& face, const WallFrame& frame) {
    MeshFace made{.mColour = face.mColour, .mPositions = {}, .mNormal = {}};
    for (const WallPoint& corner : face.mCorners) {
        const std::array<float, 3> position = frame.PositionOf(corner);
        if (made.mPositions.empty() || made.mPositions.back() != position) {
            made.mPositions.push_back(position);
        }
    }
    while (made.mPositions.size() > 1 && made.mPositions.back() == made.mPositions.front()) {
        made.mPositions.pop_back();
    }
    const std::array<double, 3> normal = frame.DirectionOf(face.mNormal);
    const double length =
        std::sqrt((normal[0] * normal[0]) + (normal[1] * normal[1]) + (normal[2] * normal[2]));
    for (std::size_t axis = 0; axis < 3; ++axis) {
        made.mNormal[axis] = static_cast<float>(length > 0.0 ? normal[axis] / length : 0.0);
    }
    return made;
}

// Twice the area of the triangle `a`, `b`, `c` of a mesh, in square metres.
double TwiceArea(const std::array<float, 3>& a, const std::array<float, 3>& b,
                 const std::array<float, 3>& c) noexcept {
    std::array<double, 3> ab{};
    std::array<double, 3> ac{};
    for (std::size_t axis = 0; axis < 3; ++axis) {
        ab[axis] = static_cast<double>(b[axis]) - static_cast<double>(a[axis]);
        ac[axis] = static_cast<double>(c[axis]) - static_cast<double>(a[axis]);
    }
    const double x = (ab[1] * ac[2]) - (ab[2] * ac[1]);
    const double y = (ab[2] * ac[0]) - (ab[0] * ac[2]);
    const double z = (ab[0] * ac[1]) - (ab[1] * ac[0]);
    return std::sqrt((x * x) + (y * y) + (z * z));
}

// The mesh of `faces`, each convex, joined by colour in the order of Colours(), and in their own
// order within a colour. A face is cut into a fan of triangles, without those that are too small.
FacadeMesh MeshOf(std::vector<MeshFace>& faces) {
    std::ranges::stable_sort(faces, {}, &MeshFace::mColour);
    FacadeMesh mesh;
    for (const MeshFace& face : faces) {
        std::vector<std::array<std::uint32_t, 3>> triangles;
        const auto first = static_cast<std::uint32_t>(mesh.mPoints.size());
        for (std::size_t i = 1; i + 1 < face.mPositions.size(); ++i) {
            if (TwiceArea(face.mPositions[0], face.mPositions[i], face.mPositions[i + 1]) >=
                kLeastTwiceAreaSquareM) {
                triangles.push_back({first, first + static_cast<std::uint32_t>(i),
                                     first + static_cast<std::uint32_t>(i + 1)});
            }
        }
        if (triangles.empty()) {
            continue;
        }
        if (mesh.mParts.empty() || mesh.mParts.back().mColour != face.mColour) {
            mesh.mParts.push_back(FacadePart{.mColour = face.mColour,
                                             .mFirstPoint = mesh.mPoints.size(),
                                             .mFirstTriangle = mesh.mTriangles.size()});
        }
        for (const std::array<float, 3>& position : face.mPositions) {
            mesh.mPoints.push_back(MeshPoint{.mPosition = position, .mNormal = face.mNormal});
        }
        mesh.mTriangles.insert(mesh.mTriangles.end(), triangles.begin(), triangles.end());
        FacadePart& part = mesh.mParts.back();
        part.mPointCount += face.mPositions.size();
        part.mTriangleCount += triangles.size();
    }
    return mesh;
}

// The points of the piece `piece` of `mesh` in `frame`, as `flat` gives them.
template <class Flat>
std::vector<FlatPoint> RingOf(const BuildingMesh& mesh, const MeshPiece& piece,
                              const WallFrame& frame, const Flat& flat) {
    std::vector<FlatPoint> ring;
    for (std::size_t p = piece.mFirstPoint; p < piece.mFirstPoint + piece.mPointCount; ++p) {
        ring.push_back(flat(frame.PointOf(mesh.mPoints[p].mPosition)));
    }
    return ring;
}

// The side of the roof above edge `edge`, from the slopes of `mesh` there, in `frame`. Empty when
// it has none.
RoofSide SideOf(const BuildingMesh& mesh, std::size_t edge, const WallFrame& frame) {
    RoofSide side;
    for (const MeshPiece& piece : mesh.mPieces) {
        if (piece.mEdge != edge ||
            (piece.mKind != PieceKind::FirstSlope && piece.mKind != PieceKind::SecondSlope)) {
            continue;
        }
        std::vector<SidePoint> points;
        for (std::size_t p = piece.mFirstPoint; p < piece.mFirstPoint + piece.mPointCount; ++p) {
            const WallPoint point = frame.PointOf(mesh.mPoints[p].mPosition);
            points.push_back({.mAcrossM = point.mAlongM, .mInM = -point.mOutM, .mUpM = point.mUpM});
        }
        side.Add(points, piece.mKind == PieceKind::FirstSlope);
    }
    side.Finish();
    return side;
}

// Whether edge `a` faces further south than edge `b`, exactly from the grid: whether its outward
// normal's north part is smaller. That part is minus the edge's east part over its length.
bool FacesFurtherSouth(const GridVector& a, const GridVector& b) noexcept {
    const auto sign = [](std::int64_t value) {
        return value > 0 ? 1 : (value < 0 ? -1 : 0);
    };
    if (sign(a.mEast) != sign(b.mEast)) {
        return sign(a.mEast) > sign(b.mEast);
    }
    const std::int64_t aSquared = (a.mEast * a.mEast) + (a.mNorth * a.mNorth);
    const std::int64_t bSquared = (b.mEast * b.mEast) + (b.mNorth * b.mNorth);
    const Int128 aPart = Multiply(a.mEast * a.mEast, bSquared);
    const Int128 bPart = Multiply(b.mEast * b.mEast, aSquared);
    return sign(a.mEast) >= 0 ? aPart > bPart : aPart < bPart;
}

// The height of the highest point of `mesh` above its walls, or `eavesM` when it has none.
double RidgeOf(const BuildingMesh& mesh, double eavesM) noexcept {
    double ridgeM = eavesM;
    for (const MeshPiece& piece : mesh.mPieces) {
        if (piece.mKind != PieceKind::WallBelowEaves) {
            for (std::size_t p = piece.mFirstPoint; p < piece.mFirstPoint + piece.mPointCount;
                 ++p) {
                ridgeM = std::max(ridgeM, static_cast<double>(mesh.mPoints[p].mPosition[1]));
            }
        }
    }
    return ridgeM;
}

// The edge of `outline` whose side of the roof faces furthest south, of those with a slope in
// `mesh` and without a shared wall: the first of several that face the same way. None when no side
// has a slope.
std::optional<std::size_t> SouthernEdge(const Ring& outline, std::span<const EdgeSide> sides,
                                        const BuildingMesh& mesh) {
    std::optional<std::size_t> southern;
    for (std::size_t edge = 0; edge < outline.size(); ++edge) {
        const bool sloping = std::ranges::any_of(mesh.mPieces, [&](const MeshPiece& piece) {
            return piece.mEdge == edge &&
                   (piece.mKind == PieceKind::FirstSlope || piece.mKind == PieceKind::SecondSlope);
        });
        if (sloping && sides[edge] != EdgeSide::SharedWall &&
            (!southern.has_value() ||
             FacesFurtherSouth(EdgeOf(outline, edge), EdgeOf(outline, *southern)))) {
            southern = edge;
        }
    }
    return southern;
}

// The gable above one edge, seen from the front with x along and y up: its pieces as flat rings,
// their triangles, and its highest point.
struct Gable {
    FlatRings mRings;
    std::vector<std::array<FlatPoint, 3>> mTriangles;
    double mTopM = 0.0;
};

// The gable above edge `edge`, from the walls above the eaves of `mesh` there, in `frame`. Its top
// is `eavesM` when it has none.
Gable GableOf(const BuildingMesh& mesh, std::size_t edge, const WallFrame& frame, double eavesM) {
    Gable gable{.mRings = {}, .mTriangles = {}, .mTopM = eavesM};
    const auto alongAndUp = [](const WallPoint& point) {
        return FlatPoint{.mX = point.mAlongM, .mY = point.mUpM};
    };
    for (const MeshPiece& piece : mesh.mPieces) {
        if (piece.mEdge != edge || piece.mKind != PieceKind::WallAboveEaves) {
            continue;
        }
        const std::vector<FlatPoint> ring = RingOf(mesh, piece, frame, alongAndUp);
        for (const FlatPoint& point : ring) {
            gable.mTopM = std::max(gable.mTopM, point.mY);
        }
        gable.mRings.Add(ring);
        for (std::size_t t = piece.mFirstTriangle; t < piece.mFirstTriangle + piece.mTriangleCount;
             ++t) {
            std::array<FlatPoint, 3> triangle{};
            for (std::size_t k = 0; k < 3; ++k) {
                triangle[k] =
                    alongAndUp(frame.PointOf(mesh.mPoints[mesh.mTriangles[t][k]].mPosition));
            }
            gable.mTriangles.push_back(triangle);
        }
    }
    gable.mRings.Finish();
    return gable;
}

} // namespace

Result<FacadeMesh> MakeGablesAndRoof(const Building& building, const BuildingMesh& mesh,
                                     Evaluator& evaluator, const DistrictKind& kind,
                                     const FactValues& facts, const BuildingLook& look,
                                     const Place& place, LevelOfDetail detail) noexcept {
    if (detail == LevelOfDetail::WallsAndRoofs || mesh.mRoof == RoofKind::Flat) {
        return FacadeMesh{};
    }
    const std::optional<std::size_t> gableRule = FindRule(kind, "Gable");
    const std::optional<std::size_t> streetRule = FindRule(kind, "StreetRoof");
    const std::optional<std::size_t> courtyardRule = FindRule(kind, "CourtyardRoof");
    if (!gableRule.has_value() && !streetRule.has_value() && !courtyardRule.has_value()) {
        return FacadeMesh{};
    }
    const Ring& outline = building.mOutline;
    const std::vector<EdgeSide> sides = SidesAlongLines(outline, building.mSides);
    const double ridgeM = RidgeOf(mesh, building.mEavesM);
    const std::optional<std::size_t> southern = SouthernEdge(outline, sides, mesh);

    FactValues surfaceFacts = facts;
    const std::size_t topStorey = StoreyCountOf(facts);
    surfaceFacts.Set("storey.number", static_cast<double>(topStorey));
    surfaceFacts.Set("storey.top", true);
    std::vector<MeshFace> meshFaces;
    for (std::size_t edge = 0; edge < outline.size(); ++edge) {
        if (sides[edge] == EdgeSide::SharedWall) {
            continue;
        }
        const bool atStreet = sides[edge] == EdgeSide::Street;
        surfaceFacts.Set("wall.faces", std::string(atStreet ? "street" : "courtyard"));
        const WallFrame frame(outline[edge], outline[(edge + 1) % outline.size()], building.mZero);
        std::vector<Face> faces;

        // The gable.
        const Gable gable = GableOf(mesh, edge, frame, building.mEavesM);
        if (gableRule.has_value() && gable.mTopM > building.mEavesM) {
            const ShapeSettings settings{.mDetail = detail,
                                         .mAtStreet = atStreet,
                                         .mLook = look,
                                         .mGroundFloorHeightM =
                                             NumberFact(facts, "building.ground_floor_height")};
            GableSurface surface(surfaceFacts, settings, topStorey, gable.mRings, gable.mTriangles,
                                 faces);
            const RulePiece whole{.mLeftM = 0.0,
                                  .mRightM = frame.LengthM(),
                                  .mBottomM = building.mEavesM,
                                  .mTopM = gable.mTopM,
                                  .mKey = KeyOfGable(place.mPiece, edge)};
            if (std::optional<Error> error =
                    CarryOutRules(*gableRule, whole, "gable", evaluator, kind, place, surface)) {
                return Unexpected(std::move(*error));
            }
        }

        // The side of the roof.
        const std::optional<std::size_t>& roofRule = atStreet ? streetRule : courtyardRule;
        const RoofSide side = SideOf(mesh, edge, frame);
        if (roofRule.has_value() && side.DepthM() > 0.0) {
            const bool mansard = mesh.mRoof == RoofKind::Mansard;
            const bool steepStreet = mesh.mRoof == RoofKind::SteepToStreet && atStreet;
            const RoofSideSettings settings{.mDetail = detail,
                                            .mAtStreet = atStreet,
                                            .mDormerSetBackM = mansard       ? kDormerOnMansardM
                                                               : steepStreet ? kDormerOnSteepStreetM
                                                                             : kDormerOnRoofM,
                                            .mDormerFrontM =
                                                mansard ? kDormerFrontOnMansardM : kDormerFrontM,
                                            .mSouthern = southern == edge,
                                            .mRidgeM = ridgeM,
                                            .mLook = look};
            RoofSurface surface(surfaceFacts, settings, side, faces);
            const RulePiece whole{.mLeftM = 0.0,
                                  .mRightM = frame.LengthM(),
                                  .mBottomM = 0.0,
                                  .mTopM = side.DepthM(),
                                  .mKey = KeyOfRoofSide(place.mPiece, edge)};
            if (std::optional<Error> error = CarryOutRules(*roofRule, whole, "side of a roof",
                                                           evaluator, kind, place, surface)) {
                return Unexpected(std::move(*error));
            }
        }
        for (const Face& face : faces) {
            meshFaces.push_back(MeshFaceOf(face, frame));
        }
    }
    return MeshOf(meshFaces);
}

} // namespace CityGrammar::Detail
