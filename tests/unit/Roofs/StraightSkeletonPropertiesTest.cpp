#include "Basics/Hash.hpp"
#include "Roofs/RoofCheck.hpp"
#include "Roofs/StraightSkeleton.hpp"
#include "SkeletonChecks.hpp"
#include "SkeletonOutlines.hpp"

#include <gtest/gtest.h>

#include <bit>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

using CityGrammar::Detail::CheckRoof;
using CityGrammar::Detail::EdgeSpeed;
using CityGrammar::Detail::MakeStraightSkeleton;
using CityGrammar::Detail::MixBits;
using CityGrammar::Detail::Ring;
using CityGrammar::Detail::RoofFault;
using CityGrammar::Detail::StraightSkeleton;
using SkeletonOutlines::Family;

// Property tests of the straight skeleton over random outlines of 3 to 12 grid points, of each
// family in SkeletonOutlines: every outline it takes gets a skeleton, and it is sound. A
// failure names the family and the seed. To rerun one, copy the outline from the message into a
// test, or call SkeletonOutlines::RandomOutline(family, seed); run one family with
// --gtest_filter=*/<Family>.

namespace {

// The seeds tried for each family. Some draws aren't outlines the skeleton takes, so each family
// gets somewhat fewer outlines: a few thousand in all.
constexpr std::uint64_t kSeeds = 1000;

// Each family keeps at least this many of its draws, or the test would check little.
constexpr int kLeastOutlines = 900;

// With random Vertical edges, each family gets a roof for at least this many of its outlines:
// about 97 in 100 of them stand.
constexpr int kLeastRoofs = 900;

// Distinct nodes lie further apart than this, relative to the outline's extent, in every family
// but RoundedCells, unless rounding split one event's node in two. Outlines turned and rounded to
// the grid have events that nearly coincide, at any distance apart.
constexpr double kApartRelative = 1e-9;

// The failures reported for a family before its test stops.
constexpr int kMostFailures = 5;

class StraightSkeletonProperties : public ::testing::TestWithParam<Family> {};

TEST_P(StraightSkeletonProperties, EveryOutlineGetsASoundSkeleton) {
    const Family family = GetParam();
    const double pitch = 1.0;
    int outlines = 0;
    int failures = 0;
    for (std::uint64_t seed = 0; seed < kSeeds && failures < kMostFailures; ++seed) {
        const std::optional<Ring> outline = SkeletonOutlines::RandomOutline(family, seed);
        if (!outline) {
            continue;
        }
        ++outlines;
        const std::optional<StraightSkeleton> skeleton = MakeStraightSkeleton(*outline, pitch);
        std::string fault =
            skeleton ? SkeletonChecks::FaultOf(*outline, *skeleton, pitch) : "has no skeleton";
        if (fault.empty() && family != Family::RoundedCells) {
            fault = SkeletonChecks::CloseNodes(*outline, *skeleton, kApartRelative);
        }
        if (!fault.empty()) {
            ++failures;
            ADD_FAILURE() << SkeletonOutlines::NameOf(family) << " seed " << seed << ": " << fault
                          << "\n  outline " << SkeletonChecks::Describe(*outline);
        }
    }
    EXPECT_GE(outlines, kLeastOutlines);
}

TEST_P(StraightSkeletonProperties, EveryRoofWithVerticalEdgesIsClosedOrFails) {
    // The same outlines with random Vertical edges. A skeleton that comes
    // back passed CheckRoof and must be a closed roof; one that doesn't is reported as failed,
    // so its caller takes a simpler roof. Most must stand: some can't, where walls close off a part
    // of the outline that no Pitched edge reaches.
    const Family family = GetParam();
    const double pitch = 0.8;
    int outlines = 0;
    int roofs = 0;
    int failures = 0;
    for (std::uint64_t seed = 0; seed < kSeeds && failures < kMostFailures; ++seed) {
        const std::optional<Ring> outline = SkeletonOutlines::RandomOutline(family, seed);
        if (!outline) {
            continue;
        }
        ++outlines;
        const std::vector<EdgeSpeed> speeds =
            SkeletonOutlines::RandomSpeeds(family, seed, *outline);
        const std::optional<StraightSkeleton> skeleton =
            MakeStraightSkeleton(*outline, pitch, speeds);
        if (!skeleton) {
            continue;
        }
        ++roofs;
        std::string fault = SkeletonChecks::FaultOf(*outline, *skeleton, pitch, speeds);
        if (fault.empty() && CheckRoof(*outline, speeds, pitch, *skeleton) != RoofFault::None) {
            fault = "fails CheckRoof";
        }
        if (!fault.empty()) {
            ++failures;
            ADD_FAILURE() << SkeletonOutlines::NameOf(family) << " seed " << seed << ": " << fault
                          << "\n  outline " << SkeletonChecks::Describe(*outline, speeds);
        }
    }
    EXPECT_GE(outlines, kLeastOutlines);
    EXPECT_GE(roofs, kLeastRoofs);
}

TEST(StraightSkeletonOnEverySystem, GivesTheSameRoofsToTheLastBit) {
    // The skeleton uses only arithmetic that rounds the same on every system (ADR 0001), so its
    // roofs are the same to the last bit with every compiler. This hash of a few thousand of them
    // says so. It changes only when the skeleton or these outlines do: then put the new value here,
    // once every system gives it.
    std::uint64_t hash = 0;
    const auto add = [&hash](std::uint64_t value) {
        hash = MixBits(hash ^ value);
    };
    for (const Family family : SkeletonOutlines::kFamilies) {
        for (std::uint64_t seed = 0; seed < kSeeds; ++seed) {
            const std::optional<Ring> outline = SkeletonOutlines::RandomOutline(family, seed);
            if (!outline) {
                continue;
            }
            const std::optional<StraightSkeleton> skeleton = MakeStraightSkeleton(
                *outline, 0.8, SkeletonOutlines::RandomSpeeds(family, seed, *outline));
            add(skeleton ? skeleton->mNodes.size() : 0);
            if (!skeleton) {
                continue;
            }
            for (const auto& node : skeleton->mNodes) {
                add(std::bit_cast<std::uint64_t>(node.mEast));
                add(std::bit_cast<std::uint64_t>(node.mNorth));
                add(std::bit_cast<std::uint64_t>(node.mHeight));
            }
            for (const std::vector<std::size_t>& face : skeleton->mFaces) {
                add(face.size());
                for (const std::size_t node : face) {
                    add(node);
                }
            }
        }
    }
    EXPECT_EQ(hash, 6058259896857544408U);
}

// The parameter isn't called info: the macro has one of that name, which GCC's -Wshadow flags.
INSTANTIATE_TEST_SUITE_P(Families, StraightSkeletonProperties,
                         ::testing::ValuesIn(SkeletonOutlines::kFamilies),
                         [](const ::testing::TestParamInfo<Family>& family) {
                             return std::string(SkeletonOutlines::NameOf(family.param));
                         });

} // namespace
