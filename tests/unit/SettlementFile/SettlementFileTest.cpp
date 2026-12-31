#include "Basics/Hash.hpp"
#include "SettlementFile/SettlementFileText.hpp"
#include "SettlementFile/Version.hpp"

#include <CityGrammar/Result.hpp>
#include <CityGrammar/RuleFiles.hpp>
#include <CityGrammar/SettlementFile.hpp>
#include <CityGrammar/SettlementSettings.hpp>

#include <gtest/gtest.h>

#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <format>
#include <limits>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

// Writing and reading the text of a Settlement File.

using CityGrammar::BuiltInRuleFile;
using CityGrammar::BuiltInRuleFiles;
using CityGrammar::CompassSide;
using CityGrammar::Error;
using CityGrammar::ErrorCode;
using CityGrammar::PhaseSettings;
using CityGrammar::RailwaySettings;
using CityGrammar::Rank;
using CityGrammar::Region;
using CityGrammar::Result;
using CityGrammar::RiverSettings;
using CityGrammar::RuleFileText;
using CityGrammar::SettlementFile;
using CityGrammar::SettlementSettings;
using CityGrammar::Detail::Hash;
using CityGrammar::Detail::ParseVersion;
using CityGrammar::Detail::ReadSettlementFile;
using CityGrammar::Detail::StreamId;
using CityGrammar::Detail::Version;
using CityGrammar::Detail::VersionText;
using CityGrammar::Detail::WriteSettlementFile;

namespace {

constexpr Version kVersion = {.mMajor = 1, .mMinor = 2, .mPatch = 0};

// This version of City Grammar, from the project's version in CMake.
constexpr Version kProjectVersion = {.mMajor = CITY_GRAMMAR_TEST_VERSION_MAJOR,
                                     .mMinor = CITY_GRAMMAR_TEST_VERSION_MINOR,
                                     .mPatch = CITY_GRAMMAR_TEST_VERSION_PATCH};

constexpr auto kLargestSeed = static_cast<std::uint64_t>(std::numeric_limits<std::int64_t>::max());

PhaseSettings Phase(std::string era, std::int64_t mainBuildings) {
    return {.mEra = std::move(era), .mMainBuildings = mainBuildings};
}

SettlementFile OnePhase() {
    SettlementFile file;
    file.mSettings.mSeed = 4;
    file.mSettings.mPhases = {Phase("Pre-industrial", 130)};
    return file;
}

void ExpectSameSettings(const SettlementSettings& read, const SettlementSettings& written) {
    EXPECT_EQ(read.mSeed, written.mSeed);
    EXPECT_EQ(read.mBorough, written.mBorough);
    EXPECT_EQ(read.mRegion, written.mRegion);
    EXPECT_EQ(read.mRiver, written.mRiver);
    EXPECT_EQ(read.mRailway, written.mRailway);
    ASSERT_EQ(read.mPhases.size(), written.mPhases.size());
    for (std::size_t i = 0; i < read.mPhases.size(); ++i) {
        EXPECT_EQ(read.mPhases[i].mEra, written.mPhases[i].mEra) << i;
        EXPECT_EQ(read.mPhases[i].mMainBuildings, written.mPhases[i].mMainBuildings) << i;
        EXPECT_EQ(read.mPhases[i].mDistrictKind, written.mPhases[i].mDistrictKind) << i;
        EXPECT_EQ(read.mPhases[i].mRank, written.mPhases[i].mRank) << i;
    }
}

void ExpectSameRuleFiles(const std::vector<RuleFileText>& read,
                         const std::vector<RuleFileText>& written) {
    ASSERT_EQ(read.size(), written.size());
    for (std::size_t i = 0; i < read.size(); ++i) {
        EXPECT_EQ(read[i].mEra, written[i].mEra) << i;
        EXPECT_EQ(read[i].mText, written[i].mText) << i;
    }
}

// Writes `file` and reads it back, as kVersion, and returns what was read.
SettlementFile WrittenAndRead(const SettlementFile& file) {
    const Result<std::string> text = WriteSettlementFile(file, kVersion);
    if (!text.has_value()) {
        ADD_FAILURE() << text.error().mKeyPath << ": " << text.error().mMessage;
        return {};
    }
    const Result<SettlementFile> read = ReadSettlementFile(*text, kVersion);
    if (!read.has_value()) {
        ADD_FAILURE() << read.error().mLine << ":" << read.error().mColumn << " "
                      << read.error().mKeyPath << ": " << read.error().mMessage << "\n"
                      << *text;
        return {};
    }
    return *read;
}

void ExpectWrittenAndReadBack(const SettlementFile& file) {
    const SettlementFile read = WrittenAndRead(file);
    ExpectSameSettings(read.mSettings, file.mSettings);
    ExpectSameRuleFiles(read.mRuleFiles, file.mRuleFiles);
    EXPECT_EQ(read.mMadeWith, "1.2.0");
}

// A file with one Rule File of `text`, which comes back unchanged.
void ExpectTextReadBack(const std::string& text) {
    SettlementFile file = OnePhase();
    file.mRuleFiles = {{.mEra = "Test", .mText = text}};
    const SettlementFile read = WrittenAndRead(file);
    ASSERT_EQ(read.mRuleFiles.size(), 1U) << text;
    EXPECT_EQ(read.mRuleFiles[0].mText, text);
}

// The text of a file as kVersion writes it, with this line added at the end.
std::string Written(const SettlementFile& file, std::string_view added = {}) {
    const Result<std::string> text = WriteSettlementFile(file, kVersion);
    EXPECT_TRUE(text.has_value());
    return text.has_value() ? *text + std::string(added) : std::string{};
}

void ExpectMistake(std::string_view text, std::int32_t line, std::int32_t column,
                   std::string_view keyPath, std::string_view message,
                   Version thisVersion = kVersion) {
    const Result<SettlementFile> read = ReadSettlementFile(text, thisVersion);
    ASSERT_FALSE(read.has_value()) << text;
    const Error& error = read.error();
    EXPECT_EQ(error.mCode, ErrorCode::SettlementFileInvalid);
    EXPECT_EQ(error.mLine, line) << error.mMessage;
    EXPECT_EQ(error.mColumn, column) << error.mMessage;
    EXPECT_EQ(error.mKeyPath, keyPath) << error.mMessage;
    EXPECT_NE(error.mMessage.find(message), std::string::npos) << error.mMessage;
}

void ExpectOutOfRange(const SettlementFile& file, std::string_view keyPath,
                      std::string_view message) {
    const Result<std::string> text = WriteSettlementFile(file, kVersion);
    ASSERT_FALSE(text.has_value()) << *text;
    EXPECT_EQ(text.error().mCode, ErrorCode::OutOfRange);
    EXPECT_EQ(text.error().mKeyPath, keyPath);
    EXPECT_NE(text.error().mMessage.find(message), std::string::npos) << text.error().mMessage;
}

// ---- Writing

TEST(SettlementFile, WritesTheKeysInTheirOrder) {
    SettlementFile file;
    file.mSettings.mSeed = 4;
    file.mSettings.mPhases = {Phase("Pre-industrial", 130), Phase("Gründerzeit", 900)};
    file.mSettings.mPhases[0].mDistrictKind = "grown_town";
    file.mSettings.mPhases[0].mRank = Rank::SmallTown;
    file.mRuleFiles = {{.mEra = "Gründerzeit", .mText = "format = 1\n..."}};
    // Whatever was read before, the file is made with this version.
    file.mMadeWith = "0.9.0";
    EXPECT_EQ(Written(file), "format = 1\n"
                             "made_with = \"1.2.0\"\n"
                             "seed = 4\n"
                             "borough = false\n"
                             "region = \"centre_and_south\"\n"
                             "\n"
                             "[[phases]]\n"
                             "era = \"Pre-industrial\"\n"
                             "main_buildings = 130\n"
                             "district_kind = \"grown_town\"\n"
                             "rank = \"small_town\"\n"
                             "\n"
                             "[[phases]]\n"
                             "era = \"Gründerzeit\"\n"
                             "main_buildings = 900\n"
                             "\n"
                             "[[rule_files]]\n"
                             "era = \"Gründerzeit\"\n"
                             "text = '''\n"
                             "format = 1\n"
                             "...'''\n");
    // The same input gives the same bytes.
    EXPECT_EQ(Written(file), Written(file));
}

TEST(SettlementFile, WritesAFileWithoutRiverOrRailwayAsBefore) {
    SettlementFile file = OnePhase();
    file.mSettings.mBorough = true;
    file.mSettings.mRegion = Region::North;
    EXPECT_EQ(Written(file), "format = 1\n"
                             "made_with = \"1.2.0\"\n"
                             "seed = 4\n"
                             "borough = true\n"
                             "region = \"north\"\n"
                             "\n"
                             "[[phases]]\n"
                             "era = \"Pre-industrial\"\n"
                             "main_buildings = 130\n");
}

TEST(SettlementFile, WritesTheRiverAndTheRailwayBetweenTheRegionAndThePhases) {
    SettlementFile file = OnePhase();
    file.mSettings.mRiver =
        RiverSettings{.mSide = CompassSide::West, .mDistanceM = 280.0, .mWidthM = 45.5};
    file.mSettings.mRailway = RailwaySettings{};
    EXPECT_EQ(Written(file), "format = 1\n"
                             "made_with = \"1.2.0\"\n"
                             "seed = 4\n"
                             "borough = false\n"
                             "region = \"centre_and_south\"\n"
                             "\n"
                             "[river]\n"
                             "side = \"west\"\n"
                             "distance = 280\n"
                             "width = 45.5\n"
                             "\n"
                             "[railway]\n"
                             "\n"
                             "[[phases]]\n"
                             "era = \"Pre-industrial\"\n"
                             "main_buildings = 130\n");
    file.mSettings.mRiver = std::nullopt;
    file.mSettings.mRailway = RailwaySettings{.mSide = CompassSide::North, .mDistanceM = 280.1};
    EXPECT_NE(Written(file).find("region = \"centre_and_south\"\n\n[railway]\nside = "
                                 "\"north\"\ndistance = 280.1\n\n[[phases]]\n"),
              std::string::npos)
        << Written(file);
}

// The settings of each river and railway that a Settlement File can keep: each line alone, both
// and neither, each with no value, every single value and all values.
std::vector<SettlementSettings> SettingsWithLines() {
    std::vector<std::optional<RiverSettings>> rivers = {
        std::nullopt,
        RiverSettings{},
        RiverSettings{.mSide = CompassSide::North},
        RiverSettings{.mSide = CompassSide::East},
        RiverSettings{.mSide = CompassSide::South},
        RiverSettings{.mSide = CompassSide::West},
        RiverSettings{.mDistanceM = 280.0},
        RiverSettings{.mDistanceM = 280.1},
        RiverSettings{.mWidthM = 45.5},
        RiverSettings{.mWidthM = 8.0},
        RiverSettings{.mSide = CompassSide::West, .mDistanceM = 280.1, .mWidthM = 45.5}};
    std::vector<std::optional<RailwaySettings>> railways = {
        std::nullopt,
        RailwaySettings{},
        RailwaySettings{.mSide = CompassSide::North},
        RailwaySettings{.mSide = CompassSide::East},
        RailwaySettings{.mSide = CompassSide::South},
        RailwaySettings{.mSide = CompassSide::West},
        RailwaySettings{.mDistanceM = 430.0},
        RailwaySettings{.mDistanceM = 0.1 + 0.2},
        RailwaySettings{.mSide = CompassSide::East, .mDistanceM = 1499.999}};
    std::vector<SettlementSettings> all;
    for (const std::optional<RiverSettings>& river : rivers) {
        for (const std::optional<RailwaySettings>& railway : railways) {
            SettlementSettings settings = OnePhase().mSettings;
            settings.mRiver = river;
            settings.mRailway = railway;
            all.push_back(settings);
        }
    }
    return all;
}

TEST(SettlementFile, ReadsBackTheRiverAndTheRailwayToTheLastByte) {
    std::size_t checked = 0;
    for (const SettlementSettings& settings : SettingsWithLines()) {
        SettlementFile file;
        file.mSettings = settings;
        const std::string first = Written(file);
        SCOPED_TRACE(first);
        const Result<SettlementFile> read = ReadSettlementFile(first, kVersion);
        ASSERT_TRUE(read.has_value()) << read.error().mMessage;
        ExpectSameSettings(read->mSettings, settings);
        EXPECT_EQ(Written(*read), first);
        ++checked;
    }
    EXPECT_EQ(checked, 99U);
}

TEST(SettlementFile, WritesTheShortestNumberThatReadsBackTheSame) {
    // Numbers out of range are written too: Make a Settlement refuses them.
    const std::vector<std::pair<double, std::string_view>> numbers = {
        {280.0, "280"},
        {280.1, "280.1"},
        {45.5, "45.5"},
        {0.1 + 0.2, "0.30000000000000004"},
        {0.0, "0"},
        {-0.0, "-0.0"},
        {-3.0, "-3"},
        {1e-7, "1e-07"},
        {1e15, "1e+15"},
        {123456789.0, "123456789"},
        // Without an exponent this would be 12345678901234567000, beyond TOML's whole numbers.
        {12345678901234567e3, "1.2345678901234567e+19"},
        {1e300, "1e+300"}};
    for (const auto& [number, text] : numbers) {
        SettlementFile file = OnePhase();
        file.mSettings.mRiver = RiverSettings{.mWidthM = number};
        const std::string written = Written(file);
        EXPECT_NE(written.find(std::format("\nwidth = {}\n", text)), std::string::npos) << written;
        const Result<SettlementFile> read = ReadSettlementFile(written, kVersion);
        ASSERT_TRUE(read.has_value()) << read.error().mMessage << "\n" << written;
        ASSERT_TRUE(read->mSettings.mRiver.has_value());
        const std::optional<double> widthM = read->mSettings.mRiver->mWidthM;
        ASSERT_TRUE(widthM.has_value());
        EXPECT_EQ(*widthM, number) << text;
        EXPECT_EQ(std::signbit(*widthM), std::signbit(number)) << text;
        EXPECT_EQ(Written(*read), written);
    }
}

TEST(SettlementFile, WriterRefusesARiverOrRailwayValueThatIsNotFinite) {
    for (const double number :
         {std::numeric_limits<double>::infinity(), -std::numeric_limits<double>::infinity(),
          std::numeric_limits<double>::quiet_NaN()}) {
        SettlementFile file = OnePhase();
        file.mSettings.mRiver = RiverSettings{.mDistanceM = number};
        ExpectOutOfRange(file, "river.distance", "must be a finite number");
        file.mSettings.mRiver = RiverSettings{.mWidthM = number};
        ExpectOutOfRange(file, "river.width", "must be a finite number");
        file.mSettings.mRiver = std::nullopt;
        file.mSettings.mRailway = RailwaySettings{.mDistanceM = number};
        ExpectOutOfRange(file, "railway.distance", "must be a finite number");
    }
}

TEST(SettlementFile, WritesTheVersionOfCityGrammar) {
    const Result<std::string> text = CityGrammar::WriteSettlementFile(OnePhase());
    ASSERT_TRUE(text.has_value());
    const std::string version = VersionText(kProjectVersion);
    EXPECT_NE(text->find(std::format("made_with = \"{}\"\n", version)), std::string::npos) << *text;
    const Result<SettlementFile> read = CityGrammar::ReadSettlementFile(*text);
    ASSERT_TRUE(read.has_value()) << read.error().mMessage;
    EXPECT_EQ(read->mMadeWith, version);
}

TEST(SettlementFile, LeavesOutAnUnchangedBuiltInRuleFile) {
    ASSERT_FALSE(BuiltInRuleFiles().empty());
    const BuiltInRuleFile& builtIn = BuiltInRuleFiles().front();
    SettlementFile file = OnePhase();
    file.mRuleFiles = {{.mEra = std::string(builtIn.mEra), .mText = std::string(builtIn.mText)},
                       {.mEra = "Added", .mText = "format = 1\n"}};
    const std::string text = Written(file);
    EXPECT_EQ(text.find("[[rule_files]]"), text.rfind("[[rule_files]]")) << text;
    EXPECT_EQ(text.find(std::format("era = \"{}\"\ntext", builtIn.mEra)), std::string::npos);
    const SettlementFile read = WrittenAndRead(file);
    ASSERT_EQ(read.mRuleFiles.size(), 1U);
    EXPECT_EQ(read.mRuleFiles[0].mEra, "Added");
    // The same text for another Era stays.
    file.mRuleFiles[0].mEra = "Another";
    EXPECT_EQ(WrittenAndRead(file).mRuleFiles.size(), 2U);
}

TEST(SettlementFile, WriterRefusesASeedAboveTheLargestWholeNumberOfToml) {
    SettlementFile file = OnePhase();
    file.mSettings.mSeed = kLargestSeed + 1;
    ExpectOutOfRange(file, "seed", "above 9223372036854775807");
    file.mSettings.mSeed = std::numeric_limits<std::uint64_t>::max();
    ExpectOutOfRange(file, "seed", "above 9223372036854775807");
}

TEST(SettlementFile, WriterRefusesTextThatIsNotUtf8) {
    const std::string broken = "a\xC3";
    SettlementFile file = OnePhase();
    file.mRuleFiles = {{.mEra = "Test", .mText = "format = 1\n"},
                       {.mEra = "Other", .mText = broken}};
    ExpectOutOfRange(file, "rule_files[1].text", "not valid UTF-8");
    file.mRuleFiles[1] = {.mEra = broken, .mText = "format = 1\n"};
    ExpectOutOfRange(file, "rule_files[1].era", "not valid UTF-8");
    file = OnePhase();
    file.mSettings.mPhases.push_back(Phase(broken, 20));
    ExpectOutOfRange(file, "phases[1].era", "not valid UTF-8");
    file.mSettings.mPhases[1] = Phase("Gründerzeit", 20);
    file.mSettings.mPhases[1].mDistrictKind = "\xFF";
    ExpectOutOfRange(file, "phases[1].district_kind", "not valid UTF-8");
}

TEST(SettlementFile, WriterRefusesTwoRuleFilesForOneEra) {
    SettlementFile file = OnePhase();
    file.mRuleFiles = {{.mEra = "Test", .mText = "a"},
                       {.mEra = "Other", .mText = "b"},
                       {.mEra = "Test", .mText = "c"}};
    ExpectOutOfRange(file, "rule_files[2].era", "rule_files[0] and rule_files[2]");
}

TEST(SettlementFile, WriterRefusesASettlementWithoutAPhase) {
    SettlementFile file = OnePhase();
    file.mSettings.mPhases.clear();
    ExpectOutOfRange(file, "phases", "at least one Phase");
}

// ---- Writing and reading back

TEST(SettlementFile, ReadsBackTheSettings) {
    SettlementFile file = OnePhase();
    ExpectWrittenAndReadBack(file);
    file.mSettings.mBorough = true;
    file.mSettings.mRegion = Region::North;
    file.mSettings.mSeed = kLargestSeed;
    file.mSettings.mPhases = {Phase("Pre-industrial", 130), Phase("Gründerzeit", 900),
                              Phase("Contemporary", 20), Phase("Gründerzeit", 10'000)};
    file.mSettings.mPhases[0].mDistrictKind = "grown_town";
    file.mSettings.mPhases[1].mRank = Rank::Village;
    file.mSettings.mPhases[2].mDistrictKind = "";
    file.mSettings.mPhases[2].mRank = Rank::MiddleSizedTown;
    file.mSettings.mPhases[3].mRank = Rank::BigCity;
    ExpectWrittenAndReadBack(file);
    file.mSettings.mBorough = false;
    file.mSettings.mRegion = Region::CentreAndSouth;
    file.mSettings.mSeed = 0;
    ExpectWrittenAndReadBack(file);
}

TEST(SettlementFile, ReadsBackEachBuiltInRuleFileWithACharacterAdded) {
    for (const BuiltInRuleFile& builtIn : BuiltInRuleFiles()) {
        ExpectTextReadBack(std::string(builtIn.mText) + "#");
        ExpectTextReadBack("#" + std::string(builtIn.mText));
    }
}

TEST(SettlementFile, ReadsBackRuleFilesWhateverTheirText) {
    for (const std::string& text : std::vector<std::string>{
             "a = '''b'''\n",
             "format = 1\r\nera = \"Test\"\r\n",
             "format = 1",
             "\nformat = 1\n",
             "\n\n",
             "\n",
             "era = 'Test'",
             "era = 'Test''",
             "'",
             "\ta = \"\\\" \\n \"\"\" ü 🏠\n",
             "\"",
             "\"\"",
             "a\"",
             "\\",
             "a\\\n",
             "\r",
             "\x01\x1F\x7F\v\f\b",
             std::string("a\0b", 3),
             // A byte order mark first.
             std::string("\xEF\xBB\xBF") + "format = 1\n",
             "",
         }) {
        ExpectTextReadBack(text);
    }
}

TEST(SettlementFile, WritesARuleFileBetweenThreeQuotesWhenThatKeepsIt) {
    SettlementFile file = OnePhase();
    file.mRuleFiles = {{.mEra = "Test", .mText = "\ta = \"\\\" ü 🏠\n"}};
    EXPECT_NE(Written(file).find("text = '''\n\ta = \"\\\" ü 🏠\n'''\n"), std::string::npos);
    file.mRuleFiles[0].mText = "a = '''b'''\r\n";
    EXPECT_NE(Written(file).find("text = \"\"\"\na = '''b'''\\r\n\"\"\"\n"), std::string::npos)
        << Written(file);
}

// A random text of up to `most` characters: a mix of plain ones, quotes, backslashes, line ends,
// control characters and some beyond ASCII.
std::string RandomText(std::uint64_t index, std::size_t most) {
    constexpr std::array<std::string_view, 16> kPieces = {
        "a",    "Z",  " ",    "=",    "'", "\"", "\\",  "\n",
        "\r\n", "\t", "\x01", "\x7F", "ü", "🏠", "'''", "\"\"\""};
    const std::size_t length = Hash(20'261'229, StreamId::Choice, index, 0) % (most + 1);
    std::string text;
    for (std::size_t i = 0; i < length; ++i) {
        text += kPieces.at(Hash(20'261'229, StreamId::Choice, index, i + 1) % kPieces.size());
    }
    return text;
}

TEST(SettlementFile, ReadsBackRandomSettingsAndTexts) {
    constexpr std::uint64_t kCases = 1'000;
    constexpr std::uint64_t kSeed = 20'261'229;
    constexpr std::size_t kMostCharacters = 40;
    for (std::uint64_t index = 0; index < kCases; ++index) {
        // Each case draws from coordinates of its own.
        const auto draw = [index](std::uint64_t what) {
            return Hash(kSeed, StreamId::Shares, index, what);
        };
        SettlementFile file;
        file.mSettings.mSeed = draw(0) % (kLargestSeed + 1);
        file.mSettings.mBorough = draw(1) % 2 == 0;
        file.mSettings.mRegion = draw(2) % 2 == 0 ? Region::North : Region::CentreAndSouth;
        const std::uint64_t phases = 1 + (draw(3) % 4);
        for (std::uint64_t i = 0; i < phases; ++i) {
            PhaseSettings phase = Phase(RandomText((index << 8U) + i, kMostCharacters),
                                        static_cast<std::int64_t>(draw(10 + i)));
            if (draw(20 + i) % 2 == 0) {
                phase.mDistrictKind = RandomText((index << 8U) + 16 + i, kMostCharacters);
            }
            if (draw(30 + i) % 2 == 0) {
                phase.mRank = static_cast<Rank>(draw(40 + i) % 4);
            }
            file.mSettings.mPhases.push_back(phase);
        }
        const std::uint64_t ruleFiles = draw(4) % 4;
        for (std::uint64_t i = 0; i < ruleFiles; ++i) {
            // A number in front keeps the Eras apart.
            file.mRuleFiles.push_back(
                {.mEra = std::format("{}{}", i, RandomText((index << 8U) + 32 + i, 8)),
                 .mText = RandomText((index << 8U) + 48 + i, kMostCharacters * 4)});
        }
        SCOPED_TRACE(index);
        ExpectWrittenAndReadBack(file);
        if (HasFatalFailure() || HasNonfatalFailure()) {
            break;
        }
    }
}

// ---- Reading

TEST(SettlementFile, ReadsMissingSettingsAsTheyWere) {
    const Result<SettlementFile> read = ReadSettlementFile("format = 1\nmade_with = \"1.0.0\"\n"
                                                           "seed = 7\n[[phases]]\n"
                                                           "era = \"Test\"\nmain_buildings = 30\n",
                                                           kVersion);
    ASSERT_TRUE(read.has_value()) << read.error().mMessage;
    EXPECT_EQ(read->mSettings.mSeed, 7U);
    EXPECT_FALSE(read->mSettings.mBorough);
    EXPECT_EQ(read->mSettings.mRegion, Region::CentreAndSouth);
    ASSERT_EQ(read->mSettings.mPhases.size(), 1U);
    EXPECT_EQ(read->mSettings.mPhases[0].mDistrictKind, std::nullopt);
    EXPECT_EQ(read->mSettings.mPhases[0].mRank, std::nullopt);
    EXPECT_TRUE(read->mRuleFiles.empty());
    EXPECT_EQ(read->mMadeWith, "1.0.0");
}

TEST(SettlementFile, ChecksTheFormNotTheMeaning) {
    // No such Era or District Kind, too few Main Buildings, and a Rule File that isn't one.
    const Result<SettlementFile> read = ReadSettlementFile(
        "format = 1\nmade_with = \"1.2.0\"\nseed = 7\n"
        "[[phases]]\nera = \"Nowhen\"\nmain_buildings = -3\ndistrict_kind = \"nothing\"\n"
        "[[rule_files]]\nera = \"Nowhen\"\ntext = \"not = = TOML\"\n",
        kVersion);
    ASSERT_TRUE(read.has_value()) << read.error().mMessage;
    EXPECT_EQ(read->mSettings.mPhases.at(0).mMainBuildings, -3);
}

constexpr std::string_view kTop = "format = 1\nmade_with = \"1.2.0\"\nseed = 4\n";
constexpr std::string_view kPhase = "[[phases]]\nera = \"Test\"\nmain_buildings = 30\n";

std::string File(std::string_view top, std::string_view rest = kPhase) {
    return std::string(top) + std::string(rest);
}

TEST(SettlementFile, ReportsTextThatIsNotToml) {
    ExpectMistake(File(kTop, "[[phases]\n"), 4, 10, "", "not valid TOML");
}

TEST(SettlementFile, ReportsACharacterBeyondAsciiOutsideTexts) {
    ExpectMistake(File(std::string(kTop) + "borough = false ü\n"), 4, 17, "",
                  "a character beyond ASCII may only stand in a text in quotes or in a comment");
    ExpectMistake(File(kTop, "[[phases]]\nera = ünd\n"), 5, 7, "", "a character beyond ASCII");
}

TEST(SettlementFile, ReportsAKeyWithTooManyParts) {
    std::string key = "a";
    for (int i = 0; i < 20; ++i) {
        key += ".a";
    }
    ExpectMistake(File(kTop, key + " = 1\n"), 4, 1, "", "at most 16 parts");
}

TEST(SettlementFile, NeverCrashesOnListsInsideLists) {
    constexpr std::size_t kMany = 100'000;
    const Result<SettlementFile> read =
        ReadSettlementFile(File(std::string(kTop) + "seed = " + std::string(kMany, '[')), kVersion);
    ASSERT_FALSE(read.has_value());
    EXPECT_NE(read.error().mMessage.find("not valid TOML"), std::string::npos);
}

TEST(SettlementFile, ReportsAMissingKey) {
    ExpectMistake("made_with = \"1.2.0\"\nseed = 4\n" + std::string(kPhase), 1, 1, "format",
                  "needs `format = 1`");
    ExpectMistake("format = 1\nseed = 4\n" + std::string(kPhase), 1, 1, "made_with",
                  "needs `made_with`");
    ExpectMistake("format = 1\nmade_with = \"1.2.0\"\n" + std::string(kPhase), 1, 1, "seed",
                  "needs `seed`");
    ExpectMistake(File(kTop, "[[phases]]\nera = \"Test\"\n"), 4, 1, "phases[0].main_buildings",
                  "a Phase needs `main_buildings`");
    ExpectMistake(File(kTop, std::string(kPhase) + "[[phases]]\nmain_buildings = 30\n"), 7, 1,
                  "phases[1].era", "a Phase needs `era`");
    ExpectMistake(File(kTop, std::string(kPhase) + "[[rule_files]]\nera = \"Test\"\n"), 7, 1,
                  "rule_files[0].text", "a Rule File needs `text`");
}

TEST(SettlementFile, ReportsAValueOfTheWrongType) {
    ExpectMistake("format = \"1\"\nmade_with = \"1.2.0\"\nseed = 4\n" + std::string(kPhase), 1, 10,
                  "format", "must be a whole number");
    ExpectMistake(File("format = 1\nmade_with = \"1.2.0\"\nseed = 4.5\n"), 3, 8, "seed",
                  "`seed` must be a whole number");
    ExpectMistake(File("format = 1\nmade_with = \"1.2.0\"\nseed = -1\n"), 3, 8, "seed",
                  "from 0 to 9223372036854775807");
    ExpectMistake(File(std::string(kTop) + "borough = 1\n"), 4, 11, "borough", "`true` or `false`");
    ExpectMistake(File(std::string(kTop) + "region = 2\n"), 4, 10, "region",
                  "`north` or `centre_and_south`");
    ExpectMistake(File(kTop, "[[phases]]\nera = 3\nmain_buildings = 30\n"), 5, 7, "phases[0].era",
                  "must be a text");
    ExpectMistake(File(kTop, "[[phases]]\nera = \"Test\"\nmain_buildings = \"30\"\n"), 6, 18,
                  "phases[0].main_buildings", "must be a whole number");
    ExpectMistake(File(std::string(kTop) + "phases = 3\n", ""), 4, 10, "phases", "list of tables");
    ExpectMistake(File(std::string(kTop) + "rule_files = [1]\n"), 4, 14, "rule_files",
                  "list of tables");
}

TEST(SettlementFile, ReportsAnUnknownKeyWithASuggestion) {
    ExpectMistake(File(std::string(kTop) + "burrow = true\n"), 4, 1, "burrow", "no key called");
    ExpectMistake(File(std::string(kTop) + "boroguh = true\n"), 4, 1, "boroguh",
                  "Did you mean `borough`?");
    ExpectMistake(File(kTop, std::string(kPhase) + "rnak = \"village\"\n"), 7, 1, "phases[0].rnak",
                  "Did you mean `rank`?");
    ExpectMistake(File(kTop, std::string(kPhase) + "[[rule_files]]\nera = \"a\"\ntext = \"\"\n"
                                                   "txet = \"\"\n"),
                  10, 1, "rule_files[0].txet", "Did you mean `text`?");
}

TEST(SettlementFile, ReportsAMisspeltKeyRatherThanTheMissingOne) {
    const std::string phase(kPhase);
    ExpectMistake("vormat = 1\nmade_with = \"1.2.0\"\nseed = 4\n" + phase, 1, 1, "vormat",
                  "Did you mean `format`?");
    ExpectMistake("format = 1\nmade_width = \"1.2.0\"\nseed = 4\n" + phase, 2, 1, "made_width",
                  "Did you mean `made_with`?");
    ExpectMistake("format = 1\nmade_with = \"1.2.0\"\nsead = 4\n" + phase, 3, 1, "sead",
                  "Did you mean `seed`?");
    ExpectMistake(File(kTop, "[[phase]]\nera = \"Test\"\nmain_buildings = 30\n"), 4, 3, "phase",
                  "Did you mean `phases`?");
    ExpectMistake(File(kTop, "[[phases]]\nera = \"Test\"\nmain_building = 30\n"), 6, 1,
                  "phases[0].main_building", "Did you mean `main_buildings`?");
    ExpectMistake(File(kTop, phase + "[[rule_files]]\nera = \"Test\"\ntxet = \"\"\n"), 9, 1,
                  "rule_files[0].txet", "Did you mean `text`?");
    // An unknown key that misspells nothing, or another key, doesn't hide the missing one.
    ExpectMistake("format = 1\nmade_with = \"1.2.0\"\nriver = 4\n" + phase, 1, 1, "seed",
                  "needs `seed`");
    ExpectMistake("format = 1\nmade_with = \"1.2.0\"\nboroguh = true\n" + phase, 1, 1, "seed",
                  "needs `seed`");
}

TEST(SettlementFile, ReportsAnUnknownWordWithASuggestion) {
    ExpectMistake(File(std::string(kTop) + "region = \"nord\"\n"), 4, 10, "region",
                  "no Region called `nord`. Did you mean `north`?");
    ExpectMistake(File(kTop, std::string(kPhase) + "rank = \"smlal_town\"\n"), 7, 8,
                  "phases[0].rank", "no Rank called `smlal_town`. Did you mean `small_town`?");
}

TEST(SettlementFile, ReadsATableThatIsThereAsALine) {
    const Result<SettlementFile> read =
        ReadSettlementFile(File(std::string(kTop) + "[railway]\n"), kVersion);
    ASSERT_TRUE(read.has_value()) << read.error().mMessage;
    EXPECT_EQ(read->mSettings.mRiver, std::nullopt);
    EXPECT_EQ(read->mSettings.mRailway, RailwaySettings{});
    // A table written on one line is the same.
    const Result<SettlementFile> oneLine = ReadSettlementFile(
        File(std::string(kTop) + "river = { side = \"south\", width = 12 }\n"), kVersion);
    ASSERT_TRUE(oneLine.has_value()) << oneLine.error().mMessage;
    EXPECT_EQ(oneLine->mSettings.mRiver,
              (RiverSettings{.mSide = CompassSide::South, .mWidthM = 12.0}));
    EXPECT_EQ(oneLine->mSettings.mRailway, std::nullopt);
}

TEST(SettlementFile, ChecksTheFormOfTheLinesNotTheirLimits) {
    const Result<SettlementFile> read = ReadSettlementFile(
        File(std::string(kTop) + "[river]\ndistance = -5\nwidth = 1e9\n[railway]\n"
                                 "distance = 0\n"),
        kVersion);
    ASSERT_TRUE(read.has_value()) << read.error().mMessage;
    EXPECT_EQ(read->mSettings.mRiver, (RiverSettings{.mDistanceM = -5.0, .mWidthM = 1e9}));
    EXPECT_EQ(read->mSettings.mRailway, RailwaySettings{.mDistanceM = 0.0});
}

TEST(SettlementFile, ReportsEachMistakeInTheRiverAndTheRailway) {
    const std::string top(kTop);
    // Not a table.
    ExpectMistake(File(top + "river = 3\n"), 4, 9, "river", "`river` must be a table, `[river]`");
    ExpectMistake(File(top + "railway = \"east\"\n"), 4, 11, "railway",
                  "`railway` must be a table, `[railway]`");
    // Unknown keys, with a suggestion.
    ExpectMistake(File(top + "[river]\nwidht = 4\n"), 5, 1, "river.widht",
                  "no key called `widht`. Did you mean `width`?");
    ExpectMistake(File(top + "[railway]\nwidth = 4\n"), 5, 1, "railway.width",
                  "no key called `width`");
    ExpectMistake(File(top + "[railway]\nsied = \"east\"\n"), 5, 1, "railway.sied",
                  "Did you mean `side`?");
    ExpectMistake(File(top + "[river]\nharbour = true\n"), 5, 1, "river.harbour",
                  "no key called `harbour`");
    // The word of the side, with a suggestion.
    ExpectMistake(File(top + "[river]\nside = \"wset\"\n"), 5, 8, "river.side",
                  "no side called `wset`. Did you mean `west`?");
    ExpectMistake(File(top + "[railway]\nside = \"up\"\n"), 5, 8, "railway.side",
                  "no side called `up`");
    ExpectMistake(File(top + "[river]\nside = 1\n"), 5, 8, "river.side",
                  "`side` must be `north`, `east`, `south` or `west`");
    // The type of a number, and numbers that aren't finite.
    const std::string_view number = "must be a finite number of metres, such as 280 or 45.5";
    ExpectMistake(File(top + "[river]\ndistance = \"280\"\n"), 5, 12, "river.distance",
                  std::string("`distance` ") + std::string(number));
    ExpectMistake(File(top + "[river]\nwidth = true\n"), 5, 9, "river.width",
                  std::string("`width` ") + std::string(number));
    ExpectMistake(File(top + "[railway]\ndistance = [280]\n"), 5, 12, "railway.distance", number);
    for (const std::string_view notFinite : {"inf", "+inf", "-inf", "nan", "-nan"}) {
        ExpectMistake(File(top + std::format("[river]\nwidth = {}\n", notFinite)), 5, 9,
                      "river.width", number);
        ExpectMistake(File(top + std::format("[river]\ndistance = {}\n", notFinite)), 5, 12,
                      "river.distance", number);
        ExpectMistake(File(top + std::format("[railway]\ndistance = {}\n", notFinite)), 5, 12,
                      "railway.distance", number);
    }
    // The first mistake by line.
    ExpectMistake(File(top + "[river]\nside = \"no\"\nwidth = \"wide\"\n"), 5, 8, "river.side",
                  "no side called");
}

TEST(SettlementFile, ReportsTwoRuleFilesForOneEra) {
    const std::string ruleFile = "[[rule_files]]\nera = \"Test\"\ntext = \"\"\n";
    ExpectMistake(File(kTop, std::string(kPhase) + ruleFile + ruleFile), 11, 7, "rule_files[1].era",
                  "the Era `Test` has two Rule Files");
}

TEST(SettlementFile, ReportsNoPhase) {
    ExpectMistake(File(kTop, ""), 1, 1, "phases", "at least one Phase");
    ExpectMistake(File(std::string(kTop) + "phases = []\n", ""), 4, 10, "phases",
                  "at least one Phase");
}

TEST(SettlementFile, ReportsABrokenMadeWith) {
    for (const std::string_view version :
         {"\"1.2\"", "\"1.2.0.0\"", "\"v1.2.0\"", "\"1.2.-0\"", "\"1.+2.0\"", "\"1..0\"",
          "\"1.2.0 \"", "\"\"", "\"1.2.99999999999\"", "120"}) {
        ExpectMistake(File(std::format("format = 1\nmade_with = {}\nseed = 4\n", version)), 2, 13,
                      "made_with", "three whole numbers");
    }
}

TEST(SettlementFile, ReportsTheFirstMistakeInTheFile) {
    ExpectMistake(File(kTop, "[[phases]]\nera = 3\nmain_buildings = \"30\"\nrank = \"x\"\n"), 5, 7,
                  "phases[0].era", "must be a text");
    ExpectMistake(File(kTop, "[[phases]]\nrank = \"x\"\nmain_buildings = \"30\"\nera = 3\n"), 5, 8,
                  "phases[0].rank", "no Rank");
}

TEST(SettlementFile, ReportsAMistakeBeforeABrokenFormatOrMadeWith) {
    ExpectMistake("seed = \"4\"\nformat = 1\nmade_with = \"1.2\"\n" + std::string(kPhase), 1, 8,
                  "seed", "`seed` must be a whole number");
    ExpectMistake("seed = \"4\"\nformat = \"1\"\nmade_with = \"1.2.0\"\n" + std::string(kPhase), 1,
                  8, "seed", "`seed` must be a whole number");
    // A broken `made_with` still comes before a mistake behind it.
    ExpectMistake("format = 1\nmade_with = \"1.2\"\nseed = \"4\"\n" + std::string(kPhase), 2, 13,
                  "made_with", "three whole numbers");
}

TEST(SettlementFile, ReportsAFormatThatDoesNotExist) {
    ExpectMistake(File("format = 0\nmade_with = \"1.2.0\"\nseed = 4\n"), 1, 10, "format",
                  "there is no format 0");
}

// ---- Versions

std::string FileMadeWith(std::string_view version, std::string_view added = {}) {
    return std::format("format = 1\nmade_with = \"{}\"\nseed = 4\n{}{}", version, added, kPhase);
}

TEST(SettlementFile, RefusesAFileWithAHigherFirstNumber) {
    ExpectMistake(FileMadeWith("1.0.0"), 2, 13, "made_with",
                  "The file was made with City Grammar 1.0.0, and this version, 0.1.0, is too old",
                  {.mMajor = 0, .mMinor = 1, .mPatch = 0});
    // Whatever else the file holds.
    ExpectMistake(FileMadeWith("2.0.0", "river = 3\n"), 2, 13, "made_with",
                  "The file was made with City Grammar 2.0.0, and this version, 1.2.0, is too old");
    // The public reader is this version.
    const std::string next =
        VersionText({.mMajor = kProjectVersion.mMajor + 1, .mMinor = 0, .mPatch = 0});
    const Result<SettlementFile> read = CityGrammar::ReadSettlementFile(FileMadeWith(next));
    ASSERT_FALSE(read.has_value());
    EXPECT_NE(read.error().mMessage.find(std::format("{}, and this version, {}, is too old", next,
                                                     VersionText(kProjectVersion))),
              std::string::npos)
        << read.error().mMessage;
}

TEST(SettlementFile, RefusesAHigherFormat) {
    ExpectMistake("format = 2\nmade_with = \"1.3.0\"\nseed = 4\n" + std::string(kPhase), 1, 10,
                  "format", "made with City Grammar 1.3.0, and this version, 1.2.0, is too old");
    // A file that claims to be from this version or an older one isn't told that this one is too
    // old.
    for (const std::string_view version : {"1.2.0", "1.1.0"}) {
        const Result<SettlementFile> read = ReadSettlementFile(
            std::format("format = 2\nmade_with = \"{}\"\nseed = 4\n{}", version, kPhase), kVersion);
        ASSERT_FALSE(read.has_value());
        EXPECT_EQ(read.error().mKeyPath, "format");
        EXPECT_EQ(read.error().mMessage,
                  "format 2 is newer than format 1, which this version reads");
    }
}

TEST(SettlementFile, OpensAFileOfALaterVersionWithTheSameFirstNumber) {
    for (const std::string_view version : {"1.3.0", "1.2.1", "1.2.0", "1.0.0", "0.1.0"}) {
        const Result<SettlementFile> read = ReadSettlementFile(FileMadeWith(version), kVersion);
        ASSERT_TRUE(read.has_value()) << version << ": " << read.error().mMessage;
        EXPECT_EQ(read->mMadeWith, version);
    }
}

TEST(SettlementFile, RefusesAnUnknownKeyOrWordOfALaterVersion) {
    const std::string_view tooOld =
        "The file was made with City Grammar 1.3.0, and this version, 1.2.0, is too old";
    ExpectMistake(FileMadeWith("1.3.0", "canal = 3\n"), 4, 1, "canal", tooOld);
    ExpectMistake(FileMadeWith("1.3.0", "region = \"east\"\n"), 4, 10, "region", tooOld);
    ExpectMistake(FileMadeWith("1.2.1", "[canal]\nwidth_m = 3\n"), 4, 2, "canal",
                  "made with City Grammar 1.2.1, and this version, 1.2.0, is too old");
    ExpectMistake(FileMadeWith("1.2.1", "[river]\nwidth_m = 3\n"), 5, 1, "river.width_m",
                  "made with City Grammar 1.2.1, and this version, 1.2.0, is too old");
    ExpectMistake(FileMadeWith("1.3.0", "[railway]\nside = \"up\"\n"), 5, 8, "railway.side",
                  tooOld);
    // Before a mistake of another kind.
    ExpectMistake(FileMadeWith("1.3.0", "borough = 3\ncanal = 3\n"), 5, 1, "canal", tooOld);
}

TEST(SettlementFile, ReportsAnUnknownKeyOfThisVersionOrAnOlderOne) {
    for (const std::string_view version : {"1.2.0", "1.0.0"}) {
        const Result<SettlementFile> read =
            ReadSettlementFile(FileMadeWith(version, "canal = 3\n"), kVersion);
        ASSERT_FALSE(read.has_value());
        EXPECT_EQ(read.error().mMessage, "no key called `canal`");
    }
}

TEST(SettlementFile, ParsesVersions) {
    EXPECT_EQ(ParseVersion("1.2.3"), (Version{.mMajor = 1, .mMinor = 2, .mPatch = 3}));
    EXPECT_EQ(ParseVersion("4294967295.0.10"),
              (Version{.mMajor = 4'294'967'295, .mMinor = 0, .mPatch = 10}));
    for (const std::string_view broken : {"", "1", "1.2", "1.2.", "1.2.3.", ".1.2", "+1.2.3",
                                          "1.-2.3", "1.2.3a", " 1.2.3", "4294967296.0.0"}) {
        EXPECT_EQ(ParseVersion(broken), std::nullopt) << broken;
    }
    EXPECT_LT((Version{1, 2, 9}), (Version{1, 3, 0}));
    EXPECT_LT((Version{1, 9, 9}), (Version{2, 0, 0}));
}

// ---- Texts that are no Settlement File

TEST(SettlementFile, NeverCrashesOnRandomPiecesOfAFile) {
    SettlementFile file = OnePhase();
    file.mSettings.mPhases.push_back(Phase("Gründerzeit", 900));
    file.mSettings.mPhases[0].mRank = Rank::Village;
    file.mSettings.mPhases[1].mDistrictKind = "tenements";
    file.mRuleFiles = {{.mEra = "Test", .mText = "format = 1\n'''\"\n"},
                       {.mEra = "Other", .mText = "format = 1\n"}};
    const std::string whole = Written(file);
    constexpr std::uint64_t kSeed = 20'261'230;
    constexpr std::uint64_t kTexts = 200;
    std::size_t read = 0;
    std::size_t refused = 0;
    for (std::uint64_t index = 0; index < kTexts; ++index) {
        // Pieces of the file, each from a random place and of a random length, one after another.
        std::string text;
        const std::uint64_t pieces = 1 + (Hash(kSeed, StreamId::Shares, index, 0) % 8);
        for (std::uint64_t piece = 0; piece < pieces; ++piece) {
            const std::size_t start = Hash(kSeed, StreamId::Shares, index, piece, 1) % whole.size();
            const std::size_t length = Hash(kSeed, StreamId::Shares, index, piece, 2) % 80;
            text += whole.substr(start, length);
        }
        const Result<SettlementFile> result = ReadSettlementFile(text, kVersion);
        if (result.has_value()) {
            ++read;
        } else {
            ++refused;
            EXPECT_GE(result.error().mLine, 1) << text;
            EXPECT_GE(result.error().mColumn, 1) << text;
        }
    }
    EXPECT_EQ(read + refused, kTexts);
    EXPECT_GT(refused, kTexts / 2);
}

} // namespace
