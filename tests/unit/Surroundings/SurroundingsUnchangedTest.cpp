#include "Export/Glb.hpp"
#include "Export/Map.hpp"
#include "Export/SettlementGlb.hpp"
#include "Layout/Layout.hpp"
#include "Objects/GroundObjects.hpp"
#include "Plan/DrawLayout.hpp"
#include "Plan/Legend.hpp"
#include "unit/Surroundings/SurroundingsLayouts.hpp"

#include <CityGrammar/Executor.hpp>
#include <CityGrammar/Plan.hpp>
#include <CityGrammar/Result.hpp>

#include <gtest/gtest.h>

#include <cstdint>
#include <format>
#include <span>
#include <string>
#include <vector>

// Without Surroundings, a Plan, a Map, a legend and a GLB file are what they were before the
// Surroundings could be drawn (#364): the numbers below are of the files made then.

namespace {

using CityGrammar::PlanStyle;
using CityGrammar::Detail::Layout;

// FNV-1a of 64 bits: enough to tell that two files differ.
std::uint64_t Fingerprint(std::span<const std::uint8_t> bytes) {
    std::uint64_t hash = 0xcbf29ce484222325ULL;
    for (const std::uint8_t byte : bytes) {
        hash = (hash ^ byte) * 0x100000001b3ULL;
    }
    return hash;
}

std::uint64_t Fingerprint(const std::string& text) {
    return Fingerprint(std::span(reinterpret_cast<const std::uint8_t*>(text.data()), text.size()));
}

std::uint64_t SvgOf(const Layout& layout, PlanStyle style) {
    const CityGrammar::Result<std::vector<std::uint8_t>> svg = CityGrammar::EncodeSvg(
        CityGrammar::Detail::DrawLayout(layout, nullptr, {.mStyle = style}), 1024);
    EXPECT_TRUE(svg.has_value());
    return svg.has_value() ? Fingerprint(*svg) : 0;
}

std::uint64_t MapOf(const Layout& layout, PlanStyle style) {
    const CityGrammar::Plan plan =
        CityGrammar::Detail::DrawLayout(layout, nullptr, {.mStyle = style, .mScaleBar = false});
    const CityGrammar::Result<std::vector<std::uint8_t>> map = CityGrammar::Detail::EncodeMap(
        plan, {.mTitle = "Borough",
               .mMainBuildingCount = 4,
               .mLegend = CityGrammar::Detail::LegendOf(layout, style)});
    EXPECT_TRUE(map.has_value());
    return map.has_value() ? Fingerprint(*map) : 0;
}

std::uint64_t LegendFingerprint(const Layout& layout, PlanStyle style) {
    std::string text;
    for (const CityGrammar::Detail::LegendLine& line :
         CityGrammar::Detail::LegendOf(layout, style)) {
        text += std::format("{} {} {} {} {}\n", line.mName, line.mColour.mRed, line.mColour.mGreen,
                            line.mColour.mBlue, static_cast<int>(line.mMark));
    }
    return Fingerprint(text);
}

std::uint64_t GlbOf(const Layout& layout) {
    CityGrammar::ThreadPool pool(4);
    const CityGrammar::Detail::GroundObjects ground =
        CityGrammar::Detail::MakeGroundObjects(layout, &pool, nullptr).value();
    const CityGrammar::Result<std::vector<std::uint8_t>> glb = CityGrammar::Detail::EncodeGlb(
        CityGrammar::Detail::SettlementScene(layout, {}, ground, {}));
    EXPECT_TRUE(glb.has_value());
    return glb.has_value() ? Fingerprint(*glb) : 0;
}

} // namespace

TEST(Surroundings, LeaveEveryFileAsItWasWhenThereAreNone) {
    const Layout layout = SurroundingsLayouts::Borough();
    std::vector<std::uint64_t> fingerprints;
    for (const PlanStyle style : {PlanStyle::Coloured, PlanStyle::BlackPlan, PlanStyle::ByEra}) {
        fingerprints.push_back(SvgOf(layout, style));
        fingerprints.push_back(MapOf(layout, style));
        fingerprints.push_back(LegendFingerprint(layout, style));
    }
    fingerprints.push_back(GlbOf(layout));
    EXPECT_EQ(fingerprints, (std::vector<std::uint64_t>{
                                0x1273c89181b88e99ULL, 0x8f60c08cc9984c1cULL, 0x907e4572548b8f49ULL,
                                0x513251b8331b6b8bULL, 0x80cad9d0abbc16baULL, 0x07a1e8effdb302eaULL,
                                0x7cef3549d7ae874fULL, 0xa2cac991ebd5bec1ULL, 0x19688a3b84f097fdULL,
                                0xb5d97807375a7c8fULL}));
}
