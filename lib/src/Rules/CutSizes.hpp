#pragma once

#include "Rules/Notation.hpp"

#include <concepts>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <type_traits>
#include <vector>

// The arithmetic of the sizes of a cut, `back`, `across` or `up`, without geometry: how long each
// part is along the cut. Placement and the facades of the 3D buildings lay the parts out
// themselves, each on its own kind of piece.

namespace CityGrammar::Detail {

/// How much a repeated part may be too long and still count as fitting, in metres. The same as
/// kRepeatSlackM of Placement, which keeps its own copy for now.
inline constexpr double kCutRepeatSlackM = 0.02;

/// One size of a part of a cut that CutSizesOf asks for.
struct SizeRequest {
    /// The calculation of the size: the first of the part's, or for `a x b` the second.
    const Calculation* mCalculation = nullptr;
    /// The part, counted from 0 in the order of the cut.
    std::size_t mPart = 0;
    /// For the length of a repeated part, the copy it is for, counted from 0.
    std::optional<std::size_t> mCopy = std::nullopt;
};

/// A reference to what works out one size of a cut: anything callable as
/// `std::optional<double>(const SizeRequest&)`, which gives the number of the calculation, or none
/// when it gives no value. Like TaskRef, it doesn't own what it refers to, and must not outlive it.
class SizeRef final {
public:
    /// Refers to `function`, which must not throw.
    template <class Function>
        requires(!std::same_as<std::remove_cvref_t<Function>, SizeRef> &&
                 std::invocable<const Function&, const SizeRequest&>)
    SizeRef(const Function& function) noexcept
        : mFunction(std::addressof(function)), mCall(&CallFunction<Function>) {}

    /// The number of the size asked for, or none.
    std::optional<double> operator()(const SizeRequest& request) const noexcept {
        return mCall(mFunction, request);
    }

private:
    template <class Function>
    static std::optional<double> CallFunction(const void* function,
                                              const SizeRequest& request) noexcept {
        return (*static_cast<const Function*>(function))(request);
    }

    const void* mFunction;
    std::optional<double> (*mCall)(const void* function, const SizeRequest& request) noexcept;
};

/// One part that a cut lays out, in the order from its start.
struct SizedPart {
    /// The part of the cut, counted from 0.
    std::size_t mPart = 0;
    /// For a repeated part, which copy, counted from 0.
    std::optional<std::size_t> mCopy = std::nullopt;
    /// Its length along the cut, in metres. It is at least 0 but where the fixed sizes are too
    /// long by rounding: then an `at least` or repeated part may be below 0 by up to the
    /// tolerance, as in Placement. A part of 0 or less makes nothing.
    double mSizeM = 0.0;
    /// For `a x b`, b, the size across the cut, in metres, at least 0.
    std::optional<double> mCrossM = std::nullopt;
};

/// Whether a cut fits.
enum class CutOutcome : std::uint8_t {
    /// It fits, and has its sizes.
    Fits,
    /// It doesn't fit, or one of its sizes gives no value.
    DoesNotFit,
    /// It makes more parts than it may.
    TooManyParts,
};

/// The sizes of the parts of a cut.
struct CutSizes {
    /// Whether it fits. Only then are mParts and mLeftOverM set.
    CutOutcome mOutcome = CutOutcome::DoesNotFit;
    /// The parts in their order from the cut's start, each repeated part once for each copy.
    std::vector<SizedPart> mParts = {};
    /// What is left at the end, in metres: in Placement green, on a wall plain. It may be below 0
    /// by up to the tolerance, where the fixed sizes are too long by rounding.
    double mLeftOverM = 0.0;
};

/// The sizes of the parts `parts` of a cut through a piece `lengthM` long along the cut and
/// `widthM` across it, both in metres. `size` works out each size. A size that gives no value, or
/// that is below 0 by more than `toleranceM`, makes the cut not fit, and one a little below 0
/// counts as 0.
///
/// Fixed sizes come first, the first copy of each `repeat` among them. The cut doesn't fit when
/// they are longer than the piece by more than `toleranceM`, or a `b` of `a x b` is wider than the
/// piece by more. Then each `repeat` gets as many more copies, each with a size of its own, as fit
/// in what is left, one more when less than kCutRepeatSlackM is missing, and none when its size is
/// 0. What is left then goes to the `rest` parts, shared equally, else stretches the repeated
/// parts, else goes to the `at least` parts, shared equally, else is left over at the end. With
/// `rest` and too long by rounding, the repeated parts shrink by that.
///
/// The sizes are asked in the order of the parts, the first copy of a `repeat` and the `b` of
/// `a x b` with their part, then the more copies of each `repeat` in turn. Returns
/// CutOutcome::TooManyParts when the parts would be more than `mostParts`.
[[nodiscard]] CutSizes CutSizesOf(std::span<const CutPart> parts, double lengthM, double widthM,
                                  double toleranceM, std::size_t mostParts, SizeRef size) noexcept;

} // namespace CityGrammar::Detail
