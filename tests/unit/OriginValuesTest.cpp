#include "unit/Export/XmlTree.hpp"
#include "unit/XmlChecks.hpp"

#include <CityGrammar/Colour.hpp>
#include <CityGrammar/Plan.hpp>
#include <CityGrammar/Result.hpp>

#include <gtest/gtest.h>

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

#include <lodepng.h>

using CityGrammar::EncodePng;
using CityGrammar::EncodeSvg;
using CityGrammar::ErrorCode;
using CityGrammar::OriginValue;
using CityGrammar::Plan;
using CityGrammar::PlanImage;
using CityGrammar::PlanLayer;
using CityGrammar::RasterisePlan;
using CityGrammar::Result;
using CityGrammar::Rgba8;
using CityGrammar::Shape;
using CityGrammar::ShapeKind;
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

// A Plan of a 200 m by 100 m area: a red triangle, then a stroke of two lines, one of them a dot,
// at half opacity. With layers, the triangle is in `blocks` and the stroke in `lots`.
Plan SamplePlan(bool withLayers) {
    Plan plan{
        .mArea = {.mEast = -100.0, .mNorth = -50.0, .mWidthM = 200.0, .mHeightM = 100.0},
        .mPaper = {.mRed = 0xf7, .mGreen = 0xf4, .mBlue = 0xec},
    };
    plan.mPoints = {{0.0, 0.0}, {10.0, 0.0}, {0.0, 10.0}, {1.0, 2.0}, {3.0, 4.0}, {5.0, 5.0}};
    plan.mLines = {
        {.mFirst = 0, .mCount = 3}, {.mFirst = 3, .mCount = 2}, {.mFirst = 5, .mCount = 1}};
    plan.mShapes = {
        Shape{.mKind = ShapeKind::Area,
              .mColour = {.mRed = 0xff, .mGreen = 0x00, .mBlue = 0x00},
              .mLines = {.mFirst = 0, .mCount = 1}},
        Shape{.mKind = ShapeKind::Stroke,
              .mColour = {.mRed = 0x12, .mGreen = 0x34, .mBlue = 0x56},
              .mWidthM = 1.5,
              .mLines = {.mFirst = 1, .mCount = 2},
              .mOpacity = 0.5},
    };
    if (withLayers) {
        plan.mShapes[0].mLayer = PlanLayer::Blocks;
        plan.mShapes[1].mLayer = PlanLayer::Lots;
    }
    return plan;
}

// A picture of 3 by 2 pixels, each of another colour.
PlanImage SampleImage() {
    PlanImage image{.mWidth = 3, .mHeight = 2};
    for (std::uint8_t i = 0; i < 6; ++i) {
        image.mPixels.push_back(Rgba8{.mRed = static_cast<std::uint8_t>(i * 40),
                                      .mGreen = static_cast<std::uint8_t>(250 - i),
                                      .mBlue = 7,
                                      .mAlpha = 255});
    }
    return image;
}

// The SVGs of SamplePlan without and with layers, and the PNG of SampleImage, as they were before
// origin values existed.
constexpr std::string_view kSvgWithoutLayers =
    R"(<?xml version="1.0" encoding="UTF-8"?>
<svg xmlns="http://www.w3.org/2000/svg" version="1.1" width="64" height="32" viewBox="-100 -50 200 100">
<rect x="-100" y="-50" width="200" height="100" fill="#f7f4ec"/>
<path fill="#ff0000" fill-rule="evenodd" d="M 0 0 L 10 0 L 0 -10 Z"/>
<path fill="none" stroke="#123456" stroke-width="1.5" stroke-opacity="0.5" stroke-linecap="round" stroke-linejoin="round" d="M 1 -2 L 3 -4 M 5 -5 L 5 -5"/>
</svg>
)";

constexpr std::string_view kSvgWithLayers =
    R"(<?xml version="1.0" encoding="UTF-8"?>
<svg xmlns="http://www.w3.org/2000/svg" xmlns:inkscape="http://www.inkscape.org/namespaces/inkscape" version="1.1" width="64" height="32" viewBox="-100 -50 200 100">
<rect x="-100" y="-50" width="200" height="100" fill="#f7f4ec"/>
<g id="blocks" inkscape:groupmode="layer" inkscape:label="blocks">
<path fill="#ff0000" fill-rule="evenodd" d="M 0 0 L 10 0 L 0 -10 Z"/>
</g>
<g id="lots" inkscape:groupmode="layer" inkscape:label="lots">
<path fill="none" stroke="#123456" stroke-width="1.5" stroke-opacity="0.5" stroke-linecap="round" stroke-linejoin="round" d="M 1 -2 L 3 -4 M 5 -5 L 5 -5"/>
</g>
</svg>
)";

const std::vector<std::uint8_t> kPngOfSampleImage{
    0x89, 0x50, 0x4e, 0x47, 0x0d, 0x0a, 0x1a, 0x0a, 0x00, 0x00, 0x00, 0x0d, 0x49, 0x48, 0x44,
    0x52, 0x00, 0x00, 0x00, 0x03, 0x00, 0x00, 0x00, 0x02, 0x08, 0x02, 0x00, 0x00, 0x00, 0x12,
    0x16, 0xf1, 0x4d, 0x00, 0x00, 0x00, 0x21, 0x49, 0x44, 0x41, 0x54, 0x78, 0x01, 0x25, 0xc6,
    0xd1, 0x05, 0x00, 0x00, 0x08, 0x86, 0xc1, 0x2f, 0xa2, 0x55, 0x1a, 0xb1, 0xd9, 0x23, 0x15,
    0x3f, 0xf7, 0x70, 0x46, 0x47, 0x2e, 0xcf, 0x6b, 0xd0, 0x0e, 0x46, 0x49, 0x07, 0x18, 0xbb,
    0xf3, 0xf6, 0xaa, 0x00, 0x00, 0x00, 0x00, 0x49, 0x45, 0x4e, 0x44, 0xae, 0x42, 0x60, 0x82,
};

const std::vector<OriginValue> kThreeValues{{.mName = "Seed", .mValue = "4"},
                                            {.mName = "Era", .mValue = "Pre-industrial"},
                                            {.mName = "Borough name", .mValue = "Lindenau"}};

// The SVG of SamplePlan with layers and `values`, or the empty text when it is refused.
std::string SvgWith(std::span<const OriginValue> values) {
    const Result<std::vector<std::uint8_t>> svg = EncodeSvg(SamplePlan(true), 64, values);
    EXPECT_TRUE(svg) << svg.error().mMessage;
    return svg ? Text(*svg) : std::string{};
}

// The PNG of SampleImage with `values`, or no bytes when it is refused.
std::vector<std::uint8_t> PngWith(std::span<const OriginValue> values) {
    const Result<std::vector<std::uint8_t>> png = EncodePng(SampleImage(), values);
    EXPECT_TRUE(png) << png.error().mMessage;
    return png ? *png : std::vector<std::uint8_t>{};
}

// The names and values in the SVG's metadata, in their order, read as XML.
void ReadSvgValues(std::string_view svg, std::vector<OriginValue>& values) {
    std::variant<Element, std::string> read = XmlTree::Read(svg);
    ASSERT_TRUE(std::holds_alternative<Element>(read)) << std::get<std::string>(read);
    const Element& root = std::get<Element>(read);
    const std::vector<const Element*> origins = root.All("origin");
    ASSERT_EQ(origins.size(), 1U);
    EXPECT_EQ(origins.front()->Attribute("xmlns"), "https://github.com/ruediger-m/city-grammar");
    values.clear();
    for (const Element& value : origins.front()->mChildren) {
        EXPECT_EQ(value.mName, "value");
        values.push_back({.mName = value.Attribute("name").value_or("?"), .mValue = value.mText});
    }
}

// What lodepng reads back from a PNG: its iTXt chunks as names and values, in their order, and
// its pixels as RGB bytes.
struct ReadPng {
    std::vector<OriginValue> mValues;
    std::vector<unsigned char> mPixels;
};

void ReadPngValues(const std::vector<std::uint8_t>& png, ReadPng& read) {
    lodepng::State state;
    state.info_raw.colortype = LCT_RGB;
    state.info_raw.bitdepth = 8;
    unsigned width = 0;
    unsigned height = 0;
    read.mPixels.clear();
    ASSERT_EQ(lodepng::decode(read.mPixels, width, height, state, png), 0U);
    EXPECT_EQ(state.info_png.text_num, 0U);
    read.mValues.clear();
    for (std::size_t i = 0; i < state.info_png.itext_num; ++i) {
        EXPECT_STREQ(state.info_png.itext_langtags[i], "");
        EXPECT_STREQ(state.info_png.itext_transkeys[i], "");
        read.mValues.push_back(
            {.mName = state.info_png.itext_keys[i], .mValue = state.info_png.itext_strings[i]});
    }
}

} // namespace

TEST(OriginValues, WithoutThemTheSvgAndThePngAreAsBefore) {
    for (const bool withLayers : {false, true}) {
        const Result<std::vector<std::uint8_t>> svg = EncodeSvg(SamplePlan(withLayers), 64);
        ASSERT_TRUE(svg);
        EXPECT_EQ(Text(*svg), withLayers ? kSvgWithLayers : kSvgWithoutLayers);
        const Result<std::vector<std::uint8_t>> empty =
            EncodeSvg(SamplePlan(withLayers), 64, std::span<const OriginValue>{});
        ASSERT_TRUE(empty);
        EXPECT_EQ(*empty, *svg);
    }
    const Result<std::vector<std::uint8_t>> png = EncodePng(SampleImage());
    ASSERT_TRUE(png);
    EXPECT_EQ(*png, kPngOfSampleImage);
    const Result<std::vector<std::uint8_t>> empty =
        EncodePng(SampleImage(), std::span<const OriginValue>{});
    ASSERT_TRUE(empty);
    EXPECT_EQ(*empty, kPngOfSampleImage);
}

TEST(OriginValues, StandInTheSvgsMetadataInTheirOrder) {
    const std::string svg = SvgWith(kThreeValues);
    EXPECT_EQ(XmlChecks::XmlProblem(svg), std::nullopt);
    std::vector<OriginValue> values;
    ASSERT_NO_FATAL_FAILURE(ReadSvgValues(svg, values));
    EXPECT_EQ(values, kThreeValues);

    // The metadata stands right after the opening <svg>, and without it the SVG is as before.
    const std::string metadata =
        "<metadata><origin xmlns=\"https://github.com/ruediger-m/city-grammar\"><value "
        "name=\"Seed\">4</value><value name=\"Era\">Pre-industrial</value><value name=\"Borough "
        "name\">Lindenau</value></origin></metadata>\n";
    const std::size_t at = svg.find("<metadata>");
    ASSERT_NE(at, std::string::npos);
    EXPECT_EQ(svg.substr(at, metadata.size()), metadata);
    EXPECT_TRUE(svg.substr(0, at).ends_with(">\n"));
    EXPECT_TRUE(svg.substr(0, at).find("<svg ") != std::string::npos);
    EXPECT_EQ(svg.substr(at + metadata.size()).find('<'),
              svg.substr(at + metadata.size()).find("<rect "));
    std::string without = svg;
    without.erase(at, metadata.size());
    EXPECT_EQ(without, kSvgWithLayers);
}

TEST(OriginValues, StandInThePngInTheirOrderWithTheSamePixels) {
    const std::vector<std::uint8_t> png = PngWith(kThreeValues);
    ReadPng read;
    ASSERT_NO_FATAL_FAILURE(ReadPngValues(png, read));
    EXPECT_EQ(read.mValues, kThreeValues);
    ReadPng plain;
    ASSERT_NO_FATAL_FAILURE(ReadPngValues(kPngOfSampleImage, plain));
    EXPECT_TRUE(plain.mValues.empty());
    EXPECT_EQ(read.mPixels, plain.mPixels);

    // Each value is an iTXt chunk that isn't compressed, with no language and no translated
    // keyword, so its text stands in the file as it is. Nothing else is added.
    const std::string bytes = Text(png);
    for (const OriginValue& value : kThreeValues) {
        std::string chunk = "iTXt" + value.mName;
        chunk += std::string(5, '\0');
        chunk += value.mValue;
        EXPECT_EQ(Count(bytes, chunk), 1U) << value.mName;
    }
    EXPECT_EQ(Count(bytes, "iTXt"), 3U);
    for (const std::string_view other : {"tEXt", "zTXt", "tIME", "pHYs"}) {
        EXPECT_EQ(Count(bytes, other), 0U) << other;
    }
    EXPECT_EQ(bytes.find("Seed"), bytes.find("iTXtSeed") + 4);
    EXPECT_LT(bytes.find("iTXtSeed"), bytes.find("iTXtEra"));
    EXPECT_LT(bytes.find("iTXtEra"), bytes.find("iTXtBorough name"));
}

TEST(OriginValues, ComeBackUnchangedFromBothFiles) {
    const std::vector<OriginValue> values{
        {.mName = "Seed", .mValue = "4"},
        {.mName = "Note",
         .mValue = "a & b < c > d \"e\" 'f' </metadata></svg> Grüße 🏘️\nline\r\nand\tmore\r"},
        {.mName = "Empty", .mValue = ""},
        {.mName = "Odd <\"&'> name", .mValue = "x"}};

    const std::string svg = SvgWith(values);
    EXPECT_EQ(Count(svg, "</metadata>"), 1U);
    EXPECT_EQ(Count(svg, "\r"), 0U);
    std::vector<OriginValue> fromSvg;
    ASSERT_NO_FATAL_FAILURE(ReadSvgValues(svg, fromSvg));
    EXPECT_EQ(fromSvg, values);

    ReadPng fromPng;
    ASSERT_NO_FATAL_FAILURE(ReadPngValues(PngWith(values), fromPng));
    EXPECT_EQ(fromPng.mValues, values);
}

TEST(OriginValues, LeaveOutWhatTheFileCannotHold) {
    const std::vector<OriginValue> values{{.mName = "Seed",
                                           .mValue = std::string("a\x01"
                                                                 "b\uFFFE"
                                                                 "c\uFFFF"
                                                                 "d\x7F"
                                                                 "e\0f",
                                                                 15)}};
    ASSERT_EQ(values[0].mValue.size(), 15U);

    // XML 1.0 allows neither U+0001 nor U+FFFE, U+FFFF or a zero byte, so the SVG leaves them out
    // and stays well-formed. DEL is allowed, and stays.
    const std::string svg = SvgWith(values);
    EXPECT_EQ(Count(svg, "\x01"), 0U);
    EXPECT_EQ(Count(svg, "\xEF\xBF\xBE"), 0U);
    EXPECT_EQ(Count(svg, "\xEF\xBF\xBF"), 0U);
    EXPECT_EQ(Count(svg, std::string_view("\0", 1)), 0U);
    std::vector<OriginValue> fromSvg;
    ASSERT_NO_FATAL_FAILURE(ReadSvgValues(svg, fromSvg));
    ASSERT_EQ(fromSvg.size(), 1U);
    EXPECT_EQ(fromSvg[0].mValue, "abcd\x7F"
                                 "ef");

    // An iTXt chunk can't hold a zero byte, but everything else.
    ReadPng fromPng;
    ASSERT_NO_FATAL_FAILURE(ReadPngValues(PngWith(values), fromPng));
    ASSERT_EQ(fromPng.mValues.size(), 1U);
    EXPECT_EQ(fromPng.mValues[0].mValue, "a\x01"
                                         "b\uFFFE"
                                         "c\uFFFF"
                                         "d\x7F"
                                         "ef");
}

TEST(OriginValues, AreRefusedByBothFilesWhenANameOrValueBreaksTheRules) {
    const std::string longest(79, 'n');
    ASSERT_NO_FATAL_FAILURE(SvgWith(std::vector<OriginValue>{{.mName = longest, .mValue = "1"}}));
    ReadPng read;
    ASSERT_NO_FATAL_FAILURE(
        ReadPngValues(PngWith(std::vector<OriginValue>{{.mName = longest, .mValue = "1"}}), read));
    ASSERT_EQ(read.mValues.size(), 1U);
    EXPECT_EQ(read.mValues[0].mName, longest);

    const std::vector<std::pair<OriginValue, std::string_view>> bad{
        {{.mName = std::string(80, 'n'), .mValue = "1"}, "80 characters"},
        {{.mName = "", .mValue = "1"}, "0 characters"},
        {{.mName = " Seed", .mValue = "1"}, "space at its start or end"},
        {{.mName = "Seed ", .mValue = "1"}, "space at its start or end"},
        {{.mName = "Se  ed", .mValue = "1"}, "two spaces in a row"},
        {{.mName = "Grüße", .mValue = "1"}, "printable ASCII"},
        {{.mName = std::string(40, 'n') + "ü" + std::string(38, 'n'), .mValue = "1"},
         "printable ASCII"},
        {{.mName = "Se\ted", .mValue = "1"}, "printable ASCII"},
        {{.mName = "Seed", .mValue = "4\xC3\x28"}, "isn't valid UTF-8"},
    };
    std::size_t checked = 0;
    for (const auto& [value, reason] : bad) {
        const std::vector<OriginValue> values{{.mName = "Era", .mValue = "Medieval"}, value};
        const Result<std::vector<std::uint8_t>> svg = EncodeSvg(SamplePlan(true), 64, values);
        const Result<std::vector<std::uint8_t>> png = EncodePng(SampleImage(), values);
        for (const Result<std::vector<std::uint8_t>>* result : {&svg, &png}) {
            ASSERT_FALSE(*result) << reason;
            EXPECT_EQ(result->error().mCode, ErrorCode::OutOfRange);
            const std::string& message = result->error().mMessage;
            EXPECT_NE(message.find("origin value 2"), std::string::npos) << message;
            EXPECT_NE(message.find(reason), std::string::npos) << message;
            ++checked;
        }
    }
    EXPECT_EQ(checked, bad.size() * 2);
}
