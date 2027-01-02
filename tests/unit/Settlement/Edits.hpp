#pragma once

#include "Layout/Layout.hpp"
#include "Layout/LayoutHash.hpp"
#include "Settlement/SettlementAccess.hpp"
#include "fakes/RecordingLogSink.hpp"

#include <CityGrammar/Executor.hpp>
#include <CityGrammar/Log.hpp>
#include <CityGrammar/Progress.hpp>
#include <CityGrammar/Result.hpp>
#include <CityGrammar/RuleFiles.hpp>
#include <CityGrammar/Settlement.hpp>
#include <CityGrammar/SettlementSettings.hpp>

#include <gtest/gtest.h>

#include <algorithm>
#include <atomic>
#include <charconv>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

// Making a Settlement again after an edit, with the last one, and comparing it with the same made
// from scratch: for the tests of what an edit keeps (#373, #396).

namespace CityGrammar::Testing {

using CityGrammar::LogLevel;
using CityGrammar::LogSource;
using CityGrammar::MakeSettlement;
using CityGrammar::Progress;
using CityGrammar::Result;
using CityGrammar::Settlement;
using CityGrammar::SettlementSettings;
using CityGrammar::Step;
using CityGrammar::ThreadPool;
using CityGrammar::Detail::Layout;
using CityGrammar::Detail::LayoutDifferences;
using CityGrammar::Detail::LayoutOf;
using CityGrammar::Detail::SettlementAccess;
using CityGrammar::Detail::SettlementOrigin;

// The texts of the Rule Files, which a test may edit.
using Texts = std::vector<std::string>;

// The texts of the Rule Files that ship, in their order.
inline Texts ShippedTexts() {
    Texts texts;
    for (const CityGrammar::BuiltInRuleFile& file : CityGrammar::BuiltInRuleFiles()) {
        texts.emplace_back(file.mText);
    }
    return texts;
}

// The place of the Rule File of `era` among `texts`, as ShippedTexts gives them.
inline std::size_t PlaceOf(std::string_view era) {
    const auto files = CityGrammar::BuiltInRuleFiles();
    for (std::size_t i = 0; i < files.size(); ++i) {
        if (files[i].mEra == era) {
            return i;
        }
    }
    ADD_FAILURE() << "No Rule File ships for " << era;
    return 0;
}

inline std::vector<std::string_view> ViewsOf(const Texts& texts) {
    return {texts.begin(), texts.end()};
}

// `texts` with the Rule File of `era` edited: a comment added at its end.
inline Texts EditedAtEnd(Texts texts, std::string_view era) {
    texts[PlaceOf(era)] += "\n# An edit.\n";
    return texts;
}

// `texts` with the first `from` in the Rule File of `era` replaced by `to`; an empty `from` puts
// `to` at the top.
inline Texts Replaced(Texts texts, std::string_view era, std::string_view from,
                      std::string_view to) {
    std::string& text = texts[PlaceOf(era)];
    if (from.empty()) {
        text.insert(0, to);
        return texts;
    }
    const std::size_t at = text.find(from);
    if (at == std::string::npos) {
        ADD_FAILURE() << "The Rule File of " << era << " has no " << from;
        return texts;
    }
    text.replace(at, from.size(), to);
    return texts;
}

// `texts` with `lines` lines of comments added at the top of the Rule File of `era`.
inline Texts EditedAtTop(Texts texts, std::string_view era, int lines) {
    std::string top;
    for (int i = 0; i < lines; ++i) {
        top += "# A line added at the top.\n";
    }
    return Replaced(std::move(texts), era, "", top);
}

// What a call of MakeSettlement gave, and what the host heard of it.
struct Made {
    Result<Settlement> mSettlement;
    std::vector<Progress> mHeard = {};
    std::vector<RecordingLogSink::Record> mRecords = {};
};

// Makes a Settlement from `settings` and `texts` on `pool`, with `last`, and sets `stop` in the
// progress call `stopAt`, counted from 0, if there is one.
inline Made MakeWith(const SettlementSettings& settings, const Texts& texts, const Settlement* last,
                     ThreadPool& pool, std::optional<std::size_t> stopAt = std::nullopt) {
    RecordingLogSink sink(LogLevel::Info);
    std::atomic<bool> stop = false;
    std::vector<Progress> heard;
    const auto progress = [&](const Progress& call) {
        if (stopAt.has_value() && heard.size() == *stopAt) {
            stop = true;
        }
        heard.push_back(call);
    };
    const std::vector<std::string_view> views = ViewsOf(texts);
    Result<Settlement> made = MakeSettlement(settings, views, &pool, &sink, progress, &stop, last);
    return {.mSettlement = std::move(made), .mHeard = std::move(heard), .mRecords = sink.Records()};
}

// How the info record that says how many Phases were kept starts.
inline constexpr std::string_view kKeptRecord = "Kept ";

// The number after `marker` in the info record of `made` that says how many Phases were kept, or
// std::nullopt when it has no such record, more than one, or no number there.
inline std::optional<std::size_t> NumberInKeptRecord(const Made& made, std::string_view marker) {
    std::optional<std::size_t> kept;
    int records = 0;
    for (const RecordingLogSink::Record& record : made.mRecords) {
        const std::string_view message = record.mMessage;
        const std::size_t at = message.find(marker);
        if (record.mLevel != LogLevel::Info || record.mSource != LogSource::Settlement ||
            !message.starts_with(kKeptRecord) || at == std::string_view::npos) {
            continue;
        }
        ++records;
        std::size_t number = 0;
        const std::string_view rest = message.substr(at + marker.size());
        const auto [end, error] = std::from_chars(rest.data(), rest.data() + rest.size(), number);
        if (error == std::errc{}) {
            kept = number;
        }
    }
    return records == 1 ? kept : std::nullopt;
}

// How many Phases the info record of `made` says were kept, or std::nullopt when it has none, or
// more than one.
inline std::optional<std::size_t> KeptOf(const Made& made) {
    return NumberInKeptRecord(made, kKeptRecord);
}

// How many Phases `made` made, by the starts of Growth that the host heard.
inline std::size_t PhasesHeard(const Made& made) {
    return static_cast<std::size_t>(std::ranges::count_if(made.mHeard, [](const Progress& heard) {
        return heard.mStep == Step::Growth && heard.mShare == 0.0;
    }));
}

// The messages of the warnings of `made`.
inline std::vector<std::string> WarningsOf(const Made& made) {
    std::vector<std::string> warnings;
    for (const RecordingLogSink::Record& record : made.mRecords) {
        if (record.mLevel == LogLevel::Warning) {
            warnings.push_back(record.mMessage);
        }
    }
    return warnings;
}

// A failure for each way in which `edited` differs from `scratch`, the same settings made without
// a last Settlement: its Layout, field by field, its Phases and what it keeps of its origin.
inline void ExpectSame(const Settlement& edited, const Settlement& scratch) {
    for (const std::string& difference : LayoutDifferences(LayoutOf(edited), LayoutOf(scratch))) {
        ADD_FAILURE() << difference;
    }
    EXPECT_TRUE(std::ranges::equal(edited.Phases(), scratch.Phases()));
    // Names every field of SettlementOrigin, so that this doesn't compile when it gets a new one.
    // Both were made from the same settings and texts, so of those only the sizes are compared.
    const auto& [settings, ruleFiles, builtInRuleFile, resolvedPhases, keys, phaseEnds,
                 firstHalfEnds, greenMiddle] = SettlementAccess::OriginOf(edited);
    const SettlementOrigin& scratchOrigin = SettlementAccess::OriginOf(scratch);
    EXPECT_EQ(settings.mPhases.size(), scratchOrigin.mSettings.mPhases.size());
    EXPECT_EQ(settings.mSeed, scratchOrigin.mSettings.mSeed);
    EXPECT_EQ(ruleFiles.size(), scratchOrigin.mRuleFiles.size());
    EXPECT_EQ(builtInRuleFile, scratchOrigin.mBuiltInRuleFile);
    EXPECT_EQ(resolvedPhases, scratchOrigin.mResolvedPhases);
    EXPECT_EQ(keys, scratchOrigin.mKeys);
    EXPECT_EQ(phaseEnds, scratchOrigin.mPhaseEnds);
    EXPECT_EQ(firstHalfEnds, scratchOrigin.mFirstHalfEnds);
    EXPECT_TRUE(std::ranges::equal(greenMiddle, scratchOrigin.mGreenMiddle,
                                   [](const auto& a, const auto& b) {
                                       return a.mEastM == b.mEastM && a.mNorthM == b.mNorthM;
                                   }));
}

// Makes `settings` with `texts` from scratch, and checks that `edited`, made with a last
// Settlement, came to the same: the same Settlement, or the same mistake, and the same warnings.
inline void ExpectSameAsFromScratch(const Made& edited, const SettlementSettings& settings,
                                    const Texts& texts, ThreadPool& pool) {
    const Made scratch = MakeWith(settings, texts, nullptr, pool);
    ASSERT_EQ(edited.mSettlement.has_value(), scratch.mSettlement.has_value());
    if (!scratch.mSettlement.has_value()) {
        // Names every field of Error, so that this doesn't compile when it gets a new one.
        const auto& [code, message, keyPath, line, column, ruleFile] = edited.mSettlement.error();
        const CityGrammar::Error& expected = scratch.mSettlement.error();
        EXPECT_EQ(code, expected.mCode);
        EXPECT_EQ(message, expected.mMessage);
        EXPECT_EQ(keyPath, expected.mKeyPath);
        EXPECT_EQ(line, expected.mLine);
        EXPECT_EQ(column, expected.mColumn);
        EXPECT_EQ(ruleFile, expected.mRuleFile);
        return;
    }
    ExpectSame(*edited.mSettlement, *scratch.mSettlement);
    EXPECT_EQ(WarningsOf(edited), WarningsOf(scratch));
}

// How many first halves of Phases the info record of `made` says were kept, besides the whole
// Phases, or std::nullopt when it has none, or more than one.
inline std::optional<std::size_t> HalvesKeptOf(const Made& made) {
    return NumberInKeptRecord(made, "and the streets and Blocks of ");
}

// The number of the first Main Building of each Phase of `layout`, as DescribeBuilding takes it.
inline std::vector<std::uint32_t> FirstMainBuildingOfEachPhase(const Layout& layout) {
    std::vector<std::optional<std::uint32_t>> first(layout.mPhases.size());
    for (std::size_t i = 0; i < layout.mFootprints.size(); ++i) {
        const CityGrammar::Detail::Footprint& footprint = layout.mFootprints[i];
        if (footprint.mPart != CityGrammar::Detail::BuildingPart::MainBuilding) {
            continue;
        }
        const std::uint32_t block = layout.mLots[footprint.mLot].mBlock;
        const std::uint32_t phase = layout.mDistricts[layout.mBlocks[block].mDistrict].mPhase;
        if (!first[phase].has_value()) {
            first[phase] = static_cast<std::uint32_t>(i);
        }
    }
    std::vector<std::uint32_t> buildings;
    for (const std::optional<std::uint32_t>& building : first) {
        EXPECT_TRUE(building.has_value());
        if (building.has_value()) {
            buildings.push_back(*building);
        }
    }
    return buildings;
}

} // namespace CityGrammar::Testing
