#include "Geometry/Grid.hpp"
#include "Geometry/Polygon.hpp"
#include "Layout/Layout.hpp"
#include "Layout/LayoutCheck.hpp"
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
#include <CityGrammar/SettlementFile.hpp>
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
constexpr std::array<std::string_view, 3> kExamples = {"example-1", "example-3", "example-4"};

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

// The examples of several Phases (#274).
constexpr std::array<std::string_view, 2> kExamplesOfSeveralPhases = {"example-3", "example-4"};

// The settings of example `example`, or a failure of the test and none.
std::optional<SettlementSettings> SettingsOfExample(std::string_view example) {
    std::string error;
    std::optional<SettlementSettings> settings =
        ReadExample(ExamplesFolder() / std::format("{}.toml", example), error);
    EXPECT_TRUE(settings.has_value()) << error;
    return settings;
}

// The Main Buildings that all Phases of `settings` ask for.
std::int64_t MainBuildingsAsked(const SettlementSettings& settings) {
    std::int64_t sum = 0;
    for (const PhaseSettings& phase : settings.mPhases) {
        sum += phase.mMainBuildings;
    }
    return sum;
}

TEST(ExampleSettlements, ExamplesThreeAndFourAskForWhatTheTicketSays) {
    const std::optional<SettlementSettings> three = SettingsOfExample("example-3");
    const std::optional<SettlementSettings> four = SettingsOfExample("example-4");
    ASSERT_TRUE(three.has_value() && four.has_value());
    EXPECT_EQ(three->mSeed, 1U);
    ASSERT_EQ(three->mPhases.size(), 2U);
    EXPECT_EQ(three->mPhases[0].mDistrictKind, std::optional<std::string>("grown_town"));
    EXPECT_EQ(three->mPhases[0].mRank, std::optional(Rank::SmallTown));
    EXPECT_EQ(three->mPhases[1].mEra, "Gründerzeit");
    EXPECT_EQ(MainBuildingsAsked(*three), 1030);
    EXPECT_EQ(four->mSeed, 1U);
    ASSERT_EQ(four->mPhases.size(), 6U);
    EXPECT_EQ(four->mPhases[0].mDistrictKind, std::optional<std::string>("planned_town"));
    EXPECT_EQ(four->mPhases[0].mRank, std::optional(Rank::SmallTown));
    for (std::size_t p = 1; p < four->mPhases.size(); ++p) {
        EXPECT_EQ(four->mPhases[p].mEra, "Gründerzeit");
        EXPECT_EQ(four->mPhases[p].mMainBuildings, 140);
    }
    EXPECT_EQ(MainBuildingsAsked(*four), 830);
}

// The list of 200 makes examples 3 and 4 with other seeds from settings of its own, which are those
// of the files with seed 1.
TEST(ExampleSettlements, TheListMakesExamplesThreeAndFourAsTheirFilesSay) {
    for (const SettlementList::ExampleOfPhases& example : SettlementList::kExamplesOfPhases) {
        SCOPED_TRACE(example.mGroup);
        const std::optional<SettlementSettings> file = SettingsOfExample(example.mGroup);
        ASSERT_TRUE(file.has_value());
        const SettlementSettings listed = SettlementList::OfPhases(example, 1);
        EXPECT_EQ(listed.mSeed, file->mSeed);
        EXPECT_EQ(listed.mBorough, file->mBorough);
        EXPECT_EQ(listed.mRegion, file->mRegion);
        ASSERT_EQ(listed.mPhases.size(), file->mPhases.size());
        for (std::size_t p = 0; p < listed.mPhases.size(); ++p) {
            SCOPED_TRACE(p);
            EXPECT_EQ(listed.mPhases[p].mEra, file->mPhases[p].mEra);
            EXPECT_EQ(listed.mPhases[p].mMainBuildings, file->mPhases[p].mMainBuildings);
            EXPECT_EQ(listed.mPhases[p].mDistrictKind, file->mPhases[p].mDistrictKind);
            EXPECT_EQ(listed.mPhases[p].mRank, file->mPhases[p].mRank);
        }
    }
}

// The eight checks of the list of 200, check 6 against the Settlement without the last Phase.
TEST(ExampleSettlements, ExamplesThreeAndFourPassTheEightChecks) {
    SettlementList::Checker checker(BuiltInTexts());
    ASSERT_TRUE(checker.Ready()) << checker.Error();
    std::size_t checked = 0;
    for (const std::string_view example : kExamplesOfSeveralPhases) {
        SCOPED_TRACE(example);
        const std::optional<SettlementSettings> settings = SettingsOfExample(example);
        ASSERT_TRUE(settings.has_value());
        const SettlementList::Checked found = checker.Check(*settings);
        for (const std::string& failure : found.mFailures) {
            ADD_FAILURE() << failure;
        }
        ASSERT_TRUE(found.mLayout.has_value());
        EXPECT_EQ(found.mLayout->mPhases.size(), settings->mPhases.size());
        ++checked;
    }
    EXPECT_EQ(checked, kExamplesOfSeveralPhases.size());
}

// Another seed of example 4, whose later Phases left strips along the old edge too long for a limit
// on their area, but too narrow for a Lot (kThinBlockShrinkM): their Lots reached no street.
TEST(ExampleSettlements, ExampleFourWithStripsAlongTheOldEdgePassesTheEightChecks) {
    SettlementList::Checker checker(BuiltInTexts());
    ASSERT_TRUE(checker.Ready()) << checker.Error();
    std::optional<SettlementSettings> settings = SettingsOfExample("example-4");
    ASSERT_TRUE(settings.has_value());
    settings->mSeed = 2;
    const SettlementList::Checked found = checker.Check(*settings);
    EXPECT_EQ(found.mFailures, std::vector<std::string>{});
    EXPECT_TRUE(found.mLayout.has_value());
}

// Check 6 compares with the Settlement without the last Phase: a change to an older Phase fails
// it, and so does a Layout of other settings.
TEST(ExampleSettlements, CheckSixFindsAnOlderPhaseThatChanged) {
    SettlementList::Checker checker(BuiltInTexts());
    ASSERT_TRUE(checker.Ready()) << checker.Error();
    const std::optional<SettlementSettings> settings = SettingsOfExample("example-3");
    ASSERT_TRUE(settings.has_value());
    const Result<Settlement> made = MakeSettlement(*settings, BuiltInTexts(), nullptr, nullptr);
    ASSERT_TRUE(made.has_value()) << made.error().mMessage;
    EXPECT_EQ(checker.CheckSix(*settings, LayoutOf(*made)), std::vector<std::string>{});

    Layout changed = LayoutOf(*made);
    const auto older = std::ranges::find(changed.mFootprints, 0U, [&](const auto& footprint) {
        const std::uint32_t block = changed.mLots[footprint.mLot].mBlock;
        return changed.mDistricts[changed.mBlocks[block].mDistrict].mPhase;
    });
    ASSERT_NE(older, changed.mFootprints.end());
    changed.mFootprints.erase(older);
    const std::vector<std::string> failures = checker.CheckSix(*settings, changed);
    ASSERT_FALSE(failures.empty());
    EXPECT_TRUE(failures.front().starts_with("check 6: ")) << failures.front();

    SettlementSettings otherSeed = *settings;
    otherSeed.mSeed = 2;
    EXPECT_FALSE(checker.CheckSix(otherSeed, LayoutOf(*made)).empty());
}

TEST(ExampleSettlements, ExamplesThreeAndFourAreTheSameOnOneThreadAndOnSeveral) {
    ThreadPool one(1);
    ThreadPool several(8);
    for (const std::string_view example : kExamplesOfSeveralPhases) {
        SCOPED_TRACE(example);
        const std::optional<SettlementSettings> settings = SettingsOfExample(example);
        ASSERT_TRUE(settings.has_value());
        const Result<Settlement> onOne = MakeSettlement(*settings, BuiltInTexts(), &one, nullptr);
        const Result<Settlement> onSeveral =
            MakeSettlement(*settings, BuiltInTexts(), &several, nullptr);
        ASSERT_TRUE(onOne.has_value()) << onOne.error().mMessage;
        ASSERT_TRUE(onSeveral.has_value()) << onSeveral.error().mMessage;
        EXPECT_FALSE(LayoutOf(*onOne).mFootprints.empty());
        EXPECT_EQ(CityGrammar::Detail::LayoutDifferences(LayoutOf(*onOne), LayoutOf(*onSeveral)),
                  std::vector<std::string>{});
    }
}

// A Settlement File of example 4 reads back as it was written, and makes the same Layout.
TEST(ExampleSettlements, ASettlementFileOfExampleFourReadsBackUnchanged) {
    const std::optional<SettlementSettings> settings = SettingsOfExample("example-4");
    ASSERT_TRUE(settings.has_value());
    const Result<std::string> text =
        CityGrammar::WriteSettlementFile(CityGrammar::SettlementFile{.mSettings = *settings});
    ASSERT_TRUE(text.has_value()) << text.error().mMessage;
    const Result<CityGrammar::SettlementFile> read = CityGrammar::ReadSettlementFile(*text);
    ASSERT_TRUE(read.has_value()) << read.error().mMessage;
    const SettlementSettings& again = read->mSettings;
    EXPECT_EQ(again.mSeed, settings->mSeed);
    EXPECT_EQ(again.mBorough, settings->mBorough);
    EXPECT_EQ(again.mRegion, settings->mRegion);
    ASSERT_EQ(again.mPhases.size(), settings->mPhases.size());
    for (std::size_t p = 0; p < again.mPhases.size(); ++p) {
        SCOPED_TRACE(p);
        EXPECT_EQ(again.mPhases[p].mEra, settings->mPhases[p].mEra);
        EXPECT_EQ(again.mPhases[p].mMainBuildings, settings->mPhases[p].mMainBuildings);
        EXPECT_EQ(again.mPhases[p].mDistrictKind, settings->mPhases[p].mDistrictKind);
        EXPECT_EQ(again.mPhases[p].mRank, settings->mPhases[p].mRank);
    }
    EXPECT_TRUE(read->mRuleFiles.empty());
    // Written again, the file is the same to the last byte.
    const Result<std::string> textAgain = CityGrammar::WriteSettlementFile(*read);
    ASSERT_TRUE(textAgain.has_value()) << textAgain.error().mMessage;
    EXPECT_EQ(*textAgain, *text);

    const Result<Settlement> fromSettings =
        MakeSettlement(*settings, BuiltInTexts(), nullptr, nullptr);
    const Result<Settlement> fromFile = MakeSettlement(again, BuiltInTexts(), nullptr, nullptr);
    ASSERT_TRUE(fromSettings.has_value()) << fromSettings.error().mMessage;
    ASSERT_TRUE(fromFile.has_value()) << fromFile.error().mMessage;
    EXPECT_EQ(CityGrammar::Detail::LayoutDifferences(LayoutOf(*fromSettings), LayoutOf(*fromFile)),
              std::vector<std::string>{});
}

// Settlement::Phases() lists each Phase of example 4 with its Era, District Kinds, Rank, and the
// Main Buildings asked for and made, as the Layout has them.
TEST(ExampleSettlements, PhasesListEveryPhaseOfExampleFour) {
    const std::optional<SettlementSettings> settings = SettingsOfExample("example-4");
    ASSERT_TRUE(settings.has_value());
    const Result<Settlement> made = MakeSettlement(*settings, BuiltInTexts(), nullptr, nullptr);
    ASSERT_TRUE(made.has_value()) << made.error().mMessage;
    const Layout& layout = LayoutOf(*made);
    const std::span<const CityGrammar::SettlementPhase> phases = made->Phases();
    ASSERT_EQ(phases.size(), settings->mPhases.size());
    std::vector<std::vector<std::string>> kinds(phases.size());
    for (const CityGrammar::Detail::District& district : layout.mDistricts) {
        kinds.at(district.mPhase).push_back(district.mDistrictKind);
    }
    std::vector<std::int64_t> mainBuildings(phases.size(), 0);
    for (const CityGrammar::Detail::Footprint& footprint : layout.mFootprints) {
        if (footprint.mPart == CityGrammar::Detail::BuildingPart::MainBuilding) {
            const std::uint32_t block = layout.mLots[footprint.mLot].mBlock;
            ++mainBuildings.at(layout.mDistricts[layout.mBlocks[block].mDistrict].mPhase);
        }
    }
    for (std::size_t p = 0; p < phases.size(); ++p) {
        SCOPED_TRACE(p);
        EXPECT_EQ(phases[p].mEra, settings->mPhases[p].mEra);
        // 830 Main Buildings in all stay a small town, the Rank the first Phase sets.
        EXPECT_EQ(phases[p].mRank, Rank::SmallTown);
        EXPECT_EQ(phases[p].mDistrictKinds, kinds[p]);
        EXPECT_FALSE(phases[p].mDistrictKinds.empty());
        EXPECT_EQ(phases[p].mMainBuildingsAsked, settings->mPhases[p].mMainBuildings);
        EXPECT_EQ(phases[p].mMainBuildingsMade, mainBuildings[p]);
        EXPECT_GT(phases[p].mMainBuildingsMade, 0);
    }
    EXPECT_EQ(phases[0].mDistrictKinds, std::vector<std::string>{"planned_town"});
    for (std::size_t p = 1; p < phases.size(); ++p) {
        for (const std::string& kind : phases[p].mDistrictKinds) {
            EXPECT_TRUE(kind == "tenements" || kind == "rows" || kind == "villas") << kind;
        }
    }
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
