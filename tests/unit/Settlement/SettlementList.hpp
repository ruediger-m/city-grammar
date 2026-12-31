#pragma once

#include "Basics/Hash.hpp"
#include "Layout/Layout.hpp"
#include "Layout/LayoutCheck.hpp"
#include "Layout/LayoutHash.hpp"
#include "Placement/Amenities.hpp"
#include "Rules/Facts.hpp"
#include "Rules/RuleFile.hpp"
#include "Rules/Sliders.hpp"
#include "Settlement/SettlementAccess.hpp"
#include "fakes/RecordingLogSink.hpp"
#include "unit/Layout/StoreysTable.hpp"

#include <CityGrammar/Executor.hpp>
#include <CityGrammar/Log.hpp>
#include <CityGrammar/Result.hpp>
#include <CityGrammar/RuleFiles.hpp>
#include <CityGrammar/Settlement.hpp>
#include <CityGrammar/SettlementSettings.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <format>
#include <fstream>
#include <istream>
#include <map>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

// The list of 200 Settlements that every build checks, the eight checks that each of them has to
// pass, and the limits on the number of Main Buildings. The tests over the list
// (SettlementListTest.cpp) and the program beside them (tests/tools/SettlementChecks.cpp) share
// them, so this header needs no GoogleTest. Every random value comes from Hash with a seed, so the
// list is the same on every system.
namespace SettlementList {

using CityGrammar::PhaseSettings;
using CityGrammar::Region;
using CityGrammar::SettlementSettings;
using CityGrammar::Detail::Hash;
using CityGrammar::Detail::Layout;
using CityGrammar::Detail::StreamId;

/// Whether this build has the sanitizers on, as the preset `linux-sanitizers` does: then only
/// kSanitizerShare of the list runs.
#if defined(__SANITIZE_ADDRESS__)
inline constexpr bool kSanitizers = true;
#elif defined(__has_feature)
#if __has_feature(address_sanitizer)
inline constexpr bool kSanitizers = true;
#else
inline constexpr bool kSanitizers = false;
#endif
#else
inline constexpr bool kSanitizers = false;
#endif

/// A District Kind of the Pre-industrial Era and the Main Buildings a first Phase of it may ask
/// for, as ResolvePhases allows them (Growth/Phases.hpp).
struct KindSizes {
    std::string_view mDistrictKind;
    std::int64_t mFewest = 0;
    std::int64_t mMost = 0;
};

/// The District Kinds of rules/pre_industrial.toml, in file order, with their sizes.
inline constexpr std::array<KindSizes, 4> kKindSizes = {
    KindSizes{.mDistrictKind = "village", .mFewest = 20, .mMost = 350},
    KindSizes{.mDistrictKind = "grown_town", .mFewest = 80, .mMost = 200},
    KindSizes{.mDistrictKind = "planned_town", .mFewest = 80, .mMost = 200},
    KindSizes{.mDistrictKind = "green_village", .mFewest = 20, .mMost = 45},
};

/// One of the examples, which the list makes with other seeds.
struct Example {
    /// The group it gives the Settlements of the list, such as "village".
    std::string_view mGroup;
    std::string_view mDistrictKind;
    std::int64_t mMainBuildings = 0;
};

/// The examples: example 1 of tests/examples/, a village of round a green of 20, whose settings
/// ExampleSettlementsTest compares with its file, and the village of 150 and the old town centres
/// of 130 in both forms, which MakeSettlementTest makes with seed 1.
inline constexpr std::array<Example, 4> kExamples = {
    Example{.mGroup = "example-1", .mDistrictKind = "green_village", .mMainBuildings = 20},
    Example{.mGroup = "village", .mDistrictKind = "village", .mMainBuildings = 150},
    Example{.mGroup = "grown_town", .mDistrictKind = "grown_town", .mMainBuildings = 130},
    Example{.mGroup = "planned_town", .mDistrictKind = "planned_town", .mMainBuildings = 130},
};

/// How many Settlements the list makes of each example, and how many with random settings.
inline constexpr std::size_t kSeedsOfEachExample = 25;
inline constexpr std::size_t kRandomSettlements = 100;
inline constexpr std::size_t kListSize =
    (kExamples.size() * kSeedsOfEachExample) + kRandomSettlements;

/// The first seed of each example in the list: its Settlements take this one and those after it.
/// Seed 1, that of the examples themselves, is not among them.
inline constexpr std::uint64_t kFirstSeedOfExamples = 101;

/// The seed that the random settings of the list are drawn from.
inline constexpr std::uint64_t kSeedOfRandomSettings = 20'261'230;

/// The group of the Settlements with random settings.
inline constexpr std::string_view kRandomGroup = "random";

/// How many parts the list is cut into, each run by a CTest case of its own, so that CTest spreads
/// them over all cores (IndicesOfPart).
inline constexpr std::size_t kParts = 20;

/// Under the sanitizers, only every kSanitizerShare-th Settlement of the list runs: 20 of 200.
inline constexpr std::size_t kSanitizerShare = 10;

/// One Settlement of the list.
struct Listed {
    /// Its name, which the list of known mistakes uses, such as "village-seed-101" or "random-7".
    std::string mName = {};
    /// Its example's group, or kRandomGroup.
    std::string mGroup = {};
    SettlementSettings mSettings = {};
};

/// The settings of one Pre-industrial Phase of `districtKind` that asks for `mainBuildings`.
[[nodiscard]] inline SettlementSettings PreIndustrial(std::uint64_t seed,
                                                      std::string_view districtKind,
                                                      std::int64_t mainBuildings,
                                                      Region region = Region::CentreAndSouth) {
    return {.mSeed = seed,
            .mBorough = false,
            .mRegion = region,
            .mPhases = {PhaseSettings{.mEra = "Pre-industrial",
                                      .mMainBuildings = mainBuildings,
                                      .mDistrictKind = std::string(districtKind)}}};
}

/// Random values for one case, drawn one after the other from Hash(seed, StreamId::Choice, index,
/// count), so that each case has coordinates of its own.
class RandomValues {
public:
    /// The values of case `index` of `seed`, from the first on.
    RandomValues(std::uint64_t seed, std::uint64_t index) : mSeed(seed), mIndex(index) {}

    /// The next value as a whole hash.
    std::uint64_t NextHash() { return Hash(mSeed, StreamId::Choice, mIndex, mCount++); }

    /// The next value, from `lowest` to `highest`, both included.
    std::int64_t Between(std::int64_t lowest, std::int64_t highest) {
        const auto count = static_cast<std::uint64_t>(highest - lowest + 1);
        return lowest + static_cast<std::int64_t>(NextHash() % count);
    }

    /// The next value, in [0, 1).
    double Unit() { return CityGrammar::Detail::ToUnitDouble(NextHash()); }

private:
    std::uint64_t mSeed = 0;
    std::uint64_t mIndex = 0;
    std::uint64_t mCount = 0;
};

/// Random settings of a Pre-industrial Settlement, case `index` of `seed`: a District Kind of
/// kKindSizes, Main Buildings within its sizes, a Region and a seed, each equally likely.
[[nodiscard]] inline SettlementSettings RandomSettings(std::uint64_t seed, std::uint64_t index) {
    RandomValues random(seed, index);
    const KindSizes& kind = kKindSizes[static_cast<std::size_t>(
        random.Between(0, static_cast<std::int64_t>(kKindSizes.size()) - 1))];
    const std::int64_t mainBuildings = random.Between(kind.mFewest, kind.mMost);
    const Region region = random.Between(0, 1) == 0 ? Region::North : Region::CentreAndSouth;
    const std::uint64_t settlementSeed = random.NextHash() % 1'000'000;
    return PreIndustrial(settlementSeed, kind.mDistrictKind, mainBuildings, region);
}

/// The list of 200: first kSeedsOfEachExample Settlements of each example, in the order of
/// kExamples, with seeds from kFirstSeedOfExamples on, then kRandomSettlements with random
/// settings (RandomSettings with kSeedOfRandomSettings).
[[nodiscard]] inline const std::vector<Listed>& TheList() {
    static const std::vector<Listed> list = [] {
        std::vector<Listed> all;
        for (const Example& example : kExamples) {
            for (std::size_t i = 0; i < kSeedsOfEachExample; ++i) {
                const std::uint64_t seed = kFirstSeedOfExamples + i;
                all.push_back({.mName = std::format("{}-seed-{}", example.mGroup, seed),
                               .mGroup = std::string(example.mGroup),
                               .mSettings = PreIndustrial(seed, example.mDistrictKind,
                                                          example.mMainBuildings)});
            }
        }
        for (std::size_t i = 0; i < kRandomSettlements; ++i) {
            all.push_back({.mName = std::format("random-{}", i),
                           .mGroup = std::string(kRandomGroup),
                           .mSettings = RandomSettings(kSeedOfRandomSettings, i)});
        }
        return all;
    }();
    return list;
}

/// The indices in TheList of the Settlements of part `part`, of kParts: those whose index i has
/// i % kParts == part. Under the sanitizers, only every kSanitizerShare-th Settlement runs, from
/// the first on, and part p holds the p-th of them, so that every part still holds some.
[[nodiscard]] inline std::vector<std::size_t> IndicesOfPart(std::size_t part) {
    std::vector<std::size_t> indices;
    for (std::size_t i = 0; i < TheList().size(); ++i) {
        const bool runs = !kSanitizers || i % kSanitizerShare == 0;
        const std::size_t place = kSanitizers ? i / kSanitizerShare : i;
        if (runs && place % kParts == part) {
            indices.push_back(i);
        }
    }
    return indices;
}

/// The settings as one line for people, with what `city-grammar generate` needs to make the same
/// Settlement, such as "seed 7, --phase Pre-industrial:150:village, Region centre_and_south".
[[nodiscard]] inline std::string Describe(const SettlementSettings& settings) {
    std::string text = std::format("seed {}", settings.mSeed);
    for (const PhaseSettings& phase : settings.mPhases) {
        text += std::format(", --phase {}:{}", phase.mEra, phase.mMainBuildings);
        if (phase.mDistrictKind.has_value()) {
            text += ":" + *phase.mDistrictKind;
        }
    }
    text += std::format(", Region {}", CityGrammar::Detail::RegionWord(settings.mRegion));
    if (settings.mBorough) {
        text += ", Borough";
    }
    return text;
}

/// The texts of the built-in Rule Files.
[[nodiscard]] inline const std::vector<std::string_view>& BuiltInTexts() {
    static const std::vector<std::string_view> texts = [] {
        std::vector<std::string_view> all;
        for (const CityGrammar::BuiltInRuleFile& file : CityGrammar::BuiltInRuleFiles()) {
            all.push_back(file.mText);
        }
        return all;
    }();
    return texts;
}

/// The index in BuiltInTexts of the Rule File of the Pre-industrial Era, or none.
[[nodiscard]] inline std::optional<std::size_t> PreIndustrialText() {
    for (std::size_t i = 0; i < BuiltInTexts().size(); ++i) {
        if (BuiltInTexts()[i].find(R"(era = "Pre-industrial")") != std::string_view::npos) {
            return i;
        }
    }
    return std::nullopt;
}

/// How far the Main Buildings made may stray from those asked for in a Phase that asks for
/// `asked`, as a share of `asked`: 30 % under 100, 25 % from 100 to 499 and 10 % from 500 on. The
/// same limit holds for a whole Settlement of 500 or more.
[[nodiscard]] inline double AllowedStray(std::int64_t asked) {
    if (asked < 100) {
        return 0.30;
    }
    if (asked < 500) {
        return 0.25;
    }
    return 0.10;
}

/// The share by which `made` Main Buildings stray from `asked`, which is more than 0: negative when
/// fewer were made.
[[nodiscard]] inline double Stray(std::int64_t asked, std::int64_t made) {
    return static_cast<double>(made - asked) / static_cast<double>(asked);
}

/// Whether `made` Main Buildings stray from `asked` further than AllowedStray lets them. A stray of
/// exactly the limit is still within it.
[[nodiscard]] inline bool StraysBeyondLimit(std::int64_t asked, std::int64_t made) {
    return std::abs(Stray(asked, made)) > AllowedStray(asked);
}

/// What one Settlement made and what the checks found in it.
struct Checked {
    /// The Layout made with kManyThreads, or none when it couldn't be made.
    std::optional<Layout> mLayout = std::nullopt;
    /// One line for each failure of the eight checks, each starting with its check, such as
    /// "check 1: Footprint 3 and Footprint 4 overlap"; empty when it passes all of them.
    std::vector<std::string> mFailures = {};
};

/// What the program beside the tests counts over its Settlements, and whether its run passes.
struct Tally {
    /// How many Settlements were checked.
    std::size_t mMade = 0;
    /// How many of them failed one of the eight checks, or couldn't be made.
    std::size_t mFailed = 0;
    /// How many of them strayed too far from the Main Buildings asked for.
    std::size_t mStrayed = 0;

    /// Counts one Settlement, whose checks found `checked` and whose Main Buildings stray beyond
    /// AllowedStray when `strays`.
    void Count(const Checked& checked, bool strays) {
        ++mMade;
        mFailed += checked.mFailures.empty() ? 0U : 1U;
        mStrayed += strays ? 1U : 0U;
    }

    /// Whether every Settlement passed the eight checks. A stray doesn't fail the run: a few of
    /// the Phases may stray beyond their limit, and the test over the list of 200 holds how many.
    [[nodiscard]] bool Passed() const { return mFailed == 0; }
};

/// What the older Phases of `layout`, a Layout of one Phase, made: nothing but the Centre, which
/// the first Phase sets before anything else and no later Phase moves, and the river, which is
/// there before the first Phase, with whether it lies in a Borough.
[[nodiscard]] inline Layout OlderPhasesOfOne(const Layout& layout) {
    Layout older;
    older.mCentre = layout.mCentre;
    older.mRiver = layout.mRiver;
    older.mLinesInBorough = layout.mRiver.has_value() && layout.mLinesInBorough;
    return older;
}

/// The threads of the second Layout that check 7 compares with the one made on one thread.
inline constexpr std::size_t kManyThreads = 8;

/// The eight checks that every Settlement of the list has to pass:
/// 1. CheckLayout, with its kinds for buildings on streets or older land, and for Lots or Blocks
///    that overlap;
/// 2. Lots and Blocks not overlapping, and 3. every Phase touching the Settlement, and
///    5. Blocks up to 5 ha, which CheckLayout checks too, so its mistakes of those kinds count
///    under their own number;
/// 4. the Amenities in their place (CheckAmenities), with the log of making the Settlement;
/// 6. CheckOlderPhasesKept, which compares the Layout with what its older Phases made: the
///    Settlement of the same settings without their last Phase (CheckSix). A Settlement of one
///    Phase has none of them, so the older Layout holds only the Centre (OlderPhasesOfOne);
/// 7. the same Layout with one and with kManyThreads threads (LayoutDifferences);
/// 8. the storeys of the Main Buildings within the table of tests/tables/storeys.toml
///    (CheckStoreys).
class Checker {
public:
    /// A checker for the Rule Files `texts`, which reads them and the storeys table. Ready() says
    /// whether that worked, and Error() what went wrong if not.
    explicit Checker(std::span<const std::string_view> texts)
        : mTexts(texts.begin(), texts.end()), mOne(1), mMany(kManyThreads) {
        for (const std::string_view text : mTexts) {
            CityGrammar::Result<CityGrammar::Detail::RuleFile> file =
                CityGrammar::Detail::ReadRuleFile(text);
            if (!file.has_value()) {
                mError = file.error().mMessage;
                return;
            }
            mFiles.push_back(std::move(file).value());
        }
        std::optional<CityGrammar::Detail::StoreysTable> table =
            StoreysTableFile::ReadTestTable(mError);
        if (table.has_value()) {
            mTable = std::move(*table);
            mReady = true;
        }
    }

    /// Whether the Rule Files and the storeys table could be read, so that Check can run.
    [[nodiscard]] bool Ready() const { return mReady; }
    /// What went wrong when the checker isn't Ready(); empty otherwise.
    [[nodiscard]] const std::string& Error() const { return mError; }

    /// Makes the Settlement of `settings` on one thread and on kManyThreads, and runs the eight
    /// checks on it.
    [[nodiscard]] Checked Check(const SettlementSettings& settings) {
        Checked checked;
        CityGrammar::Testing::RecordingLogSink sink(CityGrammar::LogLevel::Warning);
        CityGrammar::Result<CityGrammar::Settlement> many =
            CityGrammar::MakeSettlement(settings, mTexts, &mMany, &sink);
        if (!many.has_value()) {
            checked.mFailures.push_back("not made: " + many.error().mMessage);
            return checked;
        }
        const Layout& layout = CityGrammar::Detail::LayoutOf(*many);
        for (const CityGrammar::Detail::LayoutMistake& mistake :
             CityGrammar::Detail::CheckLayout(layout)) {
            checked.mFailures.push_back(std::format("check {}: {}", NumberOfCheck(mistake.mKind),
                                                    CityGrammar::Detail::Describe(mistake)));
        }
        const std::vector<CityGrammar::Testing::RecordingLogSink::Record> recorded = sink.Records();
        std::vector<CityGrammar::LogRecord> records;
        for (const CityGrammar::Testing::RecordingLogSink::Record& record : recorded) {
            records.push_back({.mLevel = record.mLevel,
                               .mSource = record.mSource,
                               .mMessage = record.mMessage,
                               .mTime = record.mTime});
        }
        for (const std::string& mistake :
             CityGrammar::Detail::CheckAmenities(layout, mFiles, settings, records)) {
            checked.mFailures.push_back("check 4: " + mistake);
        }
        for (std::string& failure : CheckSix(settings, layout)) {
            checked.mFailures.push_back(std::move(failure));
        }
        const CityGrammar::Result<CityGrammar::Settlement> one =
            CityGrammar::MakeSettlement(settings, mTexts, &mOne, nullptr);
        if (!one.has_value()) {
            checked.mFailures.push_back("check 7: not made on one thread: " + one.error().mMessage);
        } else {
            for (const std::string& difference : CityGrammar::Detail::LayoutDifferences(
                     CityGrammar::Detail::LayoutOf(*one), layout)) {
                checked.mFailures.push_back("check 7: " + difference);
            }
        }
        for (const CityGrammar::Detail::LayoutMistake& mistake :
             CityGrammar::Detail::CheckStoreys(layout, mTable)) {
            checked.mFailures.push_back("check 8: " + CityGrammar::Detail::Describe(mistake));
        }
        checked.mLayout = layout;
        return checked;
    }

    /// Check 6 of `layout`, made from `settings`: CheckOlderPhasesKept against the Layout of the
    /// same settings without their last Phase, made on one thread, or, for a Settlement of one
    /// Phase, against OlderPhasesOfOne. One line for each failure, each starting with "check 6: ".
    [[nodiscard]] std::vector<std::string> CheckSix(const SettlementSettings& settings,
                                                    const Layout& layout) {
        std::vector<std::string> failures;
        std::optional<CityGrammar::Result<CityGrammar::Settlement>> older;
        if (settings.mPhases.size() > 1) {
            SettlementSettings withoutLast = settings;
            withoutLast.mPhases.pop_back();
            older = CityGrammar::MakeSettlement(withoutLast, mTexts, &mOne, nullptr);
            if (!older->has_value()) {
                failures.push_back("check 6: not made without the last Phase: " +
                                   older->error().mMessage);
                return failures;
            }
        }
        const Layout before = older.has_value() ? CityGrammar::Detail::LayoutOf(older->value())
                                                : OlderPhasesOfOne(layout);
        for (const CityGrammar::Detail::LayoutMistake& mistake :
             CityGrammar::Detail::CheckOlderPhasesKept(before, layout)) {
            failures.push_back("check 6: " + CityGrammar::Detail::Describe(mistake));
        }
        return failures;
    }

    /// The number of the check that finds a mistake of `kind` of CheckLayout: 2, 3 or 5 for the
    /// kinds that those checks name, and 1 for every other.
    [[nodiscard]] static int NumberOfCheck(CityGrammar::Detail::LayoutMistake::Kind kind) {
        using Kind = CityGrammar::Detail::LayoutMistake::Kind;
        switch (kind) {
        case Kind::LotsOverlap:
        case Kind::BlocksOverlap:
            return 2;
        case Kind::PhaseWithoutDistrict:
        case Kind::DistrictApart:
            return 3;
        case Kind::BlockTooLarge:
            return 5;
        default:
            return 1;
        }
    }

private:
    std::vector<std::string_view> mTexts;
    std::vector<CityGrammar::Detail::RuleFile> mFiles;
    CityGrammar::Detail::StoreysTable mTable;
    CityGrammar::ThreadPool mOne;
    CityGrammar::ThreadPool mMany;
    bool mReady = false;
    std::string mError;
};

/// The known mistakes: the Settlements of the list, by name, whose mistakes the change that found
/// them didn't cause, each with the number of its ticket.
using KnownMistakes = std::map<std::string, std::string, std::less<>>;

/// The known mistakes in the text of `in`: comments that start with `#`, empty lines, and lines of
/// the form `name #ticket`, such as `random-7 #250`. At any other line, or a name twice, it returns
/// none and sets `error` to a sentence that quotes the line.
[[nodiscard]] inline std::optional<KnownMistakes> ReadKnownMistakes(std::istream& in,
                                                                    std::string& error) {
    KnownMistakes known;
    std::string line;
    while (std::getline(in, line)) {
        if (!line.empty() && line.back() == '\r') {
            line.pop_back();
        }
        if (line.empty() || line.front() == '#') {
            continue;
        }
        const std::size_t space = line.find(" #");
        const std::string name = line.substr(0, space);
        const std::string ticket = space == std::string::npos ? "" : line.substr(space + 2);
        const bool ticketIsNumber = !ticket.empty() && std::ranges::all_of(ticket, [](char c) {
            return c >= '0' && c <= '9';
        });
        if (name.empty() || name.find(' ') != std::string::npos || !ticketIsNumber ||
            !known.emplace(name, ticket).second) {
            error = "a line of the known mistakes that can't be read: " + line;
            return std::nullopt;
        }
    }
    return known;
}

/// The known mistakes of tests/settlements/known-mistakes.txt, or none with `error` set.
[[nodiscard]] inline std::optional<KnownMistakes> ReadKnownMistakesFile(std::string& error) {
    std::ifstream file(CITY_GRAMMAR_TEST_SETTLEMENTS "/known-mistakes.txt", std::ios::binary);
    if (!file.good()) {
        error = "can't open " CITY_GRAMMAR_TEST_SETTLEMENTS "/known-mistakes.txt";
        return std::nullopt;
    }
    return ReadKnownMistakes(file, error);
}

/// The Rule File `text` with each of its Sliders moved to a random position from `seed` and
/// `index`, each step from `min` to `max` equally likely, or the error of MoveSlider.
[[nodiscard]] inline CityGrammar::Result<std::string>
WithRandomSliders(std::string_view text, std::uint64_t seed, std::uint64_t index) {
    CityGrammar::Result<CityGrammar::Detail::RuleFile> file =
        CityGrammar::Detail::ReadRuleFile(text);
    if (!file.has_value()) {
        return CityGrammar::Unexpected(file.error());
    }
    std::string moved(text);
    RandomValues random(seed, index);
    for (const CityGrammar::Detail::SliderDefinition& slider : file->mSliders) {
        const auto steps = static_cast<std::int64_t>((slider.mMax - slider.mMin) / slider.mStep);
        const double value =
            std::min(slider.mMax,
                     slider.mMin + (static_cast<double>(random.Between(0, steps)) * slider.mStep));
        CityGrammar::Result<std::string> next =
            CityGrammar::Detail::MoveSlider(moved, slider.mName, value);
        if (!next.has_value()) {
            return next;
        }
        moved = std::move(next).value();
    }
    return moved;
}

/// The texts of the built-in Rule Files with `text` in place of the one of the Pre-industrial Era.
[[nodiscard]] inline std::vector<std::string_view> WithPreIndustrial(std::string_view text) {
    std::vector<std::string_view> texts = BuiltInTexts();
    if (const std::optional<std::size_t> at = PreIndustrialText()) {
        texts[*at] = text;
    }
    return texts;
}

} // namespace SettlementList
