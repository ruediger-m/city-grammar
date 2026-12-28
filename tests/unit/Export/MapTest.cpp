#include "Export/Map.hpp"

#include "Layout/Layout.hpp"
#include "Plan/DrawLayout.hpp"
#include "Plan/Legend.hpp"
#include "unit/Export/ExampleMaps.hpp"
#include "unit/Export/XmlTree.hpp"
#include "unit/Layout/ExampleLayout.hpp"

#include <CityGrammar/Colour.hpp>
#include <CityGrammar/Plan.hpp>
#include <CityGrammar/Result.hpp>

#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <format>
#include <limits>
#include <optional>
#include <string>
#include <string_view>
#include <system_error>
#include <tuple>
#include <utility>
#include <variant>
#include <vector>

using CityGrammar::EncodeSvg;
using CityGrammar::ErrorCode;
using CityGrammar::Plan;
using CityGrammar::PlanArea;
using CityGrammar::PlanLayer;
using CityGrammar::Point;
using CityGrammar::Result;
using CityGrammar::Rgb8;
using CityGrammar::Shape;
using CityGrammar::ShapeKind;
using CityGrammar::Detail::DrawLayout;
using CityGrammar::Detail::DrawOptions;
using CityGrammar::Detail::EncodeMap;
using CityGrammar::Detail::kMapFrameMm;
using CityGrammar::Detail::kMapMarginMm;
using CityGrammar::Detail::kMapScaleBarLengthsM;
using CityGrammar::Detail::kMapScales;
using CityGrammar::Detail::kPapers;
using CityGrammar::Detail::LayOutMap;
using CityGrammar::Detail::LegendLine;
using CityGrammar::Detail::LegendMark;
using CityGrammar::Detail::LegendOf;
using CityGrammar::Detail::MapBox;
using CityGrammar::Detail::MapColumnOf;
using CityGrammar::Detail::MapContent;
using CityGrammar::Detail::MapFrameOf;
using CityGrammar::Detail::MapLayout;
using CityGrammar::Detail::MapLegendMark;
using CityGrammar::Detail::MapPlanRoomOf;
using CityGrammar::Detail::MapScaleBarLengthM;
using CityGrammar::Detail::MapScaleOf;
using CityGrammar::Detail::MapText;
using CityGrammar::Detail::MapTextSizesOf;
using CityGrammar::Detail::MapTextWidthMm;
using CityGrammar::Detail::OriginValue;
using CityGrammar::Detail::Paper;
using CityGrammar::Detail::PaperName;
using CityGrammar::Detail::PaperSizeOf;
using CityGrammar::Detail::PlanStyle;
using XmlTree::Element;

namespace {

std::string Text(const std::vector<std::uint8_t>& bytes) {
    return {bytes.begin(), bytes.end()};
}

// How often `part` stands in `text`.
std::size_t Count(std::string_view text, std::string_view part) {
    std::size_t count = 0;
    for (std::size_t at = text.find(part); at != std::string_view::npos;
         at = text.find(part, at + part.size())) {
        ++count;
    }
    return count;
}

// A Plan of an area `widthM` by `heightM` with its south-west corner at (-20, 10): a building, and
// a stroke from (0, 20) to (60, 50) in the layer of the Lots.
Plan SamplePlan(double widthM = 100.0, double heightM = 80.0) {
    Plan plan{
        .mArea = {.mEast = -20.0, .mNorth = 10.0, .mWidthM = widthM, .mHeightM = heightM},
        .mPaper = {.mRed = 0xdf, .mGreen = 0xe5, .mBlue = 0xc3},
    };
    plan.mPoints = {{0.0, 20.0}, {60.0, 50.0}, {10.0, 30.0}, {30.0, 30.0}, {30.0, 40.0}};
    plan.mLines = {{.mFirst = 0, .mCount = 2}, {.mFirst = 2, .mCount = 3}};
    plan.mShapes = {
        Shape{.mKind = ShapeKind::Stroke,
              .mColour = {.mRed = 0xa9, .mGreen = 0x9e, .mBlue = 0x86},
              .mWidthM = 0.4,
              .mLines = {.mFirst = 0, .mCount = 1},
              .mLayer = PlanLayer::Lots},
        Shape{.mKind = ShapeKind::Area,
              .mColour = {.mRed = 0x8c, .mGreen = 0x3f, .mBlue = 0x2f},
              .mLines = {.mFirst = 1, .mCount = 1},
              .mLayer = PlanLayer::Buildings},
    };
    return plan;
}

MapContent SampleContent(Paper paper = Paper::A3) {
    return {.mTitle = "Lindenau",
            .mMainBuildingCount = 1030,
            .mLegend = {{.mName = "Main building", .mColour = {.mRed = 0x8c}},
                        {.mName = "Border of a Lot",
                         .mColour = {.mRed = 0xa9},
                         .mMark = LegendMark::Line}},
            .mOriginValues = {{.mName = "Seed", .mValue = "4"}},
            .mPaper = paper};
}

// The Map's text, or the empty text when it is refused.
std::string MapFile(const Plan& plan, const MapContent& content) {
    const Result<std::vector<std::uint8_t>> map = EncodeMap(plan, content);
    EXPECT_TRUE(map) << map.error().mMessage;
    return map ? Text(*map) : std::string{};
}

// Reads the Map's text as XML into `root`, failing when it isn't well-formed.
void ReadMap(std::string_view text, Element& root) {
    std::variant<Element, std::string> read = XmlTree::Read(text);
    ASSERT_TRUE(std::holds_alternative<Element>(read)) << std::get<std::string>(read);
    root = std::move(std::get<Element>(read));
}

// The texts of the sheet, one for each line, in their order.
std::vector<std::string> SheetTexts(const Element& root) {
    std::vector<std::string> texts;
    for (const Element* text : root.All("text")) {
        texts.push_back(text->mText);
    }
    return texts;
}

double Number(std::string_view text) {
    double value = std::numeric_limits<double>::quiet_NaN();
    const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), value);
    EXPECT_EQ(error, std::errc{}) << text;
    EXPECT_EQ(end, text.data() + text.size()) << text;
    return value;
}

// The numbers of a text such as a viewBox or a path's data, without its letters.
std::vector<double> Numbers(std::string_view text) {
    std::vector<double> numbers;
    std::size_t at = 0;
    while (at < text.size()) {
        const std::size_t end = std::min(text.find(' ', at), text.size());
        const std::string_view word = text.substr(at, end - at);
        if (!word.empty() && word != "M" && word != "L" && word != "Z") {
            numbers.push_back(Number(word));
        }
        at = end + 1;
    }
    return numbers;
}

// The heights and widths a Map's sheet can hold, as a box: its right and lower edges.
double Right(const MapBox& box) {
    return box.mLeftMm + box.mWidthMm;
}

double Bottom(const MapBox& box) {
    return box.mTopMm + box.mHeightMm;
}

// Whether two boxes overlap by more than a nanometre. Lines that follow each other touch, and
// adding up their heights in doubles can make one reach a rounding error into the next.
constexpr double kTouchMm = 1e-6;

bool Overlap(const MapBox& a, const MapBox& b) {
    return a.mLeftMm + kTouchMm < Right(b) && b.mLeftMm + kTouchMm < Right(a) &&
           a.mTopMm + kTouchMm < Bottom(b) && b.mTopMm + kTouchMm < Bottom(a);
}

// Fails unless every text and mark of the column lies inside the column, and none overlaps another.
void ExpectNothingOverlaps(const MapLayout& layout) {
    const MapBox column = MapColumnOf(layout.mPaper);
    std::vector<std::pair<std::string, MapBox>> boxes;
    for (const MapText& text : layout.mTexts) {
        boxes.emplace_back("the text " + text.mText, text.mBox);
    }
    for (std::size_t i = 0; i < layout.mMarks.size(); ++i) {
        boxes.emplace_back(std::format("mark {} of the legend", i + 1), layout.mMarks[i].mBox);
    }
    boxes.emplace_back("the north arrow", layout.mNorthArrow);
    boxes.emplace_back("the scale bar", layout.mScaleBar);
    for (std::size_t i = 0; i < boxes.size(); ++i) {
        const auto& [name, box] = boxes[i];
        EXPECT_GE(box.mLeftMm + kTouchMm, column.mLeftMm) << name;
        EXPECT_LE(Right(box), Right(column) + kTouchMm) << name;
        EXPECT_GE(box.mTopMm + kTouchMm, column.mTopMm) << name;
        EXPECT_LE(Bottom(box), Bottom(column) + kTouchMm) << name;
        for (std::size_t j = i + 1; j < boxes.size(); ++j) {
            EXPECT_FALSE(Overlap(box, boxes[j].second)) << name << " overlaps " << boxes[j].first;
        }
    }
}

// The full column of the spec on `paper`: a title of 200 characters, every line of the coloured
// legend and ten Phases as origin values.
MapContent FullContent(Paper paper) {
    return ExampleMaps::FullContent(ExampleLayout::Example(), PlanStyle::Coloured, paper);
}

// The 64-bit FNV-1a hash of the bytes.
std::uint64_t Fnv1a(std::string_view text) {
    std::uint64_t hash = 0xcbf29ce484222325U;
    for (const char c : text) {
        hash ^= static_cast<std::uint8_t>(c);
        hash *= 0x100000001b3U;
    }
    return hash;
}

} // namespace

TEST(Map, PrintsOnEveryPaperAtItsSizeWithoutAMargin) {
    for (const Paper paper : kPapers) {
        SCOPED_TRACE(std::string(PaperName(paper)));
        const std::string text = MapFile(SamplePlan(), SampleContent(paper));
        Element root;
        ASSERT_NO_FATAL_FAILURE(ReadMap(text, root));
        const auto [width, height] = PaperSizeOf(paper);
        EXPECT_NE(text.find(std::format("@page {{ size: {}mm {}mm; margin: 0; }}", width, height)),
                  std::string::npos)
            << text;
        EXPECT_NE(text.find("print-color-adjust: exact"), std::string::npos);
        const std::vector<const Element*> svgs = root.All("svg");
        ASSERT_FALSE(svgs.empty());
        EXPECT_EQ(svgs.front()->Attribute("width"), std::format("{}mm", width));
        EXPECT_EQ(svgs.front()->Attribute("height"), std::format("{}mm", height));
        EXPECT_EQ(svgs.front()->Attribute("viewBox"), std::format("0 0 {} {}", width, height));
    }
    EXPECT_EQ(PaperSizeOf(Paper::A4).mWidthMm, 297.0);
    EXPECT_EQ(PaperSizeOf(Paper::A4).mHeightMm, 210.0);
    EXPECT_EQ(PaperSizeOf(Paper::A3).mWidthMm, 420.0);
    EXPECT_EQ(PaperSizeOf(Paper::A3).mHeightMm, 297.0);
    EXPECT_EQ(PaperSizeOf(Paper::A2).mWidthMm, 594.0);
    EXPECT_EQ(PaperSizeOf(Paper::A2).mHeightMm, 420.0);
    EXPECT_EQ(PaperSizeOf(Paper::A1).mWidthMm, 841.0);
    EXPECT_EQ(PaperSizeOf(Paper::A1).mHeightMm, 594.0);
    EXPECT_EQ(PaperSizeOf(Paper::A0).mWidthMm, 1189.0);
    EXPECT_EQ(PaperSizeOf(Paper::A0).mHeightMm, 841.0);
}

TEST(Map, FramesThePlanInTheLeftFourFifthsAndPutsTheColumnBesideIt) {
    // A3: 400 mm inside the margins, 320 of them for the frame, the column 6 mm beside it.
    const MapBox frame = MapFrameOf(Paper::A3);
    EXPECT_EQ(frame.mLeftMm, 10.0);
    EXPECT_EQ(frame.mTopMm, 10.0);
    EXPECT_EQ(frame.mWidthMm, 320.0);
    EXPECT_EQ(frame.mHeightMm, 277.0);
    const MapBox room = MapPlanRoomOf(Paper::A3);
    EXPECT_DOUBLE_EQ(room.mLeftMm, 10.3);
    EXPECT_DOUBLE_EQ(room.mWidthMm, 319.4);
    EXPECT_DOUBLE_EQ(room.mHeightMm, 276.4);
    const MapBox column = MapColumnOf(Paper::A3);
    EXPECT_EQ(column.mLeftMm, 336.0);
    EXPECT_EQ(column.mWidthMm, 74.0);
    EXPECT_EQ(column.mTopMm, 10.0);
    EXPECT_EQ(column.mHeightMm, 277.0);

    const std::string text = MapFile(SamplePlan(), SampleContent());
    // The frame is 0.3 mm wide, inside its outer edge, and filled with the Plan's paper.
    EXPECT_NE(text.find("<rect x=\"10.15\" y=\"10.15\" width=\"319.7\" height=\"276.7\" "
                        "fill=\"#dfe5c3\" stroke=\"#1d1d1d\" stroke-width=\"0.3\"/>"),
              std::string::npos)
        << text;
}

TEST(Map, TakesTheLargestScaleAtWhichThePlanFits) {
    std::size_t checked = 0;
    for (const Paper paper : kPapers) {
        const MapBox room = MapPlanRoomOf(paper);
        for (std::size_t i = 0; i < kMapScales.size(); ++i) {
            const double scale = kMapScales[i];
            SCOPED_TRACE(std::format("{} at 1 : {}", PaperName(paper), scale));
            const double widthM = room.mWidthMm * scale / 1000.0;
            const double heightM = room.mHeightMm * scale / 1000.0;
            // Only just fits, one way or the other, and the file says so.
            for (const auto& [plan, name] :
                 {std::pair{SamplePlan(widthM, 10.0), "wide"},
                  std::pair{SamplePlan(10.0, heightM), "high"},
                  std::pair{SamplePlan(widthM, heightM), "wide and high"}}) {
                EXPECT_EQ(MapScaleOf(plan.mArea, paper), scale) << name;
            }
            const Plan fits = SamplePlan(widthM, heightM);
            const std::string text = MapFile(fits, SampleContent(paper));
            const auto scaleText = [&](double shown) {
                return std::format(">1 : {} on {}<",
                                   shown >= 1000.0
                                       ? std::format("{},{:03}", static_cast<int>(shown) / 1000,
                                                     static_cast<int>(shown) % 1000)
                                       : std::format("{}", shown),
                                   PaperName(paper));
            };
            EXPECT_EQ(Count(text, scaleText(scale)), 1U) << scaleText(scale);

            // 1 m too wide or too high takes the next scale, and the file says so, or doesn't fit
            // at all, which RefusesAPlanThatDoesNotFitEvenAtTheSmallestScaleAndNamesThePaper reads.
            const std::optional<double> next =
                i + 1 < kMapScales.size() ? std::optional(kMapScales[i + 1]) : std::nullopt;
            for (const auto& [plan, name] :
                 {std::pair{SamplePlan(widthM + 1.0, 10.0), "1 m too wide"},
                  std::pair{SamplePlan(10.0, heightM + 1.0), "1 m too high"}}) {
                EXPECT_EQ(MapScaleOf(plan.mArea, paper), next) << name;
                if (next) {
                    EXPECT_EQ(Count(MapFile(plan, SampleContent(paper)), scaleText(*next)), 1U)
                        << name;
                }
            }
            ++checked;
        }
    }
    EXPECT_EQ(checked, kPapers.size() * kMapScales.size());
}

TEST(Map, RefusesAPlanThatDoesNotFitEvenAtTheSmallestScaleAndNamesThePaper) {
    for (const Paper paper : kPapers) {
        const MapBox room = MapPlanRoomOf(paper);
        const double widthM = room.mWidthMm * 25000.0 / 1000.0;
        const double heightM = room.mHeightMm * 25000.0 / 1000.0;
        for (const Plan& plan : {SamplePlan(widthM + 1.0, 10.0), SamplePlan(10.0, heightM + 1.0)}) {
            const Result<std::vector<std::uint8_t>> map = EncodeMap(plan, SampleContent(paper));
            ASSERT_FALSE(map);
            EXPECT_EQ(map.error().mCode, ErrorCode::OutOfRange);
            EXPECT_NE(map.error().mMessage.find(
                          std::format("on {} even at 1 : 25,000", PaperName(paper))),
                      std::string::npos)
                << map.error().mMessage;
        }
        EXPECT_TRUE(EncodeMap(SamplePlan(widthM, heightM), SampleContent(paper)));
    }
}

TEST(Map, HasAScaleBarOfTheRightLengthForEveryScaleAndPaper) {
    // The longest of 10, 20, 50, 100, 200, 500 and 1,000 m that takes at most four fifths of the
    // column: 49.4 mm wide on A4, 74 on A3, 108.8 on A2, 158.2 on A1 and 227.8 on A0. Worked out
    // by hand, for each scale from 1 : 500 to 1 : 25,000.
    const std::array<std::array<double, 8>, 5> expected{{
        {10, 20, 50, 50, 100, 200, 500, 500},
        {20, 50, 100, 100, 200, 500, 1000, 1000},
        {20, 50, 100, 200, 200, 500, 1000, 1000},
        {50, 100, 200, 200, 500, 1000, 1000, 1000},
        {50, 100, 200, 200, 500, 1000, 1000, 1000},
    }};
    std::size_t checked = 0;
    for (std::size_t p = 0; p < kPapers.size(); ++p) {
        const Paper paper = kPapers[p];
        const MapBox room = MapPlanRoomOf(paper);
        for (std::size_t s = 0; s < kMapScales.size(); ++s) {
            const double scale = kMapScales[s];
            SCOPED_TRACE(std::format("{} at 1 : {}", PaperName(paper), scale));
            EXPECT_EQ(MapScaleBarLengthM(scale, paper), expected[p][s]);
            // A Plan that fills the frame at this scale gets this bar, this many millimetres
            // wide.
            const Result<MapLayout> layout = LayOutMap(
                SamplePlan(room.mWidthMm * scale / 1000.0, 10.0).mArea, SampleContent(paper));
            ASSERT_TRUE(layout) << layout.error().mMessage;
            EXPECT_EQ(layout->mScale, scale);
            EXPECT_EQ(layout->mScaleBarM, expected[p][s]);
            EXPECT_NEAR(layout->mScaleBar.mWidthMm, expected[p][s] * 1000.0 / scale, 1e-9);
            EXPECT_LE(layout->mScaleBar.mWidthMm, MapColumnOf(paper).mWidthMm * 0.8);
            ++checked;
        }
    }
    EXPECT_EQ(checked, 40U);
    EXPECT_EQ(kMapScaleBarLengthsM.size(), 7U);
}

TEST(Map, HasAScaleBarOf100MetresAnd40MillimetresAt1To2500OnA3) {
    const MapBox room = MapPlanRoomOf(Paper::A3);
    const Plan plan = SamplePlan(room.mWidthMm * 2.5, 100.0);
    const Result<MapLayout> layout = LayOutMap(plan.mArea, SampleContent());
    ASSERT_TRUE(layout) << layout.error().mMessage;
    EXPECT_EQ(layout->mScale, 2500.0);
    EXPECT_EQ(layout->mScaleBarM, 100.0);
    EXPECT_DOUBLE_EQ(layout->mScaleBar.mWidthMm, 40.0);
    const std::string text = MapFile(plan, SampleContent());
    EXPECT_EQ(Count(text, ">100 m<"), 1U);
    EXPECT_EQ(Count(text, ">1 : 2,500 on A3<"), 1U);
    EXPECT_NE(text.find(std::format("width=\"40\" height=\"{}\"", layout->mScaleBar.mHeightMm)),
              std::string::npos)
        << text;
}

TEST(Map, PutsThePointsOfThePlanAtTheirPlaceOnThePaperToAHundredthOfAMillimetre) {
    // 300 m by 200 m fits on A3 at 1 : 1,000.
    const Plan plan = SamplePlan(300.0, 200.0);
    const std::string text = MapFile(plan, SampleContent());
    Element root;
    ASSERT_NO_FATAL_FAILURE(ReadMap(text, root));
    const std::vector<const Element*> svgs = root.All("svg");
    ASSERT_EQ(svgs.size(), 2U);
    const Element& nested = *svgs[1];
    const double x = Number(nested.Attribute("x").value_or(""));
    const double y = Number(nested.Attribute("y").value_or(""));
    const double width = Number(nested.Attribute("width").value_or(""));
    const double height = Number(nested.Attribute("height").value_or(""));
    const std::vector<double> viewBox = Numbers(nested.Attribute("viewBox").value_or(""));
    ASSERT_EQ(viewBox.size(), 4U);
    EXPECT_EQ(nested.Attribute("preserveAspectRatio"), "none");

    // The stroke of the Lots, from (0, 20) to (60, 50).
    const std::vector<const Element*> paths = nested.All("path");
    ASSERT_FALSE(paths.empty());
    const std::vector<double> line = Numbers(paths.front()->Attribute("d").value_or(""));
    ASSERT_EQ(line.size(), 4U);
    const auto onPaper = [&](double svgX, double svgY) {
        return std::pair{x + ((svgX - viewBox[0]) * width / viewBox[2]),
                         y + ((svgY - viewBox[1]) * height / viewBox[3])};
    };
    const auto [x0, y0] = onPaper(line[0], line[1]);
    const auto [x1, y1] = onPaper(line[2], line[3]);
    // 30 m north and 60 m east, at 1 : 1,000: 30 mm up and 60 mm to the right.
    EXPECT_NEAR(x1 - x0, 60.0, 0.01);
    EXPECT_NEAR(y1 - y0, -30.0, 0.01);
    EXPECT_NEAR(std::sqrt(((x1 - x0) * (x1 - x0)) + ((y1 - y0) * (y1 - y0))),
                std::sqrt((60.0 * 60.0) + (30.0 * 30.0)), 0.01);

    // The Plan stands in the middle of the frame: its area's middle, (130, 110), at the frame's.
    const MapBox frame = MapFrameOf(Paper::A3);
    const auto [middleX, middleY] = onPaper(130.0, -110.0);
    EXPECT_NEAR(middleX, frame.mLeftMm + (frame.mWidthMm / 2.0), 0.01);
    EXPECT_NEAR(middleY, frame.mTopMm + (frame.mHeightMm / 2.0), 0.01);
    // (0, 20) lies 20 m east of the western edge and 190 m south of the northern one.
    const MapBox room = MapPlanRoomOf(Paper::A3);
    EXPECT_NEAR(x0, room.mLeftMm + ((room.mWidthMm - 300.0) / 2.0) + 20.0, 0.01);
    EXPECT_NEAR(y0, room.mTopMm + ((room.mHeightMm - 200.0) / 2.0) + 190.0, 0.01);
}

TEST(Map, KeepsTheShapesOfThePlanInGroupsByLayerAsTheSvgDoes) {
    const Plan plan = SamplePlan();
    const std::string map = MapFile(plan, SampleContent());
    const Result<std::vector<std::uint8_t>> svg = EncodeSvg(plan, 64);
    ASSERT_TRUE(svg);
    const std::string svgText = Text(*svg);
    // Everything from the first group to the last one's end is the same in both.
    const std::size_t first = svgText.find("<g id=");
    const std::size_t last = svgText.rfind("</g>\n") + 5;
    ASSERT_NE(first, std::string::npos);
    const std::string groups = svgText.substr(first, last - first);
    EXPECT_NE(map.find(groups), std::string::npos) << map;
    EXPECT_EQ(Count(map, "inkscape:groupmode=\"layer\""), 2U);
}

TEST(Map, ShowsATitleAsItWasTypedAndAddsNoElement) {
    MapContent content = SampleContent();
    content.mTitle = R"(</title><script>alert(1)</script> & "Müller's" <b>)";
    content.mOriginValues = {{.mName = "<i>Seed</i>", .mValue = "4 & \"5\""}};
    content.mLegend = {{.mName = "<b>Main</b> building"}};
    const std::string text = MapFile(SamplePlan(), content);
    Element root;
    ASSERT_NO_FATAL_FAILURE(ReadMap(text, root));
    EXPECT_TRUE(root.All("script").empty());
    EXPECT_TRUE(root.All("b").empty());
    EXPECT_TRUE(root.All("i").empty());
    EXPECT_EQ(Count(text, "<script"), 0U);
    const std::vector<const Element*> titles = root.All("title");
    ASSERT_EQ(titles.size(), 1U);
    EXPECT_EQ(titles.front()->mText, content.mTitle);

    // On the sheet the title's lines give it back, but for the spaces where they break and the
    // breaks inside a word too long for a line.
    std::string sheetTitle;
    for (const Element* line : root.All("text")) {
        if (line->Attribute("font-weight") == "bold") {
            sheetTitle += line->mText;
        }
    }
    std::string withoutSpaces = content.mTitle;
    std::erase(withoutSpaces, ' ');
    std::erase(sheetTitle, ' ');
    EXPECT_EQ(sheetTitle, withoutSpaces);
    const std::vector<std::string> texts = SheetTexts(root);
    EXPECT_NE(std::ranges::find(texts, "<i>Seed</i>: 4 & \"5\""), texts.end());
    EXPECT_NE(std::ranges::find(texts, "<b>Main</b> building"), texts.end());
}

TEST(Map, LeavesOutControlCharacters) {
    MapContent content = SampleContent();
    content.mTitle = "Linde\tnau\x01\x7f\u0085!";
    content.mOriginValues = {{.mName = "Se\ned", .mValue = "4\r"}};
    const std::string text = MapFile(SamplePlan(), content);
    Element root;
    ASSERT_NO_FATAL_FAILURE(ReadMap(text, root));
    EXPECT_EQ(root.All("title").front()->mText, "Lindenau!");
    const std::vector<std::string> texts = SheetTexts(root);
    EXPECT_NE(std::ranges::find(texts, "Lindenau!"), texts.end());
    EXPECT_NE(std::ranges::find(texts, "Seed: 4"), texts.end());
    EXPECT_EQ(Count(text, "\t"), 0U);
    EXPECT_EQ(Count(text, "\r"), 0U);
}

// XML 1.0 allows neither U+FFFE nor U+FFFF, though they are valid UTF-8, so the file leaves them
// out as it does control characters, and stays well-formed.
TEST(Map, LeavesOutWhatXmlDoesNotAllow) {
    MapContent content = SampleContent();
    content.mTitle = "Lin\uFFFEde\uFFFFnau";
    content.mLegend.front().mName = "Main\uFFFF building";
    const std::string text = MapFile(SamplePlan(), content);
    EXPECT_EQ(Count(text, "\xEF\xBF\xBE"), 0U);
    EXPECT_EQ(Count(text, "\xEF\xBF\xBF"), 0U);
    Element root;
    ASSERT_NO_FATAL_FAILURE(ReadMap(text, root));
    EXPECT_EQ(root.All("title").front()->mText, "Lindenau");
    const std::vector<std::string> texts = SheetTexts(root);
    EXPECT_NE(std::ranges::find(texts, "Lindenau"), texts.end());
    EXPECT_NE(std::ranges::find(texts, "Main building"), texts.end());
}

TEST(Map, NeedsNothingFromOutsideTheFile) {
    const std::string text =
        MapFile(DrawLayout(ExampleLayout::Example(), nullptr, DrawOptions{.mScaleBar = false}),
                FullContent(Paper::A3));
    EXPECT_EQ(Count(text, "script"), 0U);
    // Its only http is in the names of the SVG and Inkscape formats.
    EXPECT_EQ(Count(text, "http"),
              Count(text, "\"http://www.w3.org/2000/svg\"") +
                  Count(text, "\"http://www.inkscape.org/namespaces/inkscape\""));
    EXPECT_EQ(Count(text, "http"), 2U);
    for (const std::string_view outside :
         {"<link", "<img", "<image", "<object", "<iframe", "src=", "href", "url(", "@import",
          "@font-face", "file:", "//", "\\", ":/", "/home", "/tmp", "C:"}) {
        const std::size_t found = Count(text, outside);
        // The names of the formats hold two of each.
        const std::size_t inNames =
            std::string_view(outside) == "//" || std::string_view(outside) == ":/" ? 2U : 0U;
        EXPECT_EQ(found, inNames) << outside;
    }
    EXPECT_NE(text.find("font-family=\"sans-serif\""), std::string::npos);
    EXPECT_NE(text.find("<html lang=\"en\">"), std::string::npos);
    EXPECT_NE(text.find("<meta charset=\"utf-8\"/>"), std::string::npos);
}

TEST(Map, ShowsTheSheetWhiteOnGreyNoWiderThanTheWindow) {
    const std::string text = MapFile(SamplePlan(), SampleContent(Paper::A2));
    EXPECT_NE(text.find("body { margin: 0; padding: 2vw; background: #808080; }"),
              std::string::npos);
    EXPECT_NE(text.find("width: 100%; max-width: 594mm; height: auto; background: #ffffff;"),
              std::string::npos);
}

TEST(Map, WritesNumbersWithACommaForThousands) {
    MapContent content = SampleContent(Paper::A0);
    const MapBox room = MapPlanRoomOf(Paper::A0);
    const Plan plan = SamplePlan(room.mWidthMm * 25.0, 100.0);
    for (const auto& [count, expected] :
         {std::pair<std::uint64_t, std::string>{0, "0 Main Buildings"},
          {1, "1 Main Building"},
          {999, "999 Main Buildings"},
          {1030, "1,030 Main Buildings"},
          {1234567, "1,234,567 Main Buildings"}}) {
        content.mMainBuildingCount = count;
        const std::string text = MapFile(plan, content);
        EXPECT_EQ(Count(text, ">" + expected + "<"), 1U) << expected;
        EXPECT_EQ(Count(text, ">1 : 25,000 on A0<"), 1U);
        EXPECT_EQ(Count(text, ">1,000 m<"), 1U);
    }
}

TEST(Map, SizesItsTextByThePaperButNeverBelow2Millimetres) {
    const auto a3 = MapTextSizesOf(Paper::A3);
    EXPECT_EQ(a3.mTitleMm, 7.0);
    EXPECT_EQ(a3.mLegendMm, 3.5);
    EXPECT_EQ(a3.mOriginMm, 2.5);
    const auto a4 = MapTextSizesOf(Paper::A4);
    EXPECT_DOUBLE_EQ(a4.mTitleMm, 7.0 * 210.0 / 297.0);
    EXPECT_DOUBLE_EQ(a4.mLegendMm, 3.5 * 210.0 / 297.0);
    EXPECT_EQ(a4.mOriginMm, 2.0);
    const auto a0 = MapTextSizesOf(Paper::A0);
    EXPECT_DOUBLE_EQ(a0.mTitleMm, 7.0 * 841.0 / 297.0);
    EXPECT_DOUBLE_EQ(a0.mOriginMm, 2.5 * 841.0 / 297.0);

    const Result<MapLayout> layout = LayOutMap(SamplePlan().mArea, SampleContent());
    ASSERT_TRUE(layout);
    ASSERT_FALSE(layout->mTexts.empty());
    EXPECT_EQ(layout->mTexts.front().mSizeMm, 7.0);
    EXPECT_TRUE(layout->mTexts.front().mBold);
    EXPECT_EQ(layout->mTexts.back().mSizeMm, 2.5);
    EXPECT_EQ(layout->mTexts.back().mText, "Seed: 4");
}

TEST(Map, ListsTheColumnFromTheTitleDownToTheOriginValues) {
    const Result<MapLayout> layout = LayOutMap(SamplePlan().mArea, SampleContent());
    ASSERT_TRUE(layout);
    std::vector<std::string> texts;
    for (const MapText& text : layout->mTexts) {
        texts.push_back(text.mText);
    }
    EXPECT_EQ(texts, (std::vector<std::string>{"Lindenau", "1,030 Main Buildings", "Main building",
                                               "Border of a Lot", "N", "20 m", "1 : 500 on A3",
                                               "Seed: 4"}));
    ASSERT_EQ(layout->mMarks.size(), 2U);
    EXPECT_EQ(layout->mMarks[1].mMark, LegendMark::Line);
    // The north arrow and the scale bar stand at the bottom, above the scale and the origin
    // values, and the N over the arrow.
    EXPECT_LT(Bottom(layout->mTexts[4].mBox), layout->mNorthArrow.mTopMm + 1e-9);
    EXPECT_LT(Bottom(layout->mNorthArrow), layout->mScaleBar.mTopMm);
    EXPECT_LT(Bottom(layout->mScaleBar), layout->mTexts[5].mBox.mTopMm);
    EXPECT_DOUBLE_EQ(Bottom(layout->mTexts.back().mBox), Bottom(MapColumnOf(Paper::A3)));
    ExpectNothingOverlaps(*layout);

    // The file draws the same.
    const std::string text = MapFile(SamplePlan(), SampleContent());
    Element root;
    ASSERT_NO_FATAL_FAILURE(ReadMap(text, root));
    EXPECT_EQ(SheetTexts(root), texts);
}

TEST(Map, FitsTheFullColumnOnA4WithoutAnOverlap) {
    const MapContent content = FullContent(Paper::A4);
    ASSERT_EQ(std::ranges::count_if(
                  content.mTitle,
                  [](char byte) { return (static_cast<unsigned char>(byte) & 0xC0U) != 0x80U; }),
              200);
    ASSERT_EQ(content.mLegend.size(), 18U);
    const Plan plan =
        DrawLayout(ExampleLayout::Example(), nullptr, DrawOptions{.mScaleBar = false});
    const Result<MapLayout> layout = LayOutMap(plan.mArea, content);
    ASSERT_TRUE(layout) << layout.error().mMessage;
    ExpectNothingOverlaps(*layout);
    EXPECT_EQ(layout->mMarks.size(), 18U);

    const std::string text = MapFile(plan, content);
    Element root;
    ASSERT_NO_FATAL_FAILURE(ReadMap(text, root));
    std::vector<std::string> laidOut;
    for (const MapText& line : layout->mTexts) {
        laidOut.push_back(line.mText);
    }
    EXPECT_EQ(SheetTexts(root), laidOut);
    // A value may go on in the next line at a space, so the lines are joined at spaces again.
    std::string joined;
    for (const std::string& line : laidOut) {
        joined += line;
        joined += ' ';
    }
    for (const OriginValue& value : content.mOriginValues) {
        EXPECT_NE(joined.find(value.mName + ": " + value.mValue + ' '), std::string::npos)
            << value.mName;
    }
}

TEST(Map, PutsOriginValuesThenTheLegendInTwoColumnsBeforeTheTextGetsSmaller) {
    // More and more origin values, until the column can't hold them.
    MapContent content = FullContent(Paper::A4);
    content.mOriginValues.clear();
    const PlanArea area = SamplePlan().mArea;
    std::vector<std::tuple<std::int32_t, std::int32_t, bool>> steps;
    std::optional<std::string> refused;
    for (int i = 0; i < 400 && !refused; ++i) {
        content.mOriginValues.push_back(
            {.mName = std::format("Phase {}", i + 1), .mValue = "Gründerzeit"});
        const Result<MapLayout> layout = LayOutMap(area, content);
        if (!layout) {
            refused = layout.error().mMessage;
            EXPECT_EQ(layout.error().mCode, ErrorCode::OutOfRange);
            break;
        }
        ExpectNothingOverlaps(*layout);
        const std::tuple step{layout->mLegendColumns, layout->mOriginColumns,
                              layout->mTextScale < 1.0};
        if (steps.empty() || steps.back() != step) {
            steps.push_back(step);
        }
    }
    ASSERT_GE(steps.size(), 4U);
    EXPECT_EQ(steps[0], std::tuple(1, 1, false));
    EXPECT_EQ(steps[1], std::tuple(1, 2, false));
    EXPECT_EQ(steps[2], std::tuple(2, 2, false));
    EXPECT_EQ(std::get<2>(steps[3]), true);
    ASSERT_TRUE(refused.has_value());
    EXPECT_NE(refused->find("on A4"), std::string::npos) << *refused;
}

TEST(Map, BreaksALongTextAtSpacesAndALongWordWhereItMust) {
    MapContent content = SampleContent();
    content.mTitle = std::string(120, 'W') + " Stadt";
    const Result<MapLayout> layout = LayOutMap(SamplePlan().mArea, content);
    ASSERT_TRUE(layout);
    std::string title;
    std::size_t lines = 0;
    for (const MapText& text : layout->mTexts) {
        if (text.mBold) {
            title += text.mText;
            ++lines;
        }
    }
    // The last piece of the long word shares its line with the short one.
    EXPECT_EQ(title, std::string(120, 'W') + " Stadt");
    EXPECT_GT(lines, 2U);
    ExpectNothingOverlaps(*layout);
}

// A word too long for a line breaks between two characters as a reader sees them.
TEST(Map, NeverBreaksALetterFromItsAccentNorAnEmojiInTwo) {
    const std::string accent = "\u0308";
    const std::string flag = "\U0001F1E9\U0001F1EA";
    const std::string family = "\U0001F468\u200D\U0001F469\u200D\U0001F467";
    const std::string thumb = "\U0001F44D\U0001F3FD";
    const std::string keycap = "1\uFE0F\u20E3";
    std::size_t broken = 0;
    for (const std::string& character : {"a" + accent, flag, family, thumb, keycap}) {
        // Letters before it move the end of the line across every place inside it.
        for (std::size_t before = 0; before < 16; ++before) {
            SCOPED_TRACE(std::format("{} after {} letters", character, before));
            MapContent content = SampleContent();
            content.mTitle = std::string(before, 'n');
            for (int i = 0; i < 20; ++i) {
                content.mTitle += character;
            }
            const Result<MapLayout> layout = LayOutMap(SamplePlan().mArea, content);
            ASSERT_TRUE(layout) << layout.error().mMessage;
            std::string title;
            std::size_t lines = 0;
            for (const MapText& text : layout->mTexts) {
                if (!text.mBold) {
                    continue;
                }
                title += text.mText;
                ++lines;
                // Nothing but letters and whole characters.
                const std::size_t letters =
                    std::min(text.mText.find_first_not_of('n'), text.mText.size());
                const std::string rest = text.mText.substr(letters);
                EXPECT_EQ(Count(rest, character) * character.size(), rest.size()) << text.mText;
            }
            EXPECT_EQ(title, content.mTitle);
            broken += lines > 1 ? 1 : 0;
        }
    }
    EXPECT_EQ(broken, 5U * 16U);
}

TEST(Map, KeepsALineOfEmojiInsideTheColumn) {
    MapContent content = SampleContent();
    content.mTitle.clear();
    for (int i = 0; i < 12; ++i) {
        content.mTitle += "\U0001F3E0";
    }
    const Result<MapLayout> layout = LayOutMap(SamplePlan().mArea, content);
    ASSERT_TRUE(layout) << layout.error().mMessage;
    std::size_t emoji = 0;
    for (const MapText& text : layout->mTexts) {
        if (text.mBold) {
            const std::size_t inLine = Count(text.mText, "\U0001F3E0");
            // In Segoe UI Emoji, one is 1.373 of its height wide.
            EXPECT_LE(static_cast<double>(inLine) * 1.373 * text.mSizeMm,
                      MapColumnOf(Paper::A3).mWidthMm);
            emoji += inLine;
        }
    }
    EXPECT_EQ(emoji, 12U);
}

TEST(Map, MeasuresTextAsWideAsInTheWidestUsualFont) {
    // The widest character of each class, as wide as DejaVu Sans, Arial or Segoe UI has it,
    // whichever is widest, in the usual weight and in bold.
    struct Width {
        std::string_view mText;
        double mEm;
        double mBoldEm;
    };
    for (const auto& [text, em, boldEm] :
         {Width{" ", 0.318, 0.348}, Width{"I", 0.295, 0.372}, Width{"|", 0.337, 0.365},
          Width{"!", 0.401, 0.456}, Width{":", 0.337, 0.400}, Width{"r", 0.411, 0.493},
          Width{"0", 0.636, 0.696}, Width{"{", 0.636, 0.712}, Width{"b", 0.635, 0.716},
          Width{"E", 0.667, 0.683}, Width{"P", 0.667, 0.733}, Width{"S", 0.667, 0.720},
          Width{"O", 0.787, 0.850}, Width{"&", 0.801, 0.872}, Width{"^", 0.838, 0.838},
          Width{"W", 0.989, 1.103}, Width{"@", 1.016, 1.000}}) {
        EXPECT_GE(MapTextWidthMm(text, 1.0, false), em) << text;
        EXPECT_GE(MapTextWidthMm(text, 1.0, true), boldEm) << text;
    }
    // An emoji of Segoe UI Emoji, alone and made from a digit.
    EXPECT_GE(MapTextWidthMm("\U0001F3E0", 1.0, false), 1.373);
    EXPECT_GE(MapTextWidthMm("1\uFE0F\u20E3", 1.0, false), 1.373);
    EXPECT_DOUBLE_EQ(MapTextWidthMm("ii", 2.0, false), 2.0 * 2.0 * MapTextWidthMm("i", 1.0, false));
    EXPECT_GT(MapTextWidthMm("m", 1.0, true), MapTextWidthMm("m", 1.0, false));
    EXPECT_EQ(MapTextWidthMm("ü", 1.0, false), 1.0);
    // An accent of its own takes no room.
    EXPECT_EQ(MapTextWidthMm("u\u0308", 1.0, false), MapTextWidthMm("u", 1.0, false));
    EXPECT_EQ(MapTextWidthMm("", 1.0, false), 0.0);
}

TEST(Map, ReturnsTheSvgsErrorForAPlanThatBreaksItsRules) {
    Plan plan = SamplePlan();
    plan.mPoints[1].mEast = std::numeric_limits<double>::infinity();
    const Result<std::vector<std::uint8_t>> svg = EncodeSvg(plan, 64);
    ASSERT_FALSE(svg);
    const Result<std::vector<std::uint8_t>> map = EncodeMap(plan, SampleContent());
    ASSERT_FALSE(map);
    EXPECT_EQ(map.error().mCode, svg.error().mCode);
    EXPECT_EQ(map.error().mMessage, svg.error().mMessage);

    Plan split = SamplePlan();
    split.mShapes.push_back(split.mShapes.front());
    const Result<std::vector<std::uint8_t>> splitMap = EncodeMap(split, SampleContent());
    ASSERT_FALSE(splitMap);
    EXPECT_EQ(splitMap.error().mCode, ErrorCode::FileWriteFailed);
    EXPECT_EQ(splitMap.error().mMessage, EncodeSvg(split, 64).error().mMessage);
}

TEST(Map, SaysWhichTextIsNotValidUtf8) {
    const std::string bad = "Linden\xC3\x28u";
    const auto expectRefused = [&](const MapContent& content, std::string_view which) {
        const Result<std::vector<std::uint8_t>> map = EncodeMap(SamplePlan(), content);
        ASSERT_FALSE(map);
        EXPECT_EQ(map.error().mCode, ErrorCode::OutOfRange);
        EXPECT_EQ(map.error().mMessage, std::string(which) + " isn't valid UTF-8");
    };
    MapContent title = SampleContent();
    title.mTitle = bad;
    expectRefused(title, "The title of the Map");
    MapContent legend = SampleContent();
    legend.mLegend[1].mName = bad;
    expectRefused(legend, "The name of line 2 of the legend");
    MapContent name = SampleContent();
    name.mOriginValues[0].mName = bad;
    expectRefused(name, "The name of origin value 1");
    MapContent value = SampleContent();
    value.mOriginValues[0].mValue = bad;
    expectRefused(value, "The value of origin value 1");
}

TEST(Map, IsWellFormedXmlInEveryStyleAndOnEveryPaper) {
    const auto layout = ExampleLayout::Example();
    std::size_t checked = 0;
    for (const PlanStyle style : {PlanStyle::Coloured, PlanStyle::BlackPlan, PlanStyle::ByEra}) {
        const Plan plan =
            DrawLayout(layout, nullptr, DrawOptions{.mStyle = style, .mScaleBar = false});
        for (const Paper paper : kPapers) {
            MapContent content = FullContent(paper);
            content.mLegend = LegendOf(layout, style);
            const std::string text = MapFile(plan, content);
            Element root;
            ASSERT_NO_FATAL_FAILURE(ReadMap(text, root));
            EXPECT_EQ(root.mName, "html");
            // One mark for each line of the legend, with its name. A long legend stands in two
            // columns, where a long name goes on in the next line at a space, so the texts are
            // joined at spaces again.
            std::string joined;
            for (const std::string& piece : SheetTexts(root)) {
                joined += piece;
                joined += ' ';
            }
            for (const LegendLine& line : content.mLegend) {
                EXPECT_NE(joined.find(line.mName + ' '), std::string::npos) << line.mName;
            }
            ++checked;
        }
    }
    EXPECT_EQ(checked, 15U);
}

TEST(Map, GivesTheSameBytesOnEverySystem) {
    // Pinned on Linux; Windows must give the same. When the Map changes on purpose, write the new
    // hash and length here.
    const Plan plan =
        DrawLayout(ExampleLayout::Example(), nullptr, DrawOptions{.mScaleBar = false});
    const std::string text = MapFile(plan, FullContent(Paper::A4));
    EXPECT_EQ(text.size(), 12412U);
    EXPECT_EQ(Fnv1a(text), 0x29fc839448e11810U) << std::format("{:#x}", Fnv1a(text));
    EXPECT_EQ(MapFile(plan, FullContent(Paper::A4)), text);
}
