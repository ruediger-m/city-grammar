#include "Geometry/Grid.hpp"
#include "Geometry/Polygon.hpp"
#include "Layout/Layout.hpp"
#include "Layout/LayoutHash.hpp"
#include "Layout/LayoutMeasures.hpp"
#include "Rules/Facts.hpp"
#include "Settlement/SettlementAccess.hpp"
#include "unit/Settlement/SettlementList.hpp"
#include "unit/TempFolder.hpp"

#include <CityGrammar/Executor.hpp>
#include <CityGrammar/Plan.hpp>
#include <CityGrammar/Result.hpp>
#include <CityGrammar/RuleFiles.hpp>
#include <CityGrammar/Settlement.hpp>
#include <CityGrammar/SettlementSettings.hpp>

#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <format>
#include <fstream>
#include <ios>
#include <iterator>
#include <optional>
#include <span>
#include <sstream>
#include <string>
#include <string_view>
#include <vector>

#include <toml++/toml.hpp>

// The example Settlements of tests/examples/: each made from its settings with the built-in Rule
// Files, and its fingerprint and table of measures compared with the files beside it.

using CityGrammar::BuiltInRuleFile;
using CityGrammar::MakeSettlement;
using CityGrammar::PhaseSettings;
using CityGrammar::Rank;
using CityGrammar::Result;
using CityGrammar::Settlement;
using CityGrammar::SettlementSettings;
using CityGrammar::ThreadPool;
using CityGrammar::Detail::AmenityKind;
using CityGrammar::Detail::Layout;
using CityGrammar::Detail::LayoutMeasures;
using CityGrammar::Detail::LayoutOf;
using CityGrammar::Detail::TwiceAreaToSquareMetres;
using CityGrammar::Detail::TwiceSignedArea;
using CityGrammar::Testing::TempFolder;

namespace {

// The folder of the examples, in the source tree.
const std::filesystem::path& ExamplesFolder() {
    static const std::filesystem::path folder(CITY_GRAMMAR_TEST_EXAMPLES);
    return folder;
}

// The examples, by the names of their files.
constexpr std::array<std::string_view, 1> kExamples = {"example-1"};

// The settings of the example file at `path`, or a sentence that says what is wrong with it. The
// form is simple until the Settlement File takes it over (#96): `seed`, `borough`, and `[[phases]]`
// with `era`, `main_buildings`, and optional `district_kind` and `rank`.
std::optional<SettlementSettings> ReadExample(const std::filesystem::path& path,
                                              std::string& error) {
    toml::parse_result parsed = toml::parse_file(path.string());
    if (!parsed) {
        error = std::format("{}: {}", path.string(), parsed.error().description());
        return std::nullopt;
    }
    const toml::table& table = parsed.table();
    const std::optional<std::int64_t> seed = table["seed"].value<std::int64_t>();
    const std::optional<bool> borough = table["borough"].value<bool>();
    const toml::array* phases = table["phases"].as_array();
    if (!seed.has_value() || *seed < 0 || !borough.has_value() || phases == nullptr) {
        error = std::format("{} needs `seed`, `borough` and `[[phases]]`", path.string());
        return std::nullopt;
    }
    SettlementSettings settings{.mSeed = static_cast<std::uint64_t>(*seed), .mBorough = *borough};
    for (const toml::node& node : *phases) {
        const toml::table* phase = node.as_table();
        const std::optional<std::string> era =
            phase != nullptr ? (*phase)["era"].value<std::string>() : std::nullopt;
        const std::optional<std::int64_t> mainBuildings =
            phase != nullptr ? (*phase)["main_buildings"].value<std::int64_t>() : std::nullopt;
        if (!era.has_value() || !mainBuildings.has_value()) {
            error = std::format("{}: each phase needs `era` and `main_buildings`", path.string());
            return std::nullopt;
        }
        PhaseSettings settingsOfPhase{.mEra = *era,
                                      .mMainBuildings = *mainBuildings,
                                      .mDistrictKind =
                                          (*phase)["district_kind"].value<std::string>()};
        if (const std::optional<std::string> rank = (*phase)["rank"].value<std::string>()) {
            const std::span<const std::string_view> words = CityGrammar::Detail::RankWords();
            const auto word = std::ranges::find(words, *rank);
            if (word == words.end()) {
                error = std::format("{}: `rank` {} is no Rank", path.string(), *rank);
                return std::nullopt;
            }
            settingsOfPhase.mRank = static_cast<Rank>(word - words.begin());
        }
        settings.mPhases.push_back(std::move(settingsOfPhase));
    }
    return settings;
}

// The text of the file at `path`, read as text, so that line ends are `\n` on every system; none
// when it can't be read.
std::optional<std::string> ReadText(const std::filesystem::path& path) {
    std::ifstream in(path);
    if (!in) {
        return std::nullopt;
    }
    std::ostringstream text;
    text << in.rdbuf();
    return text.str();
}

// None when the file at `path` holds `expected`, else a message that names the file to update and
// gives its new content.
std::optional<std::string> DifferenceFromFile(const std::filesystem::path& path,
                                              const std::string& expected) {
    const std::optional<std::string> text = ReadText(path);
    if (text == expected) {
        return std::nullopt;
    }
    return std::format("{} {}. Update it to this, between the lines:\n-----\n{}-----\n",
                       path.string(), text.has_value() ? "has changed" : "is missing", expected);
}

// Writes the Plan of `settlement` as a PNG into the folder of the tests' pictures.
void WritePng(const Settlement& settlement, const std::string& name) {
    const CityGrammar::PlanImage image =
        CityGrammar::RasterisePlan(CityGrammar::MakePlan(settlement), 1600);
    const Result<std::vector<std::uint8_t>> png = CityGrammar::EncodePng(image);
    ASSERT_TRUE(png.has_value());
    std::ofstream out(std::string(CITY_GRAMMAR_TEST_OUTPUT "/") + name, std::ios::binary);
    out.write(reinterpret_cast<const char*>(png->data()),
              static_cast<std::streamsize>(png->size()));
    EXPECT_TRUE(out.good());
}

const std::vector<std::string_view>& BuiltInTexts() {
    static const std::vector<std::string_view> texts = [] {
        std::vector<std::string_view> all;
        for (const BuiltInRuleFile& file : CityGrammar::BuiltInRuleFiles()) {
            all.push_back(file.mText);
        }
        return all;
    }();
    return texts;
}

TEST(ExampleSettlements, KeepTheirFingerprintsAndMeasures) {
    ThreadPool pool(8);
    std::size_t checked = 0;
    for (const std::string_view example : kExamples) {
        SCOPED_TRACE(example);
        std::string error;
        const std::optional<SettlementSettings> settings =
            ReadExample(ExamplesFolder() / std::format("{}.toml", example), error);
        ASSERT_TRUE(settings.has_value()) << error;
        const Result<Settlement> made = MakeSettlement(*settings, BuiltInTexts(), &pool, nullptr);
        ASSERT_TRUE(made.has_value()) << made.error().mMessage;
        const Layout& layout = LayoutOf(*made);
        const std::optional<LayoutMeasures> measures = CityGrammar::Detail::MeasureLayout(layout);
        ASSERT_TRUE(measures.has_value());

        const std::string fingerprint =
            std::format("{:016x}\n", CityGrammar::Detail::HashLayout(layout));
        if (const std::optional<std::string> difference = DifferenceFromFile(
                ExamplesFolder() / std::format("{}.fingerprint", example), fingerprint)) {
            ADD_FAILURE() << *difference;
        }
        if (const std::optional<std::string> difference =
                DifferenceFromFile(ExamplesFolder() / std::format("{}.measures.txt", example),
                                   CityGrammar::Detail::MeasuresTable(*measures))) {
            ADD_FAILURE() << *difference;
        }
        ASSERT_NO_FATAL_FAILURE(WritePng(*made, std::format("{}.png", example)));
        ++checked;
    }
    EXPECT_EQ(checked, kExamples.size());
}

// Example 1 is a village round a green: its measures count the green's open land, at least the
// green without its pond.
TEST(ExampleSettlements, TheMeasuresOfExampleOneShowTheGreen) {
    std::string error;
    const std::optional<SettlementSettings> settings =
        ReadExample(ExamplesFolder() / "example-1.toml", error);
    ASSERT_TRUE(settings.has_value()) << error;
    const Result<Settlement> made = MakeSettlement(*settings, BuiltInTexts(), nullptr, nullptr);
    ASSERT_TRUE(made.has_value()) << made.error().mMessage;
    const Layout& layout = LayoutOf(*made);
    const auto green = std::ranges::find(layout.mBlocks, std::optional(AmenityKind::Green),
                                         &CityGrammar::Detail::Block::mAmenity);
    ASSERT_NE(green, layout.mBlocks.end());
    double pondSquareM = 0.0;
    for (const CityGrammar::Detail::Rings& water : layout.mWater) {
        pondSquareM += TwiceAreaToSquareMetres(TwiceSignedArea(water));
    }
    const double greenSquareM = TwiceAreaToSquareMetres(TwiceSignedArea(green->mArea));
    const std::optional<LayoutMeasures> measures = CityGrammar::Detail::MeasureLayout(layout);
    ASSERT_TRUE(measures.has_value());
    EXPECT_GT(pondSquareM, 0.0);
    // Up to rounding each piece to whole square grid units.
    EXPECT_GE(measures->mSettlement.mGreen.mSquareM, greenSquareM - pondSquareM - 0.01);
}

// The list of 200 Settlements makes example 1 with other seeds: with its seed, its settings are
// those of its file.
TEST(ExampleSettlements, TheListMakesExampleOneWithOtherSeeds) {
    std::string error;
    const std::optional<SettlementSettings> settings =
        ReadExample(ExamplesFolder() / "example-1.toml", error);
    ASSERT_TRUE(settings.has_value()) << error;
    const SettlementList::Example& example = SettlementList::kExamples.front();
    ASSERT_EQ(example.mGroup, "example-1");
    std::size_t checked = 0;
    for (const SettlementList::Listed& listed : SettlementList::TheList()) {
        if (listed.mGroup != example.mGroup) {
            continue;
        }
        SettlementSettings withItsSeed = listed.mSettings;
        withItsSeed.mSeed = settings->mSeed;
        ASSERT_EQ(withItsSeed.mPhases.size(), settings->mPhases.size());
        EXPECT_EQ(withItsSeed.mBorough, settings->mBorough);
        EXPECT_EQ(withItsSeed.mPhases.front().mEra, settings->mPhases.front().mEra);
        EXPECT_EQ(withItsSeed.mPhases.front().mMainBuildings,
                  settings->mPhases.front().mMainBuildings);
        EXPECT_EQ(withItsSeed.mPhases.front().mDistrictKind,
                  settings->mPhases.front().mDistrictKind);
        EXPECT_EQ(withItsSeed.mPhases.front().mRank, settings->mPhases.front().mRank);
        EXPECT_NE(listed.mSettings.mSeed, settings->mSeed);
        ++checked;
    }
    EXPECT_EQ(checked, SettlementList::kSeedsOfEachExample);
}

TEST(ExampleSettlements, ReadsTheFormOfAnExample) {
    const TempFolder folder;
    const std::filesystem::path path = folder.Path() / "example.toml";
    {
        std::ofstream out(path);
        out << "seed = 7\nborough = true\n\n[[phases]]\nera = \"Pre-industrial\"\n"
               "main_buildings = 130\ndistrict_kind = \"grown_town\"\nrank = \"small_town\"\n\n"
               "[[phases]]\nera = \"Gründerzeit\"\nmain_buildings = 400\n";
    }
    std::string error;
    const std::optional<SettlementSettings> settings = ReadExample(path, error);
    ASSERT_TRUE(settings.has_value()) << error;
    EXPECT_EQ(settings->mSeed, 7U);
    EXPECT_TRUE(settings->mBorough);
    ASSERT_EQ(settings->mPhases.size(), 2U);
    EXPECT_EQ(settings->mPhases[0].mEra, "Pre-industrial");
    EXPECT_EQ(settings->mPhases[0].mMainBuildings, 130);
    EXPECT_EQ(settings->mPhases[0].mDistrictKind, std::optional<std::string>("grown_town"));
    EXPECT_EQ(settings->mPhases[0].mRank, std::optional(Rank::SmallTown));
    EXPECT_EQ(settings->mPhases[1].mDistrictKind, std::nullopt);
    EXPECT_EQ(settings->mPhases[1].mRank, std::nullopt);

    {
        std::ofstream out(path);
        out << "seed = 7\n";
    }
    EXPECT_FALSE(ReadExample(path, error).has_value());
    EXPECT_NE(error.find("example.toml"), std::string::npos) << error;
}

// When a file beside an example changes, the test names the file and prints its new content.
TEST(ExampleSettlements, AChangeNamesTheFileAndPrintsTheNewContent) {
    const TempFolder folder;
    const std::filesystem::path path = folder.Path() / "example-9.fingerprint";
    EXPECT_EQ(DifferenceFromFile(path, "0123456789abcdef\n"),
              std::format("{} is missing. Update it to this, between the lines:\n-----\n"
                          "0123456789abcdef\n-----\n",
                          path.string()));
    {
        std::ofstream out(path);
        out << "fedcba9876543210\n";
    }
    EXPECT_EQ(DifferenceFromFile(path, "fedcba9876543210\n"), std::nullopt);
    const std::optional<std::string> changed = DifferenceFromFile(path, "0123456789abcdef\n");
    ASSERT_TRUE(changed.has_value());
    EXPECT_TRUE(changed->starts_with(std::format("{} has changed.", path.string()))) << *changed;
    EXPECT_NE(changed->find("\n0123456789abcdef\n"), std::string::npos) << *changed;
}

} // namespace
