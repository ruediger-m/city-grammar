#include "Basics/Hash.hpp"
#include "Geometry/Grid.hpp"
#include "HandMadeLots.hpp"
#include "Layout/Layout.hpp"
#include "Layout/LayoutCheck.hpp"
#include "Placement/Placement.hpp"
#include "Rules/CutSizes.hpp"
#include "Rules/Notation.hpp"
#include "Rules/RuleFile.hpp"

#include <CityGrammar/Result.hpp>

#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <format>
#include <optional>
#include <string>
#include <utility>
#include <vector>

// The sizes of CutSizesOf against those that PlaceLot makes, which has a copy of the same
// arithmetic.

using CityGrammar::Result;
using CityGrammar::Detail::CutOutcome;
using CityGrammar::Detail::CutSizes;
using CityGrammar::Detail::CutSizesOf;
using CityGrammar::Detail::Footprint;
using CityGrammar::Detail::GridPoint;
using CityGrammar::Detail::GuToMetres;
using CityGrammar::Detail::Layout;
using CityGrammar::Detail::LotPlacement;
using CityGrammar::Detail::PlaceLot;
using CityGrammar::Detail::PlacementSettings;
using CityGrammar::Detail::ReadRuleFile;
using CityGrammar::Detail::RuleFile;
using CityGrammar::Detail::SizeRequest;
using HandMadeLots::AtM;
using HandMadeLots::MakeLots;

namespace {

// A source of random numbers for the test, the same on every system.
class Draws {
public:
    explicit Draws(std::uint64_t seed) : mState(seed) {}

    // A number in [low, high), rounded to centimetres.
    double Between(double low, double high) {
        mState += CityGrammar::Detail::kGoldenGamma;
        const double unit =
            static_cast<double>(CityGrammar::Detail::MixBits(mState) >> 11U) / 9007199254740992.0;
        return std::round((low + ((high - low) * unit)) * 100.0) / 100.0;
    }

    // A whole number from 0 to `count` - 1.
    std::size_t Below(std::size_t count) {
        return static_cast<std::size_t>(Between(0.0, static_cast<double>(count) - 0.01));
    }

private:
    std::uint64_t mState;
};

// A random cut `across` of up to five parts, all of them Fronts, each at least 2 m, the smallest
// a building may be, but `rest`.
std::string RandomCut(Draws& draws) {
    std::string cut = "across {";
    const std::size_t parts = 1 + draws.Below(5);
    for (std::size_t i = 0; i < parts; ++i) {
        cut += i == 0 ? " " : " | ";
        switch (draws.Below(5)) {
        case 0:
            cut += std::format("{:.2f}", draws.Between(2.0, 14.0));
            break;
        case 1:
            cut += std::format("repeat {:.2f}", draws.Between(2.5, 9.0));
            break;
        case 2:
            cut += std::format("at least {:.2f}", draws.Between(2.0, 10.0));
            break;
        case 3:
            cut += "rest";
            break;
        default:
            cut +=
                std::format("{:.2f} x {:.2f}", draws.Between(2.0, 12.0), draws.Between(3.0, 30.0));
            break;
        }
        cut += ": Front";
    }
    return cut + " }";
}

PlacementSettings Settings() {
    return PlacementSettings{.mSeed = 7,
                             .mPhase = 0,
                             .mRank = "big_city",
                             .mRegion = "north",
                             .mCentre = AtM(0.0, -500.0),
                             .mPhaseMainBuildings = 400.0,
                             .mParkBlocks = {}};
}

// From west to east.
using Span = std::pair<double, double>;

// The spans east of the buildings, from west to east.
std::vector<Span> SpansOf(const LotPlacement& placement) {
    std::vector<Span> spans;
    for (const Footprint& footprint : placement.mFootprints) {
        const auto [west, east] = std::ranges::minmax(footprint.mOutline, {}, &GridPoint::mEast);
        spans.emplace_back(GuToMetres(west.mEast), GuToMetres(east.mEast));
    }
    std::ranges::sort(spans);
    return spans;
}

} // namespace

TEST(PlacementCutSizes, GivesTheSizesOfTheCutsThatPlaceLotMakes) {
    // Every size a building can have is a size of the cut, and a building under 2 m is left out:
    // near 2 m a part is tried, but its building isn't compared.
    constexpr double kLeastM = 2.0;
    constexpr double kNearLeastM = 0.01;
    const double toleranceM = GuToMetres(CityGrammar::Detail::kRoundingGu);
    Draws draws(2026);
    std::size_t compared = 0;
    std::size_t fitting = 0;
    for (std::size_t trial = 0; trial < 1200; ++trial) {
        const auto widthM = static_cast<std::int64_t>(10 + draws.Below(41));
        const std::string cut = RandomCut(draws);
        const Result<RuleFile> file =
            ReadRuleFile("format = 1\nera = \"Test\"\n\n[test.placement]\n"
                         "Lot = \"" +
                         cut + "\"\n");
        ASSERT_TRUE(file.has_value()) << cut << ": " << file.error().mMessage;
        // Two Lots, so that the first isn't a whole Block.
        const Layout layout =
            MakeLots({.mDistrictKind = "test", .mCount = 2, .mWidthM = widthM, .mDepthM = 40});
        const Result<LotPlacement> placed = PlaceLot(layout, 0, file.value(), Settings());
        ASSERT_TRUE(placed.has_value()) << cut;

        const auto& parts =
            file.value().mDistrictKinds.at(0).mPlacementRules.at(0).mCases.at(0).mDo.mValue.mParts;
        const auto number = [](const SizeRequest& request) -> std::optional<double> {
            return request.mCalculation->mNumber;
        };
        const CutSizes sizes = CutSizesOf(parts, static_cast<double>(widthM), 40.0, toleranceM,
                                          CityGrammar::Detail::kMostPartsOnLot, number);
        ASSERT_NE(sizes.mOutcome, CutOutcome::TooManyParts) << cut;
        std::vector<Span> expected;
        bool nearLeast = false;
        double atM = 0.0;
        for (const auto& part : sizes.mParts) {
            const double fromM = atM;
            atM = std::min(atM + part.mSizeM, static_cast<double>(widthM));
            nearLeast = nearLeast || std::fabs(part.mSizeM - kLeastM) < kNearLeastM;
            if (part.mSizeM >= kLeastM) {
                expected.emplace_back(fromM, atM);
            }
        }
        if (nearLeast) {
            continue;
        }
        const std::vector<Span> spans = SpansOf(placed.value());
        if (sizes.mOutcome == CutOutcome::DoesNotFit) {
            EXPECT_TRUE(spans.empty()) << cut << " on " << widthM << " m";
            ++compared;
            continue;
        }
        ASSERT_EQ(spans.size(), expected.size()) << cut << " on " << widthM << " m";
        for (std::size_t i = 0; i < spans.size(); ++i) {
            EXPECT_NEAR(spans[i].first, expected[i].first, toleranceM) << cut << " on " << widthM;
            // The last part takes a strip at the end that is no more than rounding.
            const bool last = i + 1 == spans.size() && sizes.mLeftOverM <= toleranceM &&
                              expected[i].second >= static_cast<double>(widthM) - toleranceM;
            EXPECT_NEAR(spans[i].second, last ? static_cast<double>(widthM) : expected[i].second,
                        toleranceM)
                << cut << " on " << widthM;
        }
        ++compared;
        ++fitting;
    }
    EXPECT_GE(compared, 1000U);
    EXPECT_GE(fitting, 400U);
}
