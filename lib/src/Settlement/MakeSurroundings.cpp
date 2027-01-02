#include "Basics/Logging.hpp"
#include "Basics/NotEnoughMemory.hpp"
#include "Basics/Stop.hpp"
#include "Layout/Surroundings.hpp"
#include "Settlement/GrowSurroundings.hpp"
#include "Settlement/SettlementAccess.hpp"
#include "Settlement/SurroundingsAccess.hpp"

#include <CityGrammar/Log.hpp>
#include <CityGrammar/Progress.hpp>
#include <CityGrammar/Result.hpp>
#include <CityGrammar/Settlement.hpp>
#include <CityGrammar/Surroundings.hpp>

#include <atomic>
#include <memory>
#include <optional>
#include <utility>

namespace CityGrammar {

class Surroundings::Data {
public:
    explicit Data(Detail::Surroundings grown) : mGrown(std::move(grown)) {}

    // A copy of its own, with no pointer into the Layout they were grown from, so the host may keep
    // them after the Settlement is gone.
    Detail::Surroundings mGrown;
};

Surroundings::Surroundings(std::unique_ptr<Data> data) noexcept : mData(std::move(data)) {}

Surroundings::~Surroundings() = default;

Surroundings::Surroundings(Surroundings&& other) noexcept = default;

Surroundings& Surroundings::operator=(Surroundings&& other) noexcept = default;

bool Surroundings::Any() const noexcept {
    return mData != nullptr;
}

namespace {

using Detail::IsStopped;
using Detail::StoppedError;

Result<Surroundings> Make(const Settlement& settlement, Executor* executor, LogSink* logSink,
                          ProgressRef progress, const std::atomic<bool>* stop) {
    if (IsStopped(stop)) {
        return Unexpected(StoppedError());
    }
    progress({.mStep = Step::Surroundings, .mShare = 0.0});
    if (IsStopped(stop)) {
        return Unexpected(StoppedError());
    }
    const Detail::SettlementOrigin& origin = Detail::SettlementAccess::OriginOf(settlement);
    std::optional<Detail::Surroundings> grown;
    if (origin.mSettings.mBorough) {
        Result<Detail::Surroundings> made =
            Detail::GrowSurroundings(Detail::SettlementAccess::LayoutOf(settlement),
                                     origin.mSettings, executor, logSink, stop);
        if (!made.has_value()) {
            return Unexpected(std::move(made).error());
        }
        grown = std::move(made).value();
    }
    Surroundings surroundings = Detail::SurroundingsAccess::Make(std::move(grown));
    if (IsStopped(stop)) {
        return Unexpected(StoppedError());
    }
    progress({.mStep = Step::Surroundings, .mShare = 1.0});
    // The host may stop the work while it hears that the step has ended.
    if (IsStopped(stop)) {
        return Unexpected(StoppedError());
    }
    return surroundings;
}

} // namespace

Result<Surroundings> MakeSurroundings(const Settlement& settlement, Executor* executor,
                                      LogSink* logSink, ProgressRef progress,
                                      const std::atomic<bool>* stop) noexcept {
    try {
        return Make(settlement, executor, logSink, progress, stop);
    } catch (...) {
        return Unexpected(Detail::NotEnoughMemory("make the Surroundings"));
    }
}

namespace Detail {

CityGrammar::Surroundings SurroundingsAccess::Make(std::optional<Surroundings> grown) {
    if (!grown.has_value()) {
        return CityGrammar::Surroundings(nullptr);
    }
    return CityGrammar::Surroundings(
        std::make_unique<CityGrammar::Surroundings::Data>(std::move(*grown)));
}

const Surroundings* SurroundingsAccess::Of(const CityGrammar::Surroundings* surroundings) noexcept {
    if (surroundings == nullptr || surroundings->mData == nullptr) {
        return nullptr;
    }
    return &surroundings->mData->mGrown;
}

} // namespace Detail

} // namespace CityGrammar
