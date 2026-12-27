#pragma once

#include "Rules/RuleFile.hpp"

#include <gtest/gtest.h>

#include <fstream>
#include <iterator>
#include <string>
#include <string_view>
#include <vector>

// What the tests of Rule Files share: reading a file from tests/rules, listing the names in what
// was read, and checking how many Main Buildings fit.
namespace RuleFileChecks {

/// The text of the Rule File `name` in tests/rules. Fails the test when it can't be read.
inline std::string ReadTestRules(std::string_view name) {
    std::ifstream file(std::string(CITY_GRAMMAR_TEST_RULES "/") + std::string(name),
                       std::ios::binary);
    EXPECT_TRUE(file.good()) << name;
    return {std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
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

/// Checks that `kind` says how many Main Buildings fit: `count` of them per `per`.
inline void ExpectMainBuildingsFit(const CityGrammar::Detail::DistrictKind& kind,
                                   CityGrammar::Detail::MainBuildingsPer per, double count) {
    ASSERT_TRUE(kind.mMainBuildingsFit.has_value()) << kind.mName;
    EXPECT_EQ(kind.mMainBuildingsFit->mPer, per) << kind.mName;
    EXPECT_EQ(kind.mMainBuildingsFit->mCount.mValue, count) << kind.mName;
}

} // namespace RuleFileChecks
