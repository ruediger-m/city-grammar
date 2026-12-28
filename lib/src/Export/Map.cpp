#include "Export/Map.hpp"

#include "Basics/Assert.hpp"
#include "Plan/Legend.hpp"
#include "Plan/ScaleBar.hpp"
#include "Plan/SvgShapes.hpp"
#include "Rules/Utf8.hpp"

#include <CityGrammar/Colour.hpp>
#include <CityGrammar/Plan.hpp>
#include <CityGrammar/Result.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <format>
#include <iterator>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace CityGrammar::Detail {

namespace {

// The sheet's height for which MapTextSizesOf gives its sizes as they are: A3's.
constexpr double kA3HeightMm = 297.0;
constexpr MapTextSizes kA3TextSizes{.mTitleMm = 7.0, .mLegendMm = 3.5, .mOriginMm = 2.5};

// A line of text is this many times its height high, and its baseline lies its height below its
// top, so a descender stays inside it.
constexpr double kLineHeight = 1.25;

// How much smaller the text gets in each step when the column is too full.
constexpr double kShrinkStep = 0.9;

// The colour of the frame, the text, the north arrow and the scale bar.
constexpr Rgb8 kInk = kScaleBarColour;
constexpr Rgb8 kSheet{.mRed = 0xff, .mGreen = 0xff, .mBlue = 0xff};
// The ground around the sheet on the screen.
constexpr Rgb8 kScreenGround{.mRed = 0x80, .mGreen = 0x80, .mBlue = 0x80};

// A range of code points, both ends included.
struct CodePointRange {
    char32_t mFirst;
    char32_t mLast;
};

// The marks that stand on the character before them and take no room of their own: accents, the
// second half of a kana or a Hangul syllable, joiners, and what picks a variant of an emoji.
constexpr std::array<CodePointRange, 13> kMarks{{{0x0300, 0x036F},
                                                 {0x0483, 0x0489},
                                                 {0x0591, 0x05BD},
                                                 {0x064B, 0x065F},
                                                 {0x1160, 0x11FF},
                                                 {0x1AB0, 0x1AFF},
                                                 {0x1DC0, 0x1DFF},
                                                 {0x200C, 0x200D},
                                                 {0x20D0, 0x20F0},
                                                 {0x3099, 0x309A},
                                                 {0xFE00, 0xFE0F},
                                                 {0xFE20, 0xFE2F},
                                                 {0xE0020, 0xE007F}}};

constexpr char32_t kJoiner = 0x200D;
constexpr char32_t kEmojiVariant = 0xFE0F;
constexpr char32_t kKeycap = 0x20E3;

bool IsIn(char32_t character, CodePointRange range) {
    return character >= range.mFirst && character <= range.mLast;
}

bool IsMark(char32_t character) {
    return std::ranges::any_of(kMarks,
                               [&](CodePointRange range) { return IsIn(character, range); });
}

// The width of a character in its font's height. For ASCII, the widths are the largest of DejaVu
// Sans, Arial and Segoe UI, rounded up into a few classes, so that text measured with them never
// takes more room in a browser than the Map gives it. Beyond ASCII, a letter counts as wide as its
// height, and symbols and emoji as wide as an emoji of Segoe UI Emoji.
double EmWidth(char32_t character) {
    constexpr std::u32string_view kNarrow = U" .,'|iljI";
    constexpr std::u32string_view kSmall = U":;!ftr()[]/\\-";
    constexpr std::u32string_view kMiddle = U"EPS";
    constexpr std::u32string_view kWide = U"ABCDGHKNOQRUVXYZ";
    constexpr std::u32string_view kWidest = U"mwMW%&+=<>#~^";
    constexpr double kEmojiEm = 1.4;
    if (kNarrow.find(character) != std::u32string_view::npos) {
        return 0.34;
    }
    if (kSmall.find(character) != std::u32string_view::npos) {
        return 0.45;
    }
    if (kMiddle.find(character) != std::u32string_view::npos) {
        return 0.7;
    }
    if (kWide.find(character) != std::u32string_view::npos) {
        return 0.8;
    }
    if (kWidest.find(character) != std::u32string_view::npos) {
        return 1.0;
    }
    if (character == U'@') {
        return 1.05;
    }
    // Every other character of ASCII.
    if (character >= 0x20 && character < 0x7F) {
        return 0.65;
    }
    // Both turn the character before them, such as a digit, into an emoji.
    if (character == kEmojiVariant || character == kKeycap) {
        return 0.4;
    }
    if (IsMark(character)) {
        return 0.0;
    }
    if (IsIn(character, {0x2030, 0x2BFF}) || IsIn(character, {0x1F000, 0x1FFFF})) {
        return kEmojiEm;
    }
    return 1.0;
}

// Where each character a reader sees ends in `codePoints`: a letter keeps its marks, an emoji
// everything joined to it, and the two halves of a flag stay together.
std::vector<std::size_t> CharacterEnds(const std::vector<char32_t>& codePoints) {
    constexpr CodePointRange kFlagHalves{0x1F1E6, 0x1F1FF};
    constexpr CodePointRange kSkinTones{0x1F3FB, 0x1F3FF};
    std::vector<std::size_t> ends;
    bool halfFlag = false;
    for (std::size_t i = 0; i < codePoints.size(); ++i) {
        const char32_t character = codePoints[i];
        const bool flagEnds = halfFlag && IsIn(character, kFlagHalves);
        const bool goesOn = i > 0 && (IsMark(character) || IsIn(character, kSkinTones) ||
                                      codePoints[i - 1] == kJoiner || flagEnds);
        if (goesOn) {
            ends.back() = i + 1;
        } else {
            ends.push_back(i + 1);
        }
        halfFlag = IsIn(character, kFlagHalves) && !flagEnds;
    }
    return ends;
}

// How much wider bold text is at most.
constexpr double kBoldWidth = 1.12;

// The number with a comma for thousands, such as 1,030.
std::string WithThousands(std::uint64_t number) {
    const std::string digits = std::format("{}", number);
    std::string text;
    for (std::size_t i = 0; i < digits.size(); ++i) {
        if (i > 0 && (digits.size() - i) % 3 == 0) {
            text += ',';
        }
        text += digits[i];
    }
    return text;
}

// A scale such as 2500 as "1 : 2,500".
std::string ScaleText(double scale) {
    return "1 : " + WithThousands(static_cast<std::uint64_t>(scale));
}

// A length on the sheet with at most three decimals, so it reads the same on every system.
std::string MmText(double valueMm) {
    std::string text = std::format("{:.3f}", valueMm);
    while (text.back() == '0') {
        text.pop_back();
    }
    if (text.back() == '.') {
        text.pop_back();
    }
    return text == "-0" ? std::string("0") : text;
}

// The text without control characters, those of C0 and C1 and DEL, and without U+FFFE and U+FFFF,
// which XML 1.0 doesn't allow either. Precondition: valid UTF-8.
std::string WithoutControls(std::string_view text) {
    const CodePoints decoded = DecodeUtf8(text);
    std::string kept;
    kept.reserve(text.size());
    for (std::size_t i = 0; i < decoded.mCodePoints.size(); ++i) {
        const char32_t character = decoded.mCodePoints[i];
        if (character < 0x20 || (character >= 0x7F && character <= 0x9F) || character == 0xFFFE ||
            character == 0xFFFF) {
            continue;
        }
        kept += text.substr(decoded.mByteOffsets[i],
                            decoded.mByteOffsets[i + 1] - decoded.mByteOffsets[i]);
    }
    return kept;
}

// Appends text from a person, escaped for HTML and XML alike, so it can't end an element, open one
// or add an attribute.
void AppendEscaped(std::string& html, std::string_view text) {
    for (const char character : text) {
        switch (character) {
        case '&':
            html += "&amp;";
            break;
        case '<':
            html += "&lt;";
            break;
        case '>':
            html += "&gt;";
            break;
        case '"':
            html += "&quot;";
            break;
        case '\'':
            html += "&#39;";
            break;
        default:
            html += character;
        }
    }
}

// The text in lines no wider than `widthMm`, broken at spaces, and inside a word only where the
// word alone is wider, and then between two characters as a reader sees them, never between a
// letter and its accent. Each line holds at least one character. An empty text is one empty line.
std::vector<std::string> Wrap(std::string_view text, double widthMm, double sizeMm, bool bold) {
    std::vector<std::string> lines;
    std::string line;
    const auto fits = [&](std::string_view candidate) {
        return MapTextWidthMm(candidate, sizeMm, bold) <= widthMm;
    };
    std::size_t at = 0;
    while (at <= text.size()) {
        const std::size_t space = std::min(text.find(' ', at), text.size());
        const std::string_view word = text.substr(at, space - at);
        at = space + 1;
        if (word.empty()) {
            continue;
        }
        const std::string joined =
            line.empty() ? std::string(word) : line + ' ' + std::string(word);
        if (fits(joined)) {
            line = joined;
            continue;
        }
        if (!line.empty()) {
            lines.push_back(std::move(line));
            line.clear();
        }
        // A word wider than the line goes on in the next one, character by character.
        const CodePoints decoded = DecodeUtf8(word);
        std::size_t start = 0;
        std::size_t previousEnd = 0;
        for (const std::size_t end : CharacterEnds(decoded.mCodePoints)) {
            const std::string_view piece =
                word.substr(decoded.mByteOffsets[start],
                            decoded.mByteOffsets[end] - decoded.mByteOffsets[start]);
            if (!fits(piece) && previousEnd > start) {
                lines.emplace_back(
                    word.substr(decoded.mByteOffsets[start],
                                decoded.mByteOffsets[previousEnd] - decoded.mByteOffsets[start]));
                start = previousEnd;
            }
            previousEnd = end;
        }
        line = std::string(word.substr(decoded.mByteOffsets[start]));
    }
    if (!line.empty() || lines.empty()) {
        lines.push_back(std::move(line));
    }
    return lines;
}

// A block of text in the column, laid out from its top at 0, to be moved where it belongs.
struct Stack {
    std::vector<MapText> mTexts;
    std::vector<MapLegendMark> mMarks;
    double mHeightMm = 0.0;

    void MoveDown(double byMm) {
        for (MapText& text : mTexts) {
            text.mBox.mTopMm += byMm;
        }
        for (MapLegendMark& mark : mMarks) {
            mark.mBox.mTopMm += byMm;
        }
    }

    void Append(Stack&& other) {
        other.MoveDown(mHeightMm);
        std::ranges::move(other.mTexts, std::back_inserter(mTexts));
        std::ranges::move(other.mMarks, std::back_inserter(mMarks));
        mHeightMm += other.mHeightMm;
    }
};

// Adds the lines of a text from `topMm` down, and returns how high they are.
double AddLines(std::vector<MapText>& texts, std::string_view text, double leftMm, double topMm,
                double widthMm, double sizeMm, bool bold) {
    double heightMm = 0.0;
    for (std::string& line : Wrap(text, widthMm, sizeMm, bold)) {
        const double lineWidthMm = MapTextWidthMm(line, sizeMm, bold);
        texts.push_back({.mText = std::move(line),
                         .mBox = {.mLeftMm = leftMm,
                                  .mTopMm = topMm + heightMm,
                                  .mWidthMm = lineWidthMm,
                                  .mHeightMm = kLineHeight * sizeMm},
                         .mSizeMm = sizeMm,
                         .mBold = bold});
        heightMm += kLineHeight * sizeMm;
    }
    return heightMm;
}

// Entries side by side in `columns` columns of the column `widthMm` wide, `gapMm` apart: the first
// half of them, rounded up, in the first. `layOut` lays out one entry at a left edge and a top
// within a width, and returns its height.
template <class LayOut>
Stack InColumns(std::size_t count, std::int32_t columns, double leftMm, double widthMm,
                double gapMm, const LayOut& layOut) {
    Stack block;
    const auto columnCount = static_cast<std::size_t>(columns);
    const double columnWidthMm =
        (widthMm - (gapMm * static_cast<double>(columns - 1))) / static_cast<double>(columns);
    const std::size_t perColumn = (count + columnCount - 1) / columnCount;
    for (std::size_t column = 0; column < columnCount; ++column) {
        const double columnLeftMm =
            leftMm + (static_cast<double>(column) * (columnWidthMm + gapMm));
        double topMm = 0.0;
        for (std::size_t i = column * perColumn; i < std::min(count, (column + 1) * perColumn);
             ++i) {
            topMm += layOut(block, i, columnLeftMm, topMm, columnWidthMm);
        }
        block.mHeightMm = std::max(block.mHeightMm, topMm);
    }
    return block;
}

// The text sizes of `paper` made smaller by `scale`, 1 for none, but none below
// kMapSmallestTextMm: A3's sizes grow or shrink with the sheet's height.
MapTextSizes TextSizesAt(Paper paper, double scale) {
    const double factor = PaperSizeOf(paper).mHeightMm / kA3HeightMm;
    const auto size = [&](double a3Mm) {
        return std::max(kMapSmallestTextMm, a3Mm * factor * scale);
    };
    return {.mTitleMm = size(kA3TextSizes.mTitleMm),
            .mLegendMm = size(kA3TextSizes.mLegendMm),
            .mOriginMm = size(kA3TextSizes.mOriginMm)};
}

// The column laid out with these sizes and columns, or std::nullopt when it doesn't fit.
std::optional<MapLayout> LayOutColumn(MapLayout layout, const MapContent& content,
                                      const MapTextSizes& sizes) {
    const MapBox column = MapColumnOf(content.mPaper);
    const double leftMm = column.mLeftMm;
    const double widthMm = column.mWidthMm;
    const double legendMm = sizes.mLegendMm;

    // From the top: the title, the number of Main Buildings, the legend.
    Stack top;
    if (!content.mTitle.empty()) {
        top.mHeightMm += AddLines(top.mTexts, content.mTitle, leftMm, top.mHeightMm, widthMm,
                                  sizes.mTitleMm, true);
    }
    const std::uint64_t count = content.mMainBuildingCount;
    top.mHeightMm += AddLines(
        top.mTexts, WithThousands(count) + (count == 1 ? " Main Building" : " Main Buildings"),
        leftMm, top.mHeightMm, widthMm, legendMm, false);
    if (!content.mLegend.empty()) {
        top.mHeightMm += legendMm;
        // The mark stands in the first line, a little smaller than it, and the name beside it.
        const double markMm = 0.8 * legendMm;
        const double indentMm = 1.6 * legendMm;
        top.Append(InColumns(
            content.mLegend.size(), layout.mLegendColumns, leftMm, widthMm, legendMm,
            [&](Stack& block, std::size_t i, double entryLeftMm, double entryTopMm,
                double entryWidthMm) {
                const LegendLine& line = content.mLegend[i];
                block.mMarks.push_back(
                    {.mBox = {.mLeftMm = entryLeftMm,
                              .mTopMm = entryTopMm + (((kLineHeight * legendMm) - markMm) / 2.0),
                              .mWidthMm = markMm,
                              .mHeightMm = markMm},
                     .mColour = line.mColour,
                     .mMark = line.mMark});
                return AddLines(block.mTexts, line.mName, entryLeftMm + indentMm, entryTopMm,
                                entryWidthMm - indentMm, legendMm, false);
            }));
    }

    // From the bottom up: the origin values, the scale and the paper, the scale bar and its
    // length, the north arrow with its N. They are laid out from the top of their stack.
    Stack bottom;
    const double arrowWidthMm = 1.6 * legendMm;
    const double arrowHeightMm = 3.0 * legendMm;
    bottom.mHeightMm += AddLines(bottom.mTexts, "N", leftMm, 0.0, arrowWidthMm, legendMm, false);
    // The N stands over the middle of the arrow.
    MapText& north = bottom.mTexts.back();
    north.mBox.mLeftMm = leftMm + ((arrowWidthMm - north.mBox.mWidthMm) / 2.0);
    const double arrowTopMm = bottom.mHeightMm;
    bottom.mHeightMm += arrowHeightMm + legendMm;
    const double barMm = layout.mScaleBarM * 1000.0 / layout.mScale;
    const double barTopMm = bottom.mHeightMm;
    const double barHeightMm = 0.5 * legendMm;
    bottom.mHeightMm += barHeightMm + (0.25 * legendMm);
    bottom.mHeightMm +=
        AddLines(bottom.mTexts, WithThousands(static_cast<std::uint64_t>(layout.mScaleBarM)) + " m",
                 leftMm, bottom.mHeightMm, widthMm, legendMm, false);
    bottom.mHeightMm += AddLines(
        bottom.mTexts, ScaleText(layout.mScale) + " on " + std::string(PaperName(content.mPaper)),
        leftMm, bottom.mHeightMm, widthMm, legendMm, false);
    if (!content.mOriginValues.empty()) {
        const double originMm = sizes.mOriginMm;
        bottom.mHeightMm += originMm;
        bottom.Append(InColumns(
            content.mOriginValues.size(), layout.mOriginColumns, leftMm, widthMm, originMm,
            [&](Stack& block, std::size_t i, double entryLeftMm, double entryTopMm,
                double entryWidthMm) {
                const OriginValue& value = content.mOriginValues[i];
                return AddLines(block.mTexts, value.mName + ": " + value.mValue, entryLeftMm,
                                entryTopMm, entryWidthMm, originMm, false);
            }));
    }

    // A line of the legend's height stays free between the two stacks.
    const double bottomTopMm = column.mTopMm + column.mHeightMm - bottom.mHeightMm;
    if (column.mTopMm + top.mHeightMm + legendMm > bottomTopMm) {
        return std::nullopt;
    }
    top.MoveDown(column.mTopMm);
    bottom.MoveDown(bottomTopMm);
    layout.mNorthArrow = {.mLeftMm = leftMm,
                          .mTopMm = bottomTopMm + arrowTopMm,
                          .mWidthMm = arrowWidthMm,
                          .mHeightMm = arrowHeightMm};
    layout.mScaleBar = {.mLeftMm = leftMm,
                        .mTopMm = bottomTopMm + barTopMm,
                        .mWidthMm = barMm,
                        .mHeightMm = barHeightMm};
    layout.mTexts = std::move(top.mTexts);
    std::ranges::move(bottom.mTexts, std::back_inserter(layout.mTexts));
    layout.mMarks = std::move(top.mMarks);
    return layout;
}

Unexpected OutOfRange(std::string message) {
    return Unexpected(Error{.mCode = ErrorCode::OutOfRange, .mMessage = std::move(message)});
}

// Why a text of the content isn't valid UTF-8, or std::nullopt when they all are.
std::optional<std::string> Utf8Problem(const MapContent& content) {
    const auto valid = [](std::string_view text) {
        return DecodeUtf8(text).mValid;
    };
    if (!valid(content.mTitle)) {
        return std::string("The title of the Map isn't valid UTF-8");
    }
    for (std::size_t i = 0; i < content.mLegend.size(); ++i) {
        if (!valid(content.mLegend[i].mName)) {
            return std::format("The name of line {} of the legend isn't valid UTF-8", i + 1);
        }
    }
    for (std::size_t i = 0; i < content.mOriginValues.size(); ++i) {
        if (!valid(content.mOriginValues[i].mName)) {
            return std::format("The name of origin value {} isn't valid UTF-8", i + 1);
        }
        if (!valid(content.mOriginValues[i].mValue)) {
            return std::format("The value of origin value {} isn't valid UTF-8", i + 1);
        }
    }
    return std::nullopt;
}

// The content with the control characters of its texts, and U+FFFE and U+FFFF, left out.
MapContent WithoutControls(const MapContent& content) {
    MapContent clean = content;
    clean.mTitle = WithoutControls(content.mTitle);
    for (LegendLine& line : clean.mLegend) {
        line.mName = WithoutControls(line.mName);
    }
    for (OriginValue& value : clean.mOriginValues) {
        value.mName = WithoutControls(value.mName);
        value.mValue = WithoutControls(value.mValue);
    }
    return clean;
}

void AppendRect(std::string& html, const MapBox& box, std::string_view attributes) {
    std::format_to(std::back_inserter(html),
                   "<rect x=\"{}\" y=\"{}\" width=\"{}\" height=\"{}\" {}/>\n", MmText(box.mLeftMm),
                   MmText(box.mTopMm), MmText(box.mWidthMm), MmText(box.mHeightMm), attributes);
}

void AppendText(std::string& html, const MapText& text) {
    std::format_to(std::back_inserter(html), "<text x=\"{}\" y=\"{}\" font-size=\"{}\"{}>",
                   MmText(text.mBox.mLeftMm), MmText(text.mBox.mTopMm + text.mSizeMm),
                   MmText(text.mSizeMm), text.mBold ? " font-weight=\"bold\"" : "");
    AppendEscaped(html, text.mText);
    html += "</text>\n";
}

void AppendColumn(std::string& html, const MapLayout& layout) {
    const std::string ink = SvgColour(kInk);
    html += "<g fill=\"" + ink + "\">\n";
    for (const MapText& text : layout.mTexts) {
        AppendText(html, text);
    }
    html += "</g>\n";
    for (const MapLegendMark& mark : layout.mMarks) {
        const MapBox& box = mark.mBox;
        switch (mark.mMark) {
        case LegendMark::Area:
            // A thin outline, so that a box as white as the sheet still shows.
            AppendRect(html, box,
                       std::format("fill=\"{}\" stroke=\"{}\" stroke-width=\"{}\"",
                                   SvgColour(mark.mColour), ink, MmText(0.04 * box.mHeightMm)));
            break;
        case LegendMark::Line: {
            const double middleMm = box.mTopMm + (box.mHeightMm / 2.0);
            std::format_to(std::back_inserter(html),
                           "<line x1=\"{}\" y1=\"{}\" x2=\"{}\" y2=\"{}\" stroke=\"{}\" "
                           "stroke-width=\"{}\"/>\n",
                           MmText(box.mLeftMm), MmText(middleMm),
                           MmText(box.mLeftMm + box.mWidthMm), MmText(middleMm),
                           SvgColour(mark.mColour), MmText(0.2 * box.mHeightMm));
            break;
        }
        }
    }

    // The north arrow points up, to the north, with a notch in its foot.
    const MapBox& arrow = layout.mNorthArrow;
    const double middleMm = arrow.mLeftMm + (arrow.mWidthMm / 2.0);
    const double footMm = arrow.mTopMm + arrow.mHeightMm;
    std::format_to(std::back_inserter(html),
                   "<path fill=\"{}\" d=\"M {} {} L {} {} L {} {} L {} {} Z\"/>\n", ink,
                   MmText(middleMm), MmText(arrow.mTopMm), MmText(arrow.mLeftMm + arrow.mWidthMm),
                   MmText(footMm), MmText(middleMm), MmText(footMm - (arrow.mHeightMm / 4.0)),
                   MmText(arrow.mLeftMm), MmText(footMm));

    // The scale bar: its western half filled, its eastern half open.
    const MapBox& bar = layout.mScaleBar;
    const MapBox westHalf{.mLeftMm = bar.mLeftMm,
                          .mTopMm = bar.mTopMm,
                          .mWidthMm = bar.mWidthMm / 2.0,
                          .mHeightMm = bar.mHeightMm};
    const std::string outline =
        std::format("stroke=\"{}\" stroke-width=\"{}\"", ink, MmText(0.1 * bar.mHeightMm));
    AppendRect(html, bar, std::format("fill=\"{}\" {}", SvgColour(kSheet), outline));
    AppendRect(html, westHalf, std::format("fill=\"{}\" {}", ink, outline));
}

} // namespace

std::string_view PaperName(Paper paper) noexcept {
    switch (paper) {
    case Paper::A4:
        return "A4";
    case Paper::A3:
        return "A3";
    case Paper::A2:
        return "A2";
    case Paper::A1:
        return "A1";
    case Paper::A0:
        return "A0";
    }
    return "";
}

PaperSize PaperSizeOf(Paper paper) noexcept {
    switch (paper) {
    case Paper::A4:
        return {.mWidthMm = 297.0, .mHeightMm = 210.0};
    case Paper::A3:
        return {.mWidthMm = 420.0, .mHeightMm = 297.0};
    case Paper::A2:
        return {.mWidthMm = 594.0, .mHeightMm = 420.0};
    case Paper::A1:
        return {.mWidthMm = 841.0, .mHeightMm = 594.0};
    case Paper::A0:
        return {.mWidthMm = 1189.0, .mHeightMm = 841.0};
    }
    return {};
}

MapBox MapFrameOf(Paper paper) noexcept {
    const PaperSize size = PaperSizeOf(paper);
    return {.mLeftMm = kMapMarginMm,
            .mTopMm = kMapMarginMm,
            .mWidthMm = (size.mWidthMm - (2.0 * kMapMarginMm)) * 4.0 / 5.0,
            .mHeightMm = size.mHeightMm - (2.0 * kMapMarginMm)};
}

MapBox MapPlanRoomOf(Paper paper) noexcept {
    const MapBox frame = MapFrameOf(paper);
    return {.mLeftMm = frame.mLeftMm + kMapFrameMm,
            .mTopMm = frame.mTopMm + kMapFrameMm,
            .mWidthMm = frame.mWidthMm - (2.0 * kMapFrameMm),
            .mHeightMm = frame.mHeightMm - (2.0 * kMapFrameMm)};
}

MapBox MapColumnOf(Paper paper) noexcept {
    const PaperSize size = PaperSizeOf(paper);
    const MapBox frame = MapFrameOf(paper);
    const double leftMm = frame.mLeftMm + frame.mWidthMm + kMapColumnGapMm;
    return {.mLeftMm = leftMm,
            .mTopMm = kMapMarginMm,
            .mWidthMm = size.mWidthMm - kMapMarginMm - leftMm,
            .mHeightMm = size.mHeightMm - (2.0 * kMapMarginMm)};
}

std::optional<double> MapScaleOf(const PlanArea& area, Paper paper) noexcept {
    const MapBox room = MapPlanRoomOf(paper);
    for (const double scale : kMapScales) {
        if (area.mWidthM <= room.mWidthMm * scale / 1000.0 &&
            area.mHeightM <= room.mHeightMm * scale / 1000.0) {
            return scale;
        }
    }
    return std::nullopt;
}

double MapScaleBarLengthM(double scale, Paper paper) noexcept {
    CITY_GRAMMAR_ASSERT(scale > 0.0, "a scale is more than 0");
    const double roomMm = MapColumnOf(paper).mWidthMm * 4.0 / 5.0;
    double lengthM = kMapScaleBarLengthsM.front();
    for (const double candidateM : kMapScaleBarLengthsM) {
        if (candidateM * 1000.0 / scale <= roomMm) {
            lengthM = candidateM;
        }
    }
    return lengthM;
}

MapTextSizes MapTextSizesOf(Paper paper) noexcept {
    return TextSizesAt(paper, 1.0);
}

double MapTextWidthMm(std::string_view text, double sizeMm, bool bold) {
    double ems = 0.0;
    for (const char32_t character : DecodeUtf8(text).mCodePoints) {
        ems += EmWidth(character);
    }
    return ems * sizeMm * (bold ? kBoldWidth : 1.0);
}

Result<MapLayout> LayOutMap(const PlanArea& area, const MapContent& content) {
    CITY_GRAMMAR_ASSERT(std::isfinite(area.mWidthM) && std::isfinite(area.mHeightM) &&
                            area.mWidthM > 0.0 && area.mHeightM > 0.0,
                        "the Plan's area has finite sides of more than 0");
    const Paper paper = content.mPaper;
    const std::optional<double> scale = MapScaleOf(area, paper);
    if (!scale) {
        return OutOfRange(std::format(
            "The Plan, {:.1f} m by {:.1f} m, doesn't fit on {} even at {}", area.mWidthM,
            area.mHeightM, PaperName(paper), ScaleText(kMapScales.back())));
    }
    const MapBox room = MapPlanRoomOf(paper);
    const double widthMm = area.mWidthM * 1000.0 / *scale;
    const double heightMm = area.mHeightM * 1000.0 / *scale;
    MapLayout layout{.mPaper = paper,
                     .mScale = *scale,
                     .mFrame = MapFrameOf(paper),
                     .mPlan = {.mLeftMm = room.mLeftMm + ((room.mWidthMm - widthMm) / 2.0),
                               .mTopMm = room.mTopMm + ((room.mHeightMm - heightMm) / 2.0),
                               .mWidthMm = widthMm,
                               .mHeightMm = heightMm},
                     .mScaleBarM = MapScaleBarLengthM(*scale, paper)};

    // First the origin values, then the legend go into two columns, and only then the text gets
    // smaller, step by step, until every size is the smallest.
    constexpr std::array<std::pair<std::int32_t, std::int32_t>, 3> kColumns{
        {{1, 1}, {1, 2}, {2, 2}}};
    for (double textScale = 1.0;; textScale *= kShrinkStep) {
        const MapTextSizes sizes = TextSizesAt(paper, textScale);
        for (const auto& [legendColumns, originColumns] : kColumns) {
            layout.mLegendColumns = legendColumns;
            layout.mOriginColumns = originColumns;
            layout.mTextScale = textScale;
            if (std::optional<MapLayout> laidOut = LayOutColumn(layout, content, sizes)) {
                return std::move(*laidOut);
            }
        }
        const bool smallest = sizes.mTitleMm <= kMapSmallestTextMm &&
                              sizes.mLegendMm <= kMapSmallestTextMm &&
                              sizes.mOriginMm <= kMapSmallestTextMm;
        if (smallest) {
            return OutOfRange(std::format(
                "The column of a Map on {} can't hold its title, legend and origin values, even "
                "with the smallest text",
                PaperName(paper)));
        }
    }
}

Result<std::vector<std::uint8_t>> EncodeMap(const Plan& plan, const MapContent& content) {
    if (std::optional<std::string> problem = SvgPlanProblem(plan)) {
        return Unexpected(
            Error{.mCode = ErrorCode::FileWriteFailed, .mMessage = std::move(*problem)});
    }
    CITY_GRAMMAR_ASSERT(std::ranges::none_of(plan.mShapes,
                                             [](const CityGrammar::Shape& shape) {
                                                 return shape.mLayer == PlanLayer::ScaleBar;
                                             }),
                        "the Plan has no scale bar of its own");
    if (std::optional<std::string> problem = Utf8Problem(content)) {
        return OutOfRange(std::move(*problem));
    }
    const MapContent clean = WithoutControls(content);
    Result<MapLayout> laidOut = LayOutMap(plan.mArea, clean);
    if (!laidOut) {
        return Unexpected(std::move(laidOut).error());
    }
    const MapLayout& layout = *laidOut;
    const PaperSize paper = PaperSizeOf(clean.mPaper);
    const std::string width = MmText(paper.mWidthMm);
    const std::string height = MmText(paper.mHeightMm);

    std::string html = "<!DOCTYPE html>\n<html lang=\"en\">\n<head>\n<meta charset=\"utf-8\"/>\n";
    html += "<title>";
    AppendEscaped(html, clean.mTitle);
    html += "</title>\n";
    // One page of the paper's size without a margin, printed at 100 % with its colours. On the
    // screen, the sheet is no wider than the window.
    std::format_to(std::back_inserter(html),
                   "<style>\n"
                   "@page {{ size: {0}mm {1}mm; margin: 0; }}\n"
                   "html {{ -webkit-print-color-adjust: exact; print-color-adjust: exact; }}\n"
                   "body {{ margin: 0; padding: 2vw; background: {2}; }}\n"
                   "svg.sheet {{ display: block; margin: 0 auto; width: 100%; max-width: {0}mm; "
                   "height: auto; background: {3}; }}\n"
                   "@media print {{\n"
                   "html, body {{ width: {0}mm; height: {1}mm; overflow: hidden; }}\n"
                   "body {{ padding: 0; background: none; }}\n"
                   "svg.sheet {{ width: {0}mm; height: {1}mm; max-width: none; }}\n"
                   "}}\n"
                   "</style>\n</head>\n<body>\n",
                   width, height, SvgColour(kScreenGround), SvgColour(kSheet));
    std::format_to(
        std::back_inserter(html),
        "<svg class=\"sheet\" xmlns=\"http://www.w3.org/2000/svg\" xmlns:inkscape=\"{}\" "
        "version=\"1.1\" width=\"{}mm\" height=\"{}mm\" viewBox=\"0 0 {} {}\" "
        "font-family=\"sans-serif\">\n",
        kInkscapeNamespace, width, height, width, height);
    AppendRect(html, {.mWidthMm = paper.mWidthMm, .mHeightMm = paper.mHeightMm},
               std::format("fill=\"{}\"", SvgColour(kSheet)));

    // The frame's line lies inside its outer edge, and the Plan's paper fills it.
    const MapBox& frame = layout.mFrame;
    const double halfFrameMm = kMapFrameMm / 2.0;
    AppendRect(html,
               {.mLeftMm = frame.mLeftMm + halfFrameMm,
                .mTopMm = frame.mTopMm + halfFrameMm,
                .mWidthMm = frame.mWidthMm - kMapFrameMm,
                .mHeightMm = frame.mHeightMm - kMapFrameMm},
               std::format("fill=\"{}\" stroke=\"{}\" stroke-width=\"{}\"", SvgColour(plan.mPaper),
                           SvgColour(kInk), MmText(kMapFrameMm)));

    // The Plan in metres, north up, mapped exactly onto its place at the scale. Its viewport cuts
    // off what reaches beyond its area.
    const PlanArea& area = plan.mArea;
    const MapBox& place = layout.mPlan;
    std::format_to(std::back_inserter(html),
                   "<svg x=\"{}\" y=\"{}\" width=\"{}\" height=\"{}\" viewBox=\"{} {} {} {}\" "
                   "preserveAspectRatio=\"none\">\n",
                   SvgNumber(place.mLeftMm), SvgNumber(place.mTopMm), SvgNumber(place.mWidthMm),
                   SvgNumber(place.mHeightMm), SvgNumber(area.mEast),
                   SvgNumber(0.0 - (area.mNorth + area.mHeightM)), SvgNumber(area.mWidthM),
                   SvgNumber(area.mHeightM));
    AppendSvgShapes(html, plan);
    html += "</svg>\n";

    AppendColumn(html, layout);
    html += "</svg>\n</body>\n</html>\n";
    return std::vector<std::uint8_t>(html.begin(), html.end());
}

} // namespace CityGrammar::Detail
