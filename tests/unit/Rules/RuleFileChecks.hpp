#pragma once

#include "Rules/RuleFile.hpp"

#include <CityGrammar/Result.hpp>
#include <CityGrammar/RuleFiles.hpp>

#include <gtest/gtest.h>

#include <algorithm>
#include <cctype>
#include <cstddef>
#include <format>
#include <fstream>
#include <iterator>
#include <optional>
#include <span>
#include <sstream>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

// What the tests of Rule Files share: reading a file from tests/rules or one built into the
// library, listing the names in what was read, checking how many Main Buildings fit, and writing
// roofs and church towers as short texts.
namespace RuleFileChecks {

/// The text of the Rule File `name` in tests/rules. Fails the test when it can't be read.
inline std::string ReadTestRules(std::string_view name) {
    std::ifstream file(std::string(CITY_GRAMMAR_TEST_RULES "/") + std::string(name),
                       std::ios::binary);
    EXPECT_TRUE(file.good()) << name;
    return {std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
}

/// Replaces the first `from` in `text` by `to`. Fails the test when `from` doesn't stand in it.
inline void ReplaceOnce(std::string& text, std::string_view from, std::string_view to) {
    const std::size_t at = text.find(from);
    EXPECT_NE(at, std::string::npos) << from;
    if (at != std::string::npos) {
        text.replace(at, from.size(), to);
    }
}

/// `builtIn`, read. Fails the test, saying where, when it has a mistake.
inline std::optional<CityGrammar::Detail::RuleFile>
ReadBuiltIn(const CityGrammar::BuiltInRuleFile& builtIn) {
    const CityGrammar::Result<CityGrammar::Detail::RuleFile> read =
        CityGrammar::Detail::ReadRuleFile(builtIn.mText);
    if (!read.has_value()) {
        ADD_FAILURE() << builtIn.mEra << ": " << read.error().mMessage << " at "
                      << read.error().mLine << ":" << read.error().mColumn << ", "
                      << read.error().mKeyPath;
        return std::nullopt;
    }
    return read.value();
}

/// The built-in Rule File of the Era `era`, or null after a failure that the test reports.
inline const CityGrammar::BuiltInRuleFile* BuiltInOfEra(std::string_view era) {
    const auto builtIn = std::ranges::find(CityGrammar::BuiltInRuleFiles(), era,
                                           &CityGrammar::BuiltInRuleFile::mEra);
    if (builtIn == CityGrammar::BuiltInRuleFiles().end()) {
        ADD_FAILURE() << "no built-in Rule File of the Era " << era;
        return nullptr;
    }
    return &*builtIn;
}

/// The built-in Rule File of the Era `era`, read. Fails the test when there is none or it has a
/// mistake.
inline std::optional<CityGrammar::Detail::RuleFile> ReadBuiltInOfEra(std::string_view era) {
    const CityGrammar::BuiltInRuleFile* builtIn = BuiltInOfEra(era);
    if (builtIn == nullptr) {
        return std::nullopt;
    }
    return ReadBuiltIn(*builtIn);
}

/// Gives the District Kinds of `file`, the Rule File of the Pre-industrial Era, the Main Buildings
/// per 100 m of street front that the tests of Growth were measured with, before the list of 200
/// Settlements tuned them in the file (#160): 5.3 in villages and 11 in old town centres. The
/// tests of Growth check how close it comes to the street front asked for, and the sizes it makes
/// of it, so they keep these values and don't move with each tuning. Fails the test for a District
/// Kind without the value.
inline void PinGrowthTestDensities(CityGrammar::Detail::RuleFile& file) {
    for (CityGrammar::Detail::DistrictKind& kind : file.mDistrictKinds) {
        if (!kind.mMainBuildingsFit.has_value()) {
            ADD_FAILURE() << kind.mName << " has no main_buildings_per_100_m";
            continue;
        }
        const bool town = kind.mName == "grown_town" || kind.mName == "planned_town";
        kind.mMainBuildingsFit->mCount.mValue = town ? 11.0 : 5.3;
    }
}

/// The built-in Rule File of the Pre-industrial Era, read, with the values of the tests of Growth
/// (PinGrowthTestDensities). Fails the test when it can't be read.
inline std::optional<CityGrammar::Detail::RuleFile> ReadPreIndustrialOfGrowthTests() {
    std::optional<CityGrammar::Detail::RuleFile> file = ReadBuiltInOfEra("Pre-industrial");
    if (file.has_value()) {
        PinGrowthTestDensities(*file);
    }
    return file;
}

/// The names of `rules`, in their order.
inline std::vector<std::string>
RuleNames(const std::vector<CityGrammar::Detail::RuleDefinition>& rules) {
    std::vector<std::string> names;
    for (const CityGrammar::Detail::RuleDefinition& rule : rules) {
        names.push_back(rule.mName);
    }
    return names;
}

/// The keys of the values of `technique`, in their order.
inline std::vector<std::string> Keys(const CityGrammar::Detail::Technique& technique) {
    std::vector<std::string> keys;
    for (const auto& value : technique.mValues) {
        keys.push_back(value.mKey);
    }
    return keys;
}

/// The rule called `name` in `rules`, or null when there is none.
inline const CityGrammar::Detail::RuleDefinition*
FindRule(const std::vector<CityGrammar::Detail::RuleDefinition>& rules, std::string_view name) {
    for (const CityGrammar::Detail::RuleDefinition& rule : rules) {
        if (rule.mName == name) {
            return &rule;
        }
    }
    return nullptr;
}

/// The District Kind called `name` in `file`, or null when there is none.
inline const CityGrammar::Detail::DistrictKind* FindKind(const CityGrammar::Detail::RuleFile& file,
                                                         std::string_view name) {
    const auto found =
        std::ranges::find(file.mDistrictKinds, name, &CityGrammar::Detail::DistrictKind::mName);
    return found != file.mDistrictKinds.end() ? &*found : nullptr;
}

/// Checks that `kind` says how many Main Buildings fit: `count` of them per `per`.
inline void ExpectMainBuildingsFit(const CityGrammar::Detail::DistrictKind& kind,
                                   CityGrammar::Detail::MainBuildingsPer per, double count) {
    ASSERT_TRUE(kind.mMainBuildingsFit.has_value()) << kind.mName;
    EXPECT_EQ(kind.mMainBuildingsFit->mPer, per) << kind.mName;
    EXPECT_EQ(kind.mMainBuildingsFit->mCount.mValue, count) << kind.mName;
}

/// The condition `when`, short: "building.part is main_building" for a word, and "(condition)"
/// for any other.
inline std::string DescribeWhen(const CityGrammar::Detail::Condition& when) {
    if (when.mKind == CityGrammar::Detail::ConditionKind::IsWord) {
        return std::format("{} is {}", when.mName.mText, when.mWord);
    }
    return "(condition)";
}

/// What a case gives, short, after its condition: "when building.part is main_building: 0.75".
template <class T>
std::string DescribeCase(const CityGrammar::Detail::Case<T>& read, std::string_view what) {
    std::string text;
    if (read.mWhen.has_value()) {
        text += std::format("when {}: ", DescribeWhen(read.mWhen->mValue));
    }
    if (read.mChance.has_value()) {
        text += "(chance) ";
    }
    return text + std::string(what);
}

/// Shares, as the file writes them, such as "50%: mansard | rest: gabled".
inline std::string DescribeShares(const CityGrammar::Detail::Shares& shares) {
    std::string text;
    for (const CityGrammar::Detail::Share& share : shares.mParts) {
        if (!text.empty()) {
            text += " | ";
        }
        switch (share.mKind) {
        case CityGrammar::Detail::ShareKind::Percent:
            text += std::format("{}%", share.mPercent);
            break;
        case CityGrammar::Detail::ShareKind::Slider:
            text += share.mSlider.mText;
            break;
        case CityGrammar::Detail::ShareKind::Rest:
            text += "rest";
            break;
        }
        const std::string* word = std::get_if<std::string>(&share.mResult);
        const double* number = std::get_if<double>(&share.mResult);
        text += word != nullptr ? std::format(": {}", *word)
                                : std::format(": {}", number != nullptr ? *number : 0.0);
    }
    return text;
}

/// Cases of a word or shares, short, such as "when building.part is main_building: 50%: mansard |
/// 50%: gabled; gabled". A word is named out of `words`, in the order of Word.
template <class Word>
std::string
DescribeCases(const CityGrammar::Detail::Cases<CityGrammar::Detail::WordOrShares<Word>>& cases,
              std::span<const std::string_view> words) {
    std::string text;
    for (const auto& read : cases) {
        if (!text.empty()) {
            text += "; ";
        }
        std::string what;
        if (const auto* word = std::get_if<Word>(&read.mDo.mValue)) {
            what = words[static_cast<std::size_t>(*word)];
        } else if (const auto* shares =
                       std::get_if<CityGrammar::Detail::Shares>(&read.mDo.mValue)) {
            what = DescribeShares(*shares);
        }
        text += DescribeCase(read, what);
    }
    return text;
}

/// Cases of a calculation, short, such as "when building.roof is hipped: 0.9; 0.75". A calculation
/// that is more than a number is "(calculation)".
inline std::string
DescribeCases(const CityGrammar::Detail::Cases<CityGrammar::Detail::Calculation>& cases) {
    std::string text;
    for (const auto& read : cases) {
        if (!text.empty()) {
            text += "; ";
        }
        const CityGrammar::Detail::Calculation& value = read.mDo.mValue;
        text += DescribeCase(read, value.mKind == CityGrammar::Detail::CalculationKind::Number
                                       ? std::format("{}", value.mNumber)
                                       : std::string("(calculation)"));
    }
    return text;
}

/// `text`, a Rule File, without its sections `[kind.buildings]` and the choices per building that
/// only they ask: each such section up to the next table, and each line of `per = "building"` whose
/// choice no line that is kept names, but one that defines a choice of the same name. A name
/// counts where neither side of it continues it, as `width` does in `lot.width` or `row_width`.
inline std::string WithoutBuildings(std::string_view text) {
    std::istringstream lines{std::string(text)};
    std::vector<std::string> kept;
    std::vector<std::size_t> perBuilding;
    bool inBuildings = false;
    for (std::string line; std::getline(lines, line);) {
        if (line.starts_with("[")) {
            inBuildings = line.ends_with(".buildings]");
        }
        if (inBuildings) {
            continue;
        }
        if (line.find("per = \"building\"") != std::string::npos) {
            perBuilding.push_back(kept.size());
        }
        kept.push_back(line);
    }
    const auto continues = [](char c) {
        return (std::isalnum(static_cast<unsigned char>(c)) != 0) || c == '_' || c == '.';
    };
    const auto names = [&continues](const std::string& line, std::string_view name) {
        for (std::size_t at = line.find(name); at != std::string::npos;
             at = line.find(name, at + 1)) {
            const bool before = at > 0 && continues(line[at - 1]);
            const bool after = at + name.size() < line.size() && continues(line[at + name.size()]);
            if (!before && !after) {
                return true;
            }
        }
        return false;
    };
    std::vector<bool> dropped(kept.size(), false);
    for (const std::size_t choice : perBuilding) {
        const std::string& line = kept[choice];
        const std::string name = line.substr(0, line.find_first_of(" ="));
        bool asked = false;
        // A choice of the same name in another District Kind doesn't ask it.
        for (std::size_t i = 0; i < kept.size() && !asked; ++i) {
            const bool defines = kept[i].substr(0, kept[i].find_first_of(" =")) == name;
            asked = !defines && !kept[i].starts_with("#") && names(kept[i], name);
        }
        dropped[choice] = !asked;
    }
    std::string without;
    for (std::size_t i = 0; i < kept.size(); ++i) {
        if (!dropped[i]) {
            without += kept[i] + "\n";
        }
    }
    return without;
}

/// A Rule File read whole, and read WithoutBuildings.
struct WithAndWithoutBuildings {
    CityGrammar::Detail::RuleFile mWith;
    CityGrammar::Detail::RuleFile mWithout;
};

/// The built-in Rule File of the Era `era`, read whole and WithoutBuildings. Expects each of its
/// District Kinds to have rules of Buildings, and to lose them, its colours and some of its
/// choices without them. Gives nothing after a failure that the test reports.
inline std::optional<WithAndWithoutBuildings>
ReadBuiltInWithAndWithoutBuildings(std::string_view era) {
    const CityGrammar::BuiltInRuleFile* builtIn = BuiltInOfEra(era);
    if (builtIn == nullptr) {
        return std::nullopt;
    }
    std::optional<CityGrammar::Detail::RuleFile> with = ReadBuiltIn(*builtIn);
    CityGrammar::Result<CityGrammar::Detail::RuleFile> without =
        CityGrammar::Detail::ReadRuleFile(WithoutBuildings(builtIn->mText));
    if (!with.has_value() || !without.has_value()) {
        ADD_FAILURE() << era << " without its sections of Buildings: "
                      << (without.has_value() ? "" : without.error().mMessage) << " at "
                      << (without.has_value() ? 0 : without.error().mLine);
        return std::nullopt;
    }
    const auto& kinds = with->mDistrictKinds;
    EXPECT_EQ(without->mDistrictKinds.size(), kinds.size());
    for (std::size_t kind = 0; kind < std::min(kinds.size(), without->mDistrictKinds.size());
         ++kind) {
        const CityGrammar::Detail::DistrictKind& plain = without->mDistrictKinds[kind];
        EXPECT_FALSE(kinds[kind].mBuildingsRules.empty()) << kinds[kind].mName;
        EXPECT_TRUE(plain.mBuildingsRules.empty()) << plain.mName;
        EXPECT_TRUE(plain.mWallColour.empty()) << plain.mName;
        EXPECT_LT(plain.mChoices.size(), kinds[kind].mChoices.size()) << plain.mName;
    }
    return WithAndWithoutBuildings{.mWith = std::move(with).value(),
                                   .mWithout = std::move(without).value()};
}

} // namespace RuleFileChecks
