#include "Basics/Stop.hpp"
#include "Growth/Phases.hpp"
#include "Layout/Layout.hpp"
#include "Layout/LayoutCheck.hpp"
#include "Placement/Amenities.hpp"
#include "Rules/CompleteRuleFile.hpp"
#include "Rules/RuleFile.hpp"
#include "Settlement/SettlementAccess.hpp"
#include "Settlement/TrialSettings.hpp"

#include <CityGrammar/Log.hpp>
#include <CityGrammar/Result.hpp>
#include <CityGrammar/RuleFileTrial.hpp>
#include <CityGrammar/RuleFiles.hpp>
#include <CityGrammar/Settlement.hpp>
#include <CityGrammar/SettlementSettings.hpp>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <format>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace CityGrammar::Detail {

namespace {

// The fewest and the most Main Buildings that a Phase after the first may ask for, after a first
// Phase of kTrialFirstPhaseMainBuildings, as ResolvePhases checks them.
constexpr std::int64_t kFewestMainBuildings = 20;
constexpr std::int64_t kMostMainBuildings = 10'000;

// How a District Kind is used when it has its turn.
enum class Use : std::uint8_t {
    Starts,
    Grows,
};

// How `kind` is used the time `turn`, counted from 0, that it has its turn.
Use UseOf(const DistrictKind& kind, std::size_t turn) {
    if (!FirstPhaseTechnique(kind).empty()) {
        return Use::Starts;
    }
    if (StartsAsLaterPhase(kind) && turn % 2 == 0) {
        return Use::Starts;
    }
    return Use::Grows;
}

} // namespace

std::vector<TrialSettings> TrialSettingsOf(const RuleFile& file) {
    std::vector<TrialSettings> all;
    const std::size_t kinds = file.mDistrictKinds.size();
    if (kinds == 0) {
        return all;
    }
    all.reserve(kTrialSettlements);
    for (std::size_t i = 0; i < kTrialSettlements; ++i) {
        const DistrictKind& kind = file.mDistrictKinds[i % kinds];
        const std::size_t turn = i / kinds;
        const std::int64_t wanted = kTrialMainBuildings.at(turn);
        SettlementSettings settings{.mSeed = i + 1};
        if (UseOf(kind, turn) == Use::Starts) {
            const MainBuildingsRange range = FirstPhaseMainBuildings(kind);
            settings.mPhases.push_back(
                {.mEra = file.mEra,
                 .mMainBuildings = std::clamp(wanted, range.mFewest, range.mMost),
                 .mDistrictKind = kind.mName});
        } else {
            settings.mPhases.push_back({.mEra = std::string(kPreIndustrial),
                                        .mMainBuildings = kTrialFirstPhaseMainBuildings,
                                        .mDistrictKind = std::string(kTrialFirstPhaseDistrictKind),
                                        .mRank = Rank::SmallTown});
            settings.mPhases.push_back(
                {.mEra = file.mEra,
                 .mMainBuildings = std::clamp(wanted, kFewestMainBuildings,
                                              kMostMainBuildings - kTrialFirstPhaseMainBuildings),
                 .mDistrictKind = kind.mName});
        }
        all.push_back({.mSettings = std::move(settings), .mDistrictKind = kind.mName});
    }
    return all;
}

std::vector<std::string> LeftOutOfTrial(const RuleFile& file) {
    std::vector<std::string> leftOut;
    for (std::size_t i = kTrialSettlements; i < file.mDistrictKinds.size(); ++i) {
        leftOut.push_back(file.mDistrictKinds[i].mName);
    }
    return leftOut;
}

double AllowedMainBuildingsStray(std::int64_t asked) noexcept {
    if (asked < 100) {
        return 0.30;
    }
    if (asked < 500) {
        return 0.25;
    }
    return 0.10;
}

std::optional<std::string> StrayHint(std::size_t phase, std::int64_t asked, std::int64_t made) {
    const double stray = static_cast<double>(made - asked) / static_cast<double>(asked);
    const double allowed = AllowedMainBuildingsStray(asked);
    if (std::abs(stray) <= allowed) {
        return std::nullopt;
    }
    return std::format("Phase {} made {} of the {} Main Buildings it asked for: {:.1f} % {}, where "
                       "{:.0f} % may be.",
                       phase + 1, made, asked, 100.0 * std::abs(stray),
                       stray < 0.0 ? "fewer" : "more", 100.0 * allowed);
}

} // namespace CityGrammar::Detail

namespace CityGrammar {

namespace {

using Detail::Layout;

// A mistake that a check found, as a sentence: with a capital letter and a full stop.
std::string AsSentence(std::string text) {
    if (!text.empty() && text.front() >= 'a' && text.front() <= 'z') {
        text.front() = static_cast<char>(text.front() - 'a' + 'A');
    }
    if (!text.ends_with('.')) {
        text += '.';
    }
    return text;
}

// Passes every record on to the host's sink, when it wants it, and keeps the warnings, which
// CheckAmenities reads.
class KeepingLogSink final : public LogSink {
public:
    explicit KeepingLogSink(LogSink* host) noexcept : mHost(host) {}

    [[nodiscard]] LogLevel HighestLevel() const noexcept override {
        return mHost == nullptr ? LogLevel::Warning
                                : std::max(LogLevel::Warning, mHost->HighestLevel());
    }

    void Write(const LogRecord& record) noexcept override {
        if (mHost != nullptr && record.mLevel <= mHost->HighestLevel()) {
            mHost->Write(record);
        }
        if (record.mLevel <= LogLevel::Warning) {
            mKept.push_back({.mLevel = record.mLevel,
                             .mSource = record.mSource,
                             .mMessage = std::string(record.mMessage),
                             .mTime = record.mTime});
        }
    }

    // The records kept so far. They refer to the sink's own copies of their messages, so they
    // stay valid until the next Write.
    [[nodiscard]] std::vector<LogRecord> Kept() const {
        std::vector<LogRecord> records;
        records.reserve(mKept.size());
        for (const KeptRecord& kept : mKept) {
            records.push_back({.mLevel = kept.mLevel,
                               .mSource = kept.mSource,
                               .mMessage = kept.mMessage,
                               .mTime = kept.mTime});
        }
        return records;
    }

private:
    struct KeptRecord {
        LogLevel mLevel = LogLevel::Warning;
        LogSource mSource = LogSource::Host;
        std::string mMessage;
        std::chrono::system_clock::time_point mTime;
    };

    LogSink* mHost;
    std::vector<KeptRecord> mKept;
};

// Makes and checks Settlements with one Rule File.
class Trial {
public:
    Trial(std::vector<std::string_view> texts, Executor* executor, LogSink* logSink,
          ProgressRef progress, const std::atomic<bool>* stop) noexcept
        : mTexts(std::move(texts)), mExecutor(executor), mLogSink(logSink), mProgress(progress),
          mStop(stop) {}

    // The Settlement of `trial`, made and checked, or ErrorCode::Stopped.
    Result<TrialSettlement> Run(Detail::TrialSettings trial) {
        TrialSettlement tried{.mSettings = std::move(trial.mSettings),
                              .mDistrictKind = std::move(trial.mDistrictKind)};
        KeepingLogSink sink(mLogSink);
        Result<Settlement> made =
            MakeSettlement(tried.mSettings, mTexts, mExecutor, &sink, mProgress, mStop);
        if (!made) {
            if (made.error().mCode == ErrorCode::Stopped) {
                return Unexpected(std::move(made).error());
            }
            tried.mError = std::move(made).error();
            return tried;
        }
        const std::span<const SettlementPhase> phases = made->Phases();
        tried.mPhases.assign(phases.begin(), phases.end());
        const Layout& layout = Detail::SettlementAccess::LayoutOf(*made);
        for (const Detail::LayoutMistake& mistake : Detail::CheckLayout(layout)) {
            tried.mMistakes.push_back(AsSentence(Detail::Describe(mistake)));
        }
        if (tried.mSettings.mPhases.size() > 1) {
            Result<std::vector<std::string>> kept = OlderPhasesKept(tried.mSettings, layout);
            if (!kept) {
                return Unexpected(std::move(kept).error());
            }
            for (std::string& mistake : *kept) {
                tried.mMistakes.push_back(std::move(mistake));
            }
        }
        const std::vector<LogRecord> records = sink.Kept();
        for (std::string& mistake :
             Detail::CheckAmenities(layout, Detail::SettlementAccess::OriginOf(*made).mRuleFiles,
                                    tried.mSettings, records)) {
            tried.mMistakes.push_back(AsSentence(std::move(mistake)));
        }
        const std::size_t last = tried.mPhases.size() - 1;
        if (std::optional<std::string> hint =
                Detail::StrayHint(last, tried.mPhases[last].mMainBuildingsAsked,
                                  tried.mPhases[last].mMainBuildingsMade)) {
            tried.mHints.push_back(std::move(*hint));
        }
        return tried;
    }

private:
    // The mistakes of CheckOlderPhasesKept in `layout`, made of `settings`, against the Settlement
    // of their first Phase alone, or ErrorCode::Stopped.
    Result<std::vector<std::string>> OlderPhasesKept(const SettlementSettings& settings,
                                                     const Layout& layout) {
        SettlementSettings first = settings;
        first.mPhases.resize(1);
        // Its log is that of a Settlement the host didn't ask for, so it goes to no sink.
        Result<Settlement> older =
            MakeSettlement(first, mTexts, mExecutor, nullptr, mProgress, mStop);
        std::vector<std::string> mistakes;
        if (!older) {
            if (older.error().mCode == ErrorCode::Stopped) {
                return Unexpected(std::move(older).error());
            }
            mistakes.push_back(std::format("Its first Phase alone couldn't be made: {}",
                                           AsSentence(older.error().mMessage)));
            return mistakes;
        }
        for (const Detail::LayoutMistake& mistake :
             Detail::CheckOlderPhasesKept(Detail::SettlementAccess::LayoutOf(*older), layout)) {
            mistakes.push_back(AsSentence(Detail::Describe(mistake)));
        }
        return mistakes;
    }

    std::vector<std::string_view> mTexts;
    Executor* mExecutor;
    LogSink* mLogSink;
    ProgressRef mProgress;
    const std::atomic<bool>* mStop;
};

// The texts of the Rule Files to make the Settlements with: `text` first, so that it takes the
// place of the built-in one of its Era, since MakeSettlement builds an Era with the first Rule File
// for it, and the built-in ones after it.
std::vector<std::string_view> TextsWith(std::string_view text) {
    std::vector<std::string_view> texts{text};
    for (const BuiltInRuleFile& file : BuiltInRuleFiles()) {
        texts.push_back(file.mText);
    }
    return texts;
}

} // namespace

Result<RuleFileTrial> TryRuleFile(std::string_view text, Executor* executor, LogSink* logSink,
                                  ProgressRef progress, const std::atomic<bool>* stop,
                                  TrialRef tried) noexcept {
    Result<Detail::RuleFile> file = Detail::ReadRuleFile(text);
    if (!file) {
        return Unexpected(std::move(file).error());
    }
    if (Result<void> complete = Detail::CheckComplete(file.value()); !complete) {
        return Unexpected(std::move(complete).error());
    }
    RuleFileTrial trial{.mEra = file->mEra, .mLeftOut = Detail::LeftOutOfTrial(*file)};
    for (const Detail::DistrictKind& kind : file->mDistrictKinds) {
        trial.mDistrictKinds.push_back(kind.mName);
    }
    Trial maker(TextsWith(text), executor, logSink, progress, stop);
    for (Detail::TrialSettings& settings : Detail::TrialSettingsOf(*file)) {
        if (Detail::IsStopped(stop)) {
            return Unexpected(Detail::StoppedError());
        }
        Result<TrialSettlement> one = maker.Run(std::move(settings));
        if (!one) {
            return Unexpected(std::move(one).error());
        }
        tried(*one);
        trial.mSettlements.push_back(std::move(one).value());
    }
    return trial;
}

} // namespace CityGrammar
