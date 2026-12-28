#include "Facades/FacadeShapes.hpp"

#include "Basics/Assert.hpp"
#include "Facades/Facade.hpp"
#include "Rules/Colours.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <optional>
#include <string_view>
#include <vector>

namespace CityGrammar::Detail {

namespace {

// The sizes of the parts of the Shapes, in metres.

// A window: how much larger its frame is, how much smaller its panes, the gaps between them, and
// where a tall one is cut again.
constexpr double kWindowFrameM = 0.07;
constexpr double kPaneInsetM = 0.09;
constexpr double kPaneGapM = 0.07;
constexpr double kTallWindowM = 1.7;
constexpr double kTallCutShare = 0.7;
constexpr double kTallCutGapM = 0.08;
constexpr double kNarrowWindowM = 1.7;
// How much of its piece's width a window or door leaves free, the narrowest one, and how far a
// window keeps from the top and bottom of its piece.
constexpr double kFreeWidthM = 0.35;
constexpr double kLeastOpeningWidthM = 0.45;
constexpr double kWindowMarginM = 0.1;
// Shutters: how far from the window.
constexpr double kShutterGapM = 0.05;
// Timber framing: half a post, the beams at the bottom and top, the rail and the brace.
constexpr double kHalfPostM = 0.085;
constexpr double kBottomBeamM = 0.22;
constexpr double kTopBeamM = 0.18;
constexpr double kRailM = 0.13;
constexpr double kBraceM = 0.15;
// A door: how much larger its frame is, its widest, where it starts and ends, its height as a
// share of the ground floor, its lowest, and the share of glass at its top.
constexpr double kDoorFrameM = 0.14;
constexpr double kWidestDoorM = 1.6;
constexpr double kWidestGatewayM = 3.2;
constexpr double kDoorStartM = 0.05;
constexpr double kDoorShare = 0.75;
constexpr double kDoorTopMarginM = 0.2;
constexpr double kLowestDoorM = 1.8;
constexpr double kDoorGlassShare = 0.22;
// Shops: the frame's margins, the widest pane, the gaps, and the smallest shop window.
constexpr double kShopSideM = 0.25;
constexpr double kShopBottomM = 0.3;
constexpr double kShopTopM = 0.4;
constexpr double kWidestShopPaneM = 2.8;
constexpr double kShopPaneGapM = 0.1;
constexpr double kLeastShopM = 1.0;
// A balcony: its window above the floor, its widest, the slab and the railing.
constexpr double kBalconyWindowM = 0.1;
constexpr double kWidestBalconyM = 3.2;
constexpr double kSlabDepthM = 1.5;
constexpr double kSlabThicknessM = 0.2;
constexpr double kRailingBottomM = 0.12;
constexpr double kRailingTopM = 1.05;
constexpr double kRailingThicknessM = 0.06;
// How far a cornice sticks out at most, and a band.
constexpr double kWidestCorniceM = 0.6;
constexpr double kBandM = 0.14;

// A rectangle on the wall, in metres.
struct Rect {
    double mLeftM = 0.0;
    double mRightM = 0.0;
    double mBottomM = 0.0;
    double mTopM = 0.0;

    [[nodiscard]] double WidthM() const noexcept { return mRightM - mLeftM; }
    [[nodiscard]] double HeightM() const noexcept { return mTopM - mBottomM; }
    [[nodiscard]] Rect Grown(double byM) const noexcept {
        return {mLeftM - byM, mRightM + byM, mBottomM - byM, mTopM + byM};
    }
};

// Whether `valueM` is at least `limitM`, both in metres, when up to kLimitRoundingM missing doesn't
// count.
bool Reaches(double valueM, double limitM) noexcept {
    return limitM - valueM <= kLimitRoundingM;
}

// The colours of the parts of buildings that the Shapes use, as indices in Colours().
struct PartColours {
    std::size_t mGlass = ColourIndex("glass");
    std::size_t mWhiteFrame = ColourIndex("white_frame");
    std::size_t mDarkFrame = ColourIndex("dark_frame");
    std::size_t mShutter = ColourIndex("shutter");
    std::size_t mTimber = ColourIndex("timber");
    std::size_t mLightTrim = ColourIndex("light_trim");
    std::size_t mDoor = ColourIndex("door");
    std::size_t mConcrete = ColourIndex("concrete");
    std::size_t mRailing = ColourIndex("railing");
};

// Looked up once, since every Shape needs them.
const PartColours& PartColoursOf() noexcept {
    static const PartColours sColours;
    return sColours;
}

// Makes the faces of one wall's Shapes.
class ShapeMaker {
public:
    ShapeMaker(const ShapeSettings& settings, std::vector<WallFace>& faces) noexcept
        : mSettings(settings), mFaces(faces) {}

    void Make(std::string_view shape, const ShapePiece& piece) {
        if (shape == "Window") {
            if (const std::optional<Rect> window = WindowIn(piece)) {
                AddWindow(*window);
            }
        } else if (shape == "ShutteredWindow") {
            if (const std::optional<Rect> window = WindowIn(piece)) {
                AddWindow(*window);
                AddShutters(*window, piece);
            }
        } else if (shape == "TimberWall") {
            AddTimber(piece, std::nullopt, true);
        } else if (shape == "TimberWindow") {
            AddTimber(piece, WindowIn(piece), false);
        } else if (shape == "Door") {
            AddDoor(piece, kWidestDoorM, false);
        } else if (shape == "Gateway") {
            AddDoor(piece, kWidestGatewayM, true);
        } else if (shape == "Shops") {
            AddShops(piece);
        } else if (shape == "Balcony") {
            AddBalcony(piece);
        } else if (shape == "Cornice") {
            const double heightM = piece.mTopM - piece.mBottomM;
            AddBox(mColours.mLightTrim, PieceRect(piece), 0.0, std::min(heightM, kWidestCorniceM));
        } else if (shape == "Band") {
            AddBox(mColours.mLightTrim, PieceRect(piece), 0.0, kBandM);
        }
        // Plain, the Shapes of a roof, and those of Placement give nothing on a wall.
    }

    void MakeWindow(const Rect& window) { AddWindow(window); }

private:
    [[nodiscard]] bool Full() const noexcept { return mSettings.mDetail == LevelOfDetail::Full; }

    static Rect PieceRect(const ShapePiece& piece) noexcept {
        return {piece.mLeftM, piece.mRightM, piece.mBottomM, piece.mTopM};
    }

    // Whether a rectangle is large enough to be a face.
    static bool HasArea(const Rect& rect) noexcept {
        return rect.WidthM() >= kLeastFaceSideM && rect.HeightM() >= kLeastFaceSideM;
    }

    // A face of `colour` that looks out, `outM` in front of the wall.
    void AddFront(std::size_t colour, const Rect& rect, double outM) {
        if (!HasArea(rect)) {
            return;
        }
        mFaces.push_back(WallFace{.mColour = colour,
                                  .mSide = FaceSide::Front,
                                  .mCorners = {WallPoint{rect.mLeftM, rect.mBottomM, outM},
                                               WallPoint{rect.mRightM, rect.mBottomM, outM},
                                               WallPoint{rect.mRightM, rect.mTopM, outM},
                                               WallPoint{rect.mLeftM, rect.mTopM, outM}}});
    }

    // A box of `colour` over `rect`, from `backM` to `frontM` in front of the wall: a front, a
    // top, a bottom and two sides, and no back.
    void AddBox(std::size_t colour, const Rect& rect, double backM, double frontM) {
        if (!HasArea(rect) || frontM - backM < kLeastFaceSideM) {
            return;
        }
        const double leftM = rect.mLeftM;
        const double rightM = rect.mRightM;
        const double bottomM = rect.mBottomM;
        const double topM = rect.mTopM;
        AddFront(colour, rect, frontM);
        mFaces.push_back(WallFace{
            .mColour = colour,
            .mSide = FaceSide::Top,
            .mCorners = {WallPoint{leftM, topM, backM}, WallPoint{leftM, topM, frontM},
                         WallPoint{rightM, topM, frontM}, WallPoint{rightM, topM, backM}}});
        mFaces.push_back(WallFace{
            .mColour = colour,
            .mSide = FaceSide::Bottom,
            .mCorners = {WallPoint{leftM, bottomM, backM}, WallPoint{rightM, bottomM, backM},
                         WallPoint{rightM, bottomM, frontM}, WallPoint{leftM, bottomM, frontM}}});
        mFaces.push_back(WallFace{
            .mColour = colour,
            .mSide = FaceSide::Left,
            .mCorners = {WallPoint{leftM, bottomM, backM}, WallPoint{leftM, bottomM, frontM},
                         WallPoint{leftM, topM, frontM}, WallPoint{leftM, topM, backM}}});
        mFaces.push_back(WallFace{
            .mColour = colour,
            .mSide = FaceSide::Right,
            .mCorners = {WallPoint{rightM, bottomM, backM}, WallPoint{rightM, topM, backM},
                         WallPoint{rightM, topM, frontM}, WallPoint{rightM, bottomM, frontM}}});
    }

    // The window of a `Window` in `piece`, or none when it is too small: as wide as the building's
    // windows, but leaving kFreeWidthM of the piece free, in the middle, with its sill above the
    // floor, moved down when it comes nearer than kWindowMarginM to the top.
    [[nodiscard]] std::optional<Rect> WindowIn(const ShapePiece& piece) const noexcept {
        const double widthM =
            std::min(mSettings.mLook.mWindowWidthM, (piece.mRightM - piece.mLeftM) - kFreeWidthM);
        if (!Reaches(widthM, kLeastOpeningWidthM)) {
            return std::nullopt;
        }
        const double middleM = (piece.mLeftM + piece.mRightM) / 2.0;
        const double heightM = mSettings.mLook.mWindowHeightM;
        double bottomM = piece.mFloorM + mSettings.mLook.mWindowSillM;
        bottomM = std::min(bottomM, piece.mTopM - kWindowMarginM - heightM);
        if (!Reaches(bottomM, piece.mBottomM + kWindowMarginM)) {
            return std::nullopt;
        }
        return Rect{middleM - (widthM / 2.0), middleM + (widthM / 2.0), bottomM, bottomM + heightM};
    }

    // The frame and panes of a window over `window`.
    void AddWindow(const Rect& window) {
        const std::size_t frame = mSettings.mLook.mFrameColour;
        const Rect panes = window.Grown(-kPaneInsetM);
        if (!Full()) {
            if (mSettings.mAtStreet) {
                AddFront(frame, window.Grown(kWindowFrameM), kFrameOutM);
            }
            AddFront(mColours.mGlass, panes, kPaneOutM);
            return;
        }
        AddFront(frame, window.Grown(kWindowFrameM), kFrameOutM);
        if (frame == mColours.mDarkFrame && !Reaches(window.WidthM(), kNarrowWindowM)) {
            AddFront(mColours.mGlass, panes, kPaneOutM);
            return;
        }
        const double middleM = (window.mLeftM + window.mRightM) / 2.0;
        const std::array<std::array<double, 2>, 2> columns = {
            {{panes.mLeftM, middleM - (kPaneGapM / 2.0)},
             {middleM + (kPaneGapM / 2.0), panes.mRightM}}};
        const bool tall = frame == mColours.mWhiteFrame && !Reaches(kTallWindowM, window.HeightM());
        const double cutM = window.mBottomM + (kTallCutShare * window.HeightM());
        for (const auto& [leftM, rightM] : columns) {
            if (tall) {
                AddFront(mColours.mGlass,
                         {leftM, rightM, panes.mBottomM, cutM - (kTallCutGapM / 2.0)}, kPaneOutM);
                AddFront(mColours.mGlass, {leftM, rightM, cutM + (kTallCutGapM / 2.0), panes.mTopM},
                         kPaneOutM);
            } else {
                AddFront(mColours.mGlass, {leftM, rightM, panes.mBottomM, panes.mTopM}, kPaneOutM);
            }
        }
    }

    // A shutter on each side of `window`, kShutterGapM away, as high as it and half as wide, when
    // they fit in `piece`.
    void AddShutters(const Rect& window, const ShapePiece& piece) {
        const double widthM = window.WidthM() / 2.0;
        // The window stands in the middle of its piece, so both shutters fit or neither does.
        if (!Reaches(piece.mRightM - piece.mLeftM,
                     window.WidthM() + (2.0 * (kShutterGapM + widthM)))) {
            return;
        }
        const double leftM = window.mLeftM - kShutterGapM - widthM;
        const double rightM = window.mRightM + kShutterGapM + widthM;
        AddFront(mColours.mShutter,
                 {leftM, window.mLeftM - kShutterGapM, window.mBottomM, window.mTopM}, kPaneOutM);
        AddFront(mColours.mShutter,
                 {window.mRightM + kShutterGapM, rightM, window.mBottomM, window.mTopM}, kPaneOutM);
    }

    // Timber framing over `piece`: half a post at each side, a beam at the bottom and the top, a
    // rail at the height of the sill, which stops at `window`, and with `brace` a brace from the
    // bottom left to the top right. Nothing when the posts and beams leave no room between them.
    void AddTimber(const ShapePiece& piece, const std::optional<Rect>& window, bool brace) {
        const double innerLeftM = piece.mLeftM + kHalfPostM;
        const double innerRightM = piece.mRightM - kHalfPostM;
        const double innerBottomM = piece.mBottomM + kBottomBeamM;
        const double innerTopM = piece.mTopM - kTopBeamM;
        if (innerRightM - innerLeftM < kLeastFaceSideM ||
            innerTopM - innerBottomM < kLeastFaceSideM) {
            return;
        }
        AddFront(mColours.mTimber, {piece.mLeftM, innerLeftM, piece.mBottomM, piece.mTopM},
                 kTimberOutM);
        AddFront(mColours.mTimber, {innerRightM, piece.mRightM, piece.mBottomM, piece.mTopM},
                 kTimberOutM);
        AddFront(mColours.mTimber, {innerLeftM, innerRightM, piece.mBottomM, innerBottomM},
                 kTimberOutM);
        AddFront(mColours.mTimber, {innerLeftM, innerRightM, innerTopM, piece.mTopM}, kTimberOutM);
        const double sillM = piece.mFloorM + mSettings.mLook.mWindowSillM;
        if (Reaches(sillM - kRailM, innerBottomM) && Reaches(innerTopM, sillM)) {
            if (window.has_value()) {
                const Rect frame = window->Grown(kWindowFrameM);
                AddFront(mColours.mTimber, {innerLeftM, frame.mLeftM, sillM - kRailM, sillM},
                         kTimberOutM);
                AddFront(mColours.mTimber, {frame.mRightM, innerRightM, sillM - kRailM, sillM},
                         kTimberOutM);
            } else {
                AddFront(mColours.mTimber, {innerLeftM, innerRightM, sillM - kRailM, sillM},
                         kTimberOutM);
            }
        }
        if (brace) {
            AddBrace({innerLeftM, innerRightM, innerBottomM, innerTopM});
        }
        if (window.has_value()) {
            AddWindow(*window);
        }
    }

    // A brace kBraceM wide from the bottom left corner of `inner` to its top right one, cut off
    // level at its bottom and top. Nothing when `inner` is too small for it.
    void AddBrace(const Rect& inner) {
        const double runM = inner.WidthM();
        const double riseM = inner.HeightM();
        if (riseM <= kBraceM) {
            return;
        }
        // The width w along its level ends that makes it kBraceM wide: w * rise is kBraceM times
        // the length of its slanted side, from (w, 0) to (run, rise).
        const double t2 = kBraceM * kBraceM;
        const double a = (riseM * riseM) - t2;
        const double b = 2.0 * t2 * runM;
        const double c = -t2 * ((runM * runM) + (riseM * riseM));
        const double levelM = (-b + std::sqrt((b * b) - (4.0 * a * c))) / (2.0 * a);
        if (!(levelM < runM - kLeastFaceSideM)) {
            return;
        }
        mFaces.push_back(
            WallFace{.mColour = mColours.mTimber,
                     .mSide = FaceSide::Front,
                     .mCorners = {WallPoint{inner.mLeftM, inner.mBottomM, kTimberOutM},
                                  WallPoint{inner.mLeftM + levelM, inner.mBottomM, kTimberOutM},
                                  WallPoint{inner.mRightM, inner.mTopM, kTimberOutM},
                                  WallPoint{inner.mRightM - levelM, inner.mTopM, kTimberOutM}}});
    }

    // A door or, with `gateway`, a gateway at most `widestM` wide in `piece`, or nothing when it is
    // too small.
    void AddDoor(const ShapePiece& piece, double widestM, bool gateway) {
        const double widthM = std::min((piece.mRightM - piece.mLeftM) - kFreeWidthM, widestM);
        const double bottomM = piece.mBottomM + kDoorStartM;
        const double topM = std::min(bottomM + (kDoorShare * mSettings.mGroundFloorHeightM),
                                     piece.mTopM - kDoorTopMarginM);
        if (!Reaches(widthM, kLeastOpeningWidthM) || !Reaches(topM - bottomM, kLowestDoorM)) {
            return;
        }
        const double middleM = (piece.mLeftM + piece.mRightM) / 2.0;
        const Rect door{middleM - (widthM / 2.0), middleM + (widthM / 2.0), bottomM, topM};
        const std::size_t frame = gateway ? mColours.mDoor : mColours.mLightTrim;
        const Rect frameRect{door.mLeftM - kDoorFrameM, door.mRightM + kDoorFrameM, bottomM,
                             topM + kDoorFrameM};
        if (!Full()) {
            if (mSettings.mAtStreet) {
                AddFront(frame, frameRect, kFrameOutM);
            }
            AddFront(mColours.mDoor, door, kPaneOutM);
            return;
        }
        AddFront(frame, frameRect, kFrameOutM);
        const double glassM = topM - (kDoorGlassShare * door.HeightM());
        AddFront(mColours.mDoor, {door.mLeftM, door.mRightM, bottomM, glassM}, kPaneOutM);
        AddFront(gateway ? mColours.mDoor : mColours.mGlass,
                 {door.mLeftM, door.mRightM, glassM, topM}, kPaneOutM);
    }

    // A shop window over `piece`, or nothing when it is under kLeastShopM either way.
    void AddShops(const ShapePiece& piece) {
        const Rect frame{piece.mLeftM + kShopSideM, piece.mRightM - kShopSideM,
                         piece.mFloorM + kShopBottomM, piece.mTopM - kShopTopM};
        if (!Reaches(frame.WidthM(), kLeastShopM) || !Reaches(frame.HeightM(), kLeastShopM)) {
            return;
        }
        const std::size_t frameColour = mSettings.mLook.mFrameColour;
        const Rect inner = frame.Grown(-kShopPaneGapM);
        if (!Full()) {
            if (mSettings.mAtStreet) {
                AddFront(frameColour, frame, kFrameOutM);
            }
            AddFront(mColours.mGlass, inner, kPaneOutM);
            return;
        }
        AddFront(frameColour, frame, kFrameOutM);
        // Too wide by rounding only, it gets no pane more.
        const double panes = std::ceil((inner.WidthM() - kLimitRoundingM + kShopPaneGapM) /
                                       (kWidestShopPaneM + kShopPaneGapM));
        const auto count = static_cast<std::size_t>(std::max(panes, 1.0));
        const double paneM = (inner.WidthM() - (static_cast<double>(count - 1) * kShopPaneGapM)) /
                             static_cast<double>(count);
        for (std::size_t i = 0; i < count; ++i) {
            const double leftM = inner.mLeftM + (static_cast<double>(i) * (paneM + kShopPaneGapM));
            // The last pane ends exactly at the frame's inside.
            const double rightM = i + 1 == count ? inner.mRightM : leftM + paneM;
            AddFront(mColours.mGlass, {leftM, rightM, inner.mBottomM, inner.mTopM}, kPaneOutM);
        }
    }

    // A tall window with a balcony in front: a slab and a railing, or one box in the simpler
    // level. In the ground floor, or where the railing would reach above the piece, it is only
    // its window. Nothing when a `Window` doesn't fit in `piece`.
    void AddBalcony(const ShapePiece& piece) {
        const std::optional<Rect> window = WindowIn(piece);
        if (!window.has_value()) {
            return;
        }
        const Rect tall{window->mLeftM, window->mRightM, piece.mFloorM + kBalconyWindowM,
                        window->mTopM};
        if (tall.HeightM() < kLeastFaceSideM) {
            return;
        }
        AddWindow(tall);
        if (piece.mStorey <= 1 || !Reaches(piece.mTopM, piece.mFloorM + kRailingTopM)) {
            return;
        }
        const double widthM = std::min(piece.mRightM - piece.mLeftM, kWidestBalconyM);
        const double middleM = (piece.mLeftM + piece.mRightM) / 2.0;
        const double leftM = middleM - (widthM / 2.0);
        const double rightM = middleM + (widthM / 2.0);
        const double floorM = piece.mFloorM;
        if (!Full()) {
            AddBox(mColours.mRailing,
                   {leftM, rightM, floorM - kSlabThicknessM, floorM + kRailingTopM}, 0.0,
                   kSlabDepthM);
            return;
        }
        AddBox(mColours.mConcrete, {leftM, rightM, floorM - kSlabThicknessM, floorM}, 0.0,
               kSlabDepthM);
        const double railBottomM = floorM + kRailingBottomM;
        const double railTopM = floorM + kRailingTopM;
        const double insideM = kSlabDepthM - kRailingThicknessM;
        AddBox(mColours.mRailing, {leftM, rightM, railBottomM, railTopM}, insideM, kSlabDepthM);
        AddBox(mColours.mRailing, {leftM, leftM + kRailingThicknessM, railBottomM, railTopM}, 0.0,
               insideM);
        AddBox(mColours.mRailing, {rightM - kRailingThicknessM, rightM, railBottomM, railTopM}, 0.0,
               insideM);
    }

    const PartColours& mColours = PartColoursOf();
    const ShapeSettings& mSettings;
    std::vector<WallFace>& mFaces;
};

} // namespace

std::size_t ColourIndex(std::string_view name) noexcept {
    const std::optional<std::size_t> index = FindColour(name);
    CITY_GRAMMAR_ASSERT(index.has_value(), "the colour exists");
    return index.value_or(0);
}

WallPoint DirectionOf(FaceSide side) noexcept {
    switch (side) {
    case FaceSide::Front:
        return {.mAlongM = 0.0, .mUpM = 0.0, .mOutM = 1.0};
    case FaceSide::Top:
        return {.mAlongM = 0.0, .mUpM = 1.0, .mOutM = 0.0};
    case FaceSide::Bottom:
        return {.mAlongM = 0.0, .mUpM = -1.0, .mOutM = 0.0};
    case FaceSide::Left:
        return {.mAlongM = -1.0, .mUpM = 0.0, .mOutM = 0.0};
    case FaceSide::Right:
        break;
    }
    return {.mAlongM = 1.0, .mUpM = 0.0, .mOutM = 0.0};
}

void AddShape(std::string_view shape, const ShapePiece& piece, const ShapeSettings& settings,
              std::vector<WallFace>& faces) {
    ShapeMaker(settings, faces).Make(shape, piece);
}

void AddWindowAt(double leftM, double rightM, double bottomM, double topM,
                 const ShapeSettings& settings, std::vector<WallFace>& faces) {
    ShapeMaker(settings, faces).MakeWindow(Rect{leftM, rightM, bottomM, topM});
}

} // namespace CityGrammar::Detail
