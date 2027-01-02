#pragma once

#include <concepts>
#include <cstdint>
#include <memory>
#include <string_view>
#include <type_traits>

// How a host hears how far the work of a request is: making a Settlement, or exporting one. The
// flag `stop` that ends such work beside it is a `const std::atomic<bool>*`.

namespace CityGrammar {

/// A step of making a Settlement, in the order they run (ADR 0004), then the steps of exporting
/// one. Later versions may add steps, so a host has to cope with one it doesn't know.
enum class Step : std::uint8_t {
    /// The Centre, the Main Streets and the District of each Phase.
    Growth,
    /// The smaller streets of each District. The first Phase gets them with its Growth.
    Streets,
    /// The Blocks between the streets.
    Blocks,
    /// The Blocks cut into Lots.
    Lots,
    /// The Footprints on the Lots.
    Placement,
    /// Exporting: the buildings in 3D.
    Buildings,
    /// Exporting: the ground, the walls on open land and the trees in 3D.
    Ground,
    /// Exporting: the objects put together and written as the bytes of a file.
    Encoding,
    /// Exporting: the Plan drawn, as shapes by MakePlan and MakeMap, or as pixels by
    /// RasterisePlan.
    Plan,
    /// The Surroundings of a Borough, by MakeSurroundings, a step after making the Settlement.
    Surroundings,
};

/// The step's name, such as "Growth", for progress bars and logs. A value that is not one of the
/// steps gives "Unknown".
[[nodiscard]] std::string_view ToString(Step step) noexcept;

/// How far the work of making or exporting a Settlement is. Later versions may add members, such as
/// the Phase that the step works on, without a change to the hosts that hear it.
struct Progress {
    /// The step that is running.
    Step mStep = Step::Growth;
    /// How much of the step is done, from 0 to 1.
    double mShare = 0.0;

    friend constexpr bool operator==(const Progress&, const Progress&) noexcept = default;
};

/// A reference to what hears the progress of making or exporting a Settlement: anything callable as
/// `void(const Progress& progress)`. Like TaskRef, it doesn't own what it refers to, so it must not
/// outlive the callable it was made from. One made with no callable hears nothing.
class ProgressRef final {
public:
    /// Refers to nothing: calling it does nothing.
    ProgressRef() noexcept = default;

    /// Refers to `function`, which is called on the thread that called the function that does the
    /// work, such as MakeSettlement. It must not throw. The conversion is implicit, so a lambda
    /// passes straight to MakeSettlement.
    template <class Function>
        requires(!std::same_as<std::remove_cvref_t<Function>, ProgressRef> &&
                 std::invocable<const Function&, const Progress&>)
    ProgressRef(const Function& function) noexcept
        : mFunction(std::addressof(function)), mCall(&CallFunction<Function>) {}

    /// Tells the callable how far the work is.
    void operator()(const Progress& progress) const noexcept {
        if (mCall != nullptr) {
            mCall(mFunction, progress);
        }
    }

private:
    template <class Function>
    static void CallFunction(const void* function, const Progress& progress) noexcept {
        (*static_cast<const Function*>(function))(progress);
    }

    const void* mFunction = nullptr;
    void (*mCall)(const void* function, const Progress& progress) noexcept = nullptr;
};

} // namespace CityGrammar
