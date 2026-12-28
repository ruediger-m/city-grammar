#pragma once

#include "Plan/Legend.hpp"

#include <CityGrammar/Plan.hpp>
#include <CityGrammar/Result.hpp>

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

// A Map: a Plan laid out to print on one sheet, with a title, a legend, a north arrow, a scale bar
// and the origin values, as one HTML file that needs nothing from outside it. The sheet is
// landscape. The Plan fills the left four fifths inside a frame, at the largest scale that fits,
// and the column on the right holds the rest. Lengths on the sheet are in millimetres from its
// top left corner, with y running down.

namespace CityGrammar::Detail {

/// The paper a Map is printed on, always landscape.
enum class Paper : std::uint8_t { A4, A3, A2, A1, A0 };

/// Every paper, from the smallest up.
inline constexpr std::array<Paper, 5> kPapers{Paper::A4, Paper::A3, Paper::A2, Paper::A1,
                                              Paper::A0};

/// The paper's name, such as `A3`.
[[nodiscard]] std::string_view PaperName(Paper paper) noexcept;

/// The size of a landscape sheet, in millimetres.
struct PaperSize {
    double mWidthMm = 0.0;
    double mHeightMm = 0.0;
};

/// The size of the sheet: 297 × 210 mm for A4 up to 1189 × 841 mm for A0.
[[nodiscard]] PaperSize PaperSizeOf(Paper paper) noexcept;

/// A rectangle on the sheet, in millimetres from its top left corner.
struct MapBox {
    double mLeftMm = 0.0;
    double mTopMm = 0.0;
    double mWidthMm = 0.0;
    double mHeightMm = 0.0;
};

/// What stays free on every side of the sheet, in millimetres.
inline constexpr double kMapMarginMm = 10.0;

/// The width of the frame around the Plan, in millimetres.
inline constexpr double kMapFrameMm = 0.3;

/// How far the column on the right begins beside the frame, in millimetres.
inline constexpr double kMapColumnGapMm = 6.0;

/// The scales a Map may have, each as the millimetres on the ground of one on the paper, from the
/// largest scale down.
inline constexpr std::array<double, 8> kMapScales{500.0,  1000.0,  2000.0,  2500.0,
                                                  5000.0, 10000.0, 20000.0, 25000.0};

/// The lengths a Map's scale bar may have, in metres, from the shortest up.
inline constexpr std::array<double, 7> kMapScaleBarLengthsM{10.0,  20.0,  50.0,  100.0,
                                                            200.0, 500.0, 1000.0};

/// The frame around the Plan, its outer edge: the left four fifths of the sheet inside the margin.
[[nodiscard]] MapBox MapFrameOf(Paper paper) noexcept;

/// The room for the Plan, inside the frame's lines.
[[nodiscard]] MapBox MapPlanRoomOf(Paper paper) noexcept;

/// The column on the right: from kMapColumnGapMm beside the frame to the margin.
[[nodiscard]] MapBox MapColumnOf(Paper paper) noexcept;

/// The largest scale of kMapScales at which `area` fits into MapPlanRoomOf(paper), or std::nullopt
/// when it doesn't fit even at the smallest. At a scale `s`, a width fits when it is at most the
/// room's width × s / 1000 metres, and a height likewise.
[[nodiscard]] std::optional<double> MapScaleOf(const PlanArea& area, Paper paper) noexcept;

/// The length of the scale bar at `scale` on `paper`, in metres: the longest of
/// kMapScaleBarLengthsM that takes at most four fifths of the column's width, or the shortest when
/// none does. Precondition: `scale` is more than 0.
[[nodiscard]] double MapScaleBarLengthM(double scale, Paper paper) noexcept;

/// The heights of the text on a Map, in millimetres.
struct MapTextSizes {
    double mTitleMm = 0.0;
    /// The legend, the number of Main Buildings, and the scale.
    double mLegendMm = 0.0;
    double mOriginMm = 0.0;
};

/// The heights of the text on `paper`: on A3 7 mm for the title, 3.5 mm for the legend and 2.5 mm
/// for the origin values; on another paper as much more or less as its sheet is higher, but never
/// below 2 mm.
[[nodiscard]] MapTextSizes MapTextSizesOf(Paper paper) noexcept;

/// The smallest height of any text on a Map, in millimetres.
inline constexpr double kMapSmallestTextMm = 2.0;

/// How wide `text` is at most in a browser's sans-serif font `sizeMm` high, in millimetres, bold
/// when `bold`. The file names no font, so it takes each character of ASCII as wide as in the
/// widest of the usual ones. Beyond ASCII, it takes a letter as wide as its height, a symbol or an
/// emoji 1.4 times as wide, and a mark such as a combining accent as taking no room. Precondition:
/// `text` is valid UTF-8.
[[nodiscard]] double MapTextWidthMm(std::string_view text, double sizeMm, bool bold);

/// A name and its value among a Map's origin values, such as `Seed` and `4`.
struct OriginValue {
    std::string mName = {};
    std::string mValue = {};
};

/// What a Map shows beside its Plan. Every text is UTF-8.
struct MapContent {
    std::string mTitle = {};
    std::uint64_t mMainBuildingCount = 0;
    std::vector<LegendLine> mLegend = {};
    std::vector<OriginValue> mOriginValues = {};
    Paper mPaper = Paper::A3;
};

/// One line of text on a Map.
struct MapText {
    /// The text, valid UTF-8 without control characters.
    std::string mText = {};
    /// Its line: as wide as MapTextWidthMm says, and 1.25 times its height high. Its baseline lies
    /// its height below the top.
    MapBox mBox = {};
    double mSizeMm = 0.0;
    bool mBold = false;
};

/// The mark of a legend line on a Map: a box, or a line through the middle of the box.
struct MapLegendMark {
    MapBox mBox = {};
    Rgb8 mColour = {};
    LegendMark mMark = LegendMark::Area;
};

/// Where everything stands on a Map.
struct MapLayout {
    Paper mPaper = Paper::A3;
    /// The millimetres on the ground of one on the paper, one of kMapScales.
    double mScale = 0.0;
    /// The frame's outer edge.
    MapBox mFrame = {};
    /// Where the Plan's area lies: in the middle of the frame, at the scale.
    MapBox mPlan = {};
    /// The length of the scale bar in metres, MapScaleBarLengthM.
    double mScaleBarM = 0.0;
    /// The scale bar itself, without its labels.
    MapBox mScaleBar = {};
    /// The north arrow, without its `N`.
    MapBox mNorthArrow = {};
    /// Every line of text, from the title down: the title, the number of Main Buildings, the
    /// legend, the `N`, the length of the scale bar, the scale and the paper, the origin values.
    std::vector<MapText> mTexts = {};
    /// The marks of the legend, one for each of its lines, in their order.
    std::vector<MapLegendMark> mMarks = {};
    /// In how many columns the legend stands, 1 or 2.
    std::int32_t mLegendColumns = 1;
    /// In how many columns the origin values stand, 1 or 2.
    std::int32_t mOriginColumns = 1;
    /// How much smaller the text is than MapTextSizesOf says, never below kMapSmallestTextMm: 1
    /// when it isn't.
    double mTextScale = 1.0;
};

/// Lays out a Map of a Plan of `area`, at the largest scale that fits. Long texts go on in the next
/// line, at a space where there is one, and never between a letter and its accent or inside an
/// emoji. When the column is too full, first the origin values, then the legend stand in two
/// columns, and only then the text gets smaller.
///
/// Returns `ErrorCode::OutOfRange` when the area doesn't fit on the paper even at 1 : 25,000, or
/// when the column can't hold everything even with all text kMapSmallestTextMm high.
/// Preconditions: the area's sides are finite and more than 0, and every text is valid UTF-8
/// without control characters.
[[nodiscard]] Result<MapLayout> LayOutMap(const PlanArea& area, const MapContent& content);

/// The Map of `plan` as the bytes of an HTML file in UTF-8, which is well-formed XML too. It
/// writes no file.
///
/// The file needs nothing from outside it: no script, link, font or picture, and its only `http`
/// is in the names of the SVG and Inkscape formats. It prints on one page of the paper at 100 %,
/// without margins and with its colours, and on the screen shows a white sheet on a grey ground, no
/// wider than the window. The sheet is one SVG as LayOutMap lays it out; the Plan is a nested SVG
/// in metres with its shapes in groups by layer, as EncodeSvg writes them, on its paper colour,
/// which fills the frame. Every text from a person is escaped, in the page's title too, and its
/// control characters are left out, and U+FFFE and U+FFFF, which XML doesn't allow. Numbers have a
/// comma for thousands.
///
/// Returns `ErrorCode::FileWriteFailed` with EncodeSvg's sentence when the Plan breaks what
/// EncodeSvg asks for; `ErrorCode::OutOfRange` when a text isn't valid UTF-8, with a sentence that
/// says which, and LayOutMap's errors. Precondition: the Plan has no shape in the layer
/// `scale-bar`, since the Map has a scale bar of its own.
[[nodiscard]] Result<std::vector<std::uint8_t>> EncodeMap(const Plan& plan,
                                                          const MapContent& content);

} // namespace CityGrammar::Detail
