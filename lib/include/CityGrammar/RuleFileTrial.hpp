#pragma once

#include <CityGrammar/Progress.hpp>
#include <CityGrammar/Result.hpp>
#include <CityGrammar/Settlement.hpp>
#include <CityGrammar/SettlementSettings.hpp>

#include <atomic>
#include <concepts>
#include <cstddef>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <type_traits>
#include <vector>

// Trying a Rule File out: making six Settlements with it and running the checks over them, for
// what CheckRuleFile can't find, because it only goes wrong with certain facts.

namespace CityGrammar {

class Executor;
class LogSink;

/// How many Settlements TryRuleFile makes.
inline constexpr std::size_t kTrialSettlements = 6;

/// One of the Settlements that TryRuleFile made with a Rule File, and what the checks found in it.
struct TrialSettlement {
    /// The settings it was made with. MakeSettlement, with the Rule File in place of the built-in
    /// one of its Era, or beside them, makes the same Settlement of them.
    SettlementSettings mSettings = {};
    /// The District Kind of the Rule File whose turn it was, which its last Phase builds.
    std::string mDistrictKind = {};
    /// Why it couldn't be made, as MakeSettlement gives it; none when it was made.
    std::optional<Error> mError = std::nullopt;
    /// What the checks found wrong in it, one sentence each; empty when they found nothing.
    std::vector<std::string> mMistakes = {};
    /// What is no mistake but worth a look, one sentence each: a Phase of the District Kind whose
    /// Main Buildings stray further from those asked for than they may.
    std::vector<std::string> mHints = {};
    /// Its Phases, oldest first, each with the Main Buildings asked for and made; empty when it
    /// couldn't be made.
    std::vector<SettlementPhase> mPhases = {};

    /// Whether it was made and the checks found no mistake. Hints don't count.
    [[nodiscard]] bool Passed() const noexcept { return !mError.has_value() && mMistakes.empty(); }
};

/// What TryRuleFile found for a Rule File.
struct RuleFileTrial {
    /// The Era it builds, as its line `era = "..."` says.
    std::string mEra = {};
    /// The names of its District Kinds, in the order in which they first stand in the file.
    std::vector<std::string> mDistrictKinds = {};
    /// The District Kinds that got no Settlement, because the file has more than
    /// kTrialSettlements: all after the first kTrialSettlements, in file order.
    std::vector<std::string> mLeftOut = {};
    /// The Settlements, in the order they were made: kTrialSettlements of them.
    std::vector<TrialSettlement> mSettlements = {};
};

/// A reference to what hears of each Settlement that TryRuleFile has made and checked: anything
/// callable as `void(const TrialSettlement& settlement)`. Like ProgressRef, it doesn't own what it
/// refers to, so it must not outlive the callable it was made from. One made with no callable
/// hears nothing.
class TrialRef final {
public:
    /// Refers to nothing: calling it does nothing.
    TrialRef() noexcept = default;
    /// Refers to `function`, which is called on the thread that called TryRuleFile. It must not
    /// throw. The conversion is implicit, so a lambda passes straight to TryRuleFile.
    template <class Function>
        requires(!std::same_as<std::remove_cvref_t<Function>, TrialRef> &&
                 std::invocable<const Function&, const TrialSettlement&>)
    TrialRef(const Function& function) noexcept
        : mFunction(std::addressof(function)), mCall(&CallFunction<Function>) {}

    /// Tells the callable of one more Settlement.
    void operator()(const TrialSettlement& settlement) const noexcept {
        if (mCall != nullptr) {
            mCall(mFunction, settlement);
        }
    }

private:
    template <class Function>
    static void CallFunction(const void* function, const TrialSettlement& settlement) noexcept {
        (*static_cast<const Function*>(function))(settlement);
    }

    const void* mFunction = nullptr;
    void (*mCall)(const void* function, const TrialSettlement& settlement) noexcept = nullptr;
};

/// Tries out the Rule File whose text, in UTF-8, is `text`: checks it as CheckRuleFile does, then
/// makes kTrialSettlements Settlements with it and runs the checks over each. The same text always
/// gives the same result, with any executor.
///
/// The Rule File takes the place of the built-in one of its Era, or stands beside them when no
/// built-in Rule File has its Era. The District Kinds take their turns in the order of the file,
/// round and round, until there are kTrialSettlements; with more, the first kTrialSettlements get
/// one each and the rest are RuleFileTrial::mLeftOut. Each Settlement names its District Kind, so
/// none is picked by chance, and has the seeds 1, 2, and so on, in order:
/// - A District Kind that only the first Phase can build, with `grown_lanes` or `parallel_streets`
///   streets, starts the Settlement. One that can also start a Settlement, round a square at the
///   Centre, starts it the first time it has its turn, and every second time after. Any other time,
///   it grows as a second Phase after a `grown_town` of 130 Main Buildings at the Rank small town,
///   with the Rule File of the Pre-industrial Era.
/// - Its Phase asks for 100 Main Buildings the first time the District Kind has its turn, then 300,
///   30, 600, 50 and 1,000, or the nearest number that the District Kind allows in a first Phase.
///
/// The checks of each Settlement, whose findings are sentences:
/// - The Layout holds together: no buildings, Lots or Blocks overlap, every Lot reaches a street,
///   the streets connect, and so on. For a second Phase, the first Phase is also made alone, and
///   the second has to keep all it made (ADR 0005).
/// - Every Amenity that is due is there, or the log says why not.
/// - A hint, no mistake: the Main Buildings of the District Kind's Phase stray from those asked
///   for by more than 30 % under 100, 25 % from 100 to 499 and 10 % from 500 on.
///
/// `executor`, `logSink`, `progress` and `stop` go to each MakeSettlement, as it takes them.
/// `logSink` hears all that they log. `tried` hears each Settlement, on the calling thread, once
/// it is made and checked, or couldn't be made.
///
/// Returns ErrorCode::RuleFileInvalid, as CheckRuleFile does, for a Rule File it refuses, and then
/// makes no Settlement. Returns ErrorCode::Stopped when it was stopped. A Settlement that can't be
/// made is no error of the function: its TrialSettlement::mError says why. Precondition: it isn't
/// called from inside a task of `executor`.
[[nodiscard]] Result<RuleFileTrial> TryRuleFile(std::string_view text, Executor* executor,
                                                LogSink* logSink, ProgressRef progress = {},
                                                const std::atomic<bool>* stop = nullptr,
                                                TrialRef tried = {}) noexcept;

} // namespace CityGrammar
