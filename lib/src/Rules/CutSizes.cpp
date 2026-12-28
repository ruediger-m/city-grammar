#include "Rules/CutSizes.hpp"

#include "Basics/Assert.hpp"
#include "Rules/Notation.hpp"

#include <algorithm>
#include <cstddef>
#include <optional>
#include <span>
#include <vector>

namespace CityGrammar::Detail {

namespace {

// Whether `sizeM` fits into `roomM`, both in metres, when up to `toleranceM` missing doesn't count.
bool Fits(double sizeM, double roomM, double toleranceM) noexcept {
    return sizeM - roomM <= toleranceM;
}

} // namespace

CutSizes CutSizesOf(std::span<const CutPart> parts, double lengthM, double widthM,
                    double toleranceM, std::size_t mostParts, SizeRef size) noexcept {
    // A size, or none when it gives no value or is below 0 by more than the tolerance.
    const auto sizeOf = [&](const SizeRequest& request) -> std::optional<double> {
        const std::optional<double> value = size(request);
        if (!value.has_value() || !Fits(0.0, *value, toleranceM)) {
            return std::nullopt;
        }
        return std::max(*value, 0.0);
    };
    CutSizes result;

    // The sizes, with the first copy of each `repeat` counted as fixed.
    std::vector<SizedPart> sized;
    double fixedM = 0.0;
    std::size_t rests = 0;
    std::size_t atLeasts = 0;
    for (std::size_t part = 0; part < parts.size(); ++part) {
        const CutPart& cutPart = parts[part];
        SizedPart one{.mPart = part};
        if (cutPart.mKind == SizeKind::Rest) {
            ++rests;
            sized.push_back(one);
            continue;
        }
        CITY_GRAMMAR_ASSERT(!cutPart.mSizes.empty(), "a size has a calculation");
        if (cutPart.mSizes.empty()) {
            return result;
        }
        const bool repeat = cutPart.mKind == SizeKind::Repeat;
        const std::optional<double> length =
            sizeOf(SizeRequest{.mCalculation = &cutPart.mSizes.front(),
                               .mPart = part,
                               .mCopy = repeat ? std::optional<std::size_t>(0) : std::nullopt});
        if (!length.has_value()) {
            return result;
        }
        one.mSizeM = *length;
        if (repeat) {
            one.mCopy = 0;
        }
        if (cutPart.mKind == SizeKind::Rectangle) {
            CITY_GRAMMAR_ASSERT(cutPart.mSizes.size() == 2, "a rectangle has two sizes");
            const std::optional<double> cross =
                sizeOf(SizeRequest{.mCalculation = &cutPart.mSizes.back(), .mPart = part});
            if (!cross.has_value() || !Fits(*cross, widthM, toleranceM)) {
                return result;
            }
            one.mCrossM = cross;
        }
        atLeasts += cutPart.mKind == SizeKind::AtLeast ? 1 : 0;
        fixedM += *length;
        sized.push_back(one);
    }
    if (!Fits(fixedM, lengthM, toleranceM)) {
        return result;
    }

    // As many more copies of each `repeat` as fit, each with a size of its own.
    double freeM = lengthM - fixedM;
    std::vector<SizedPart>& laid = result.mParts;
    for (const SizedPart& one : sized) {
        laid.push_back(one);
        if (!one.mCopy.has_value() || one.mSizeM <= 0.0) {
            // A part of size 0 makes nothing, and repeating it would never end.
            continue;
        }
        for (std::size_t copy = 1;; ++copy) {
            if (laid.size() > mostParts) {
                result.mOutcome = CutOutcome::TooManyParts;
                result.mParts.clear();
                return result;
            }
            const std::optional<double> length =
                sizeOf(SizeRequest{.mCalculation = &parts[one.mPart].mSizes.front(),
                                   .mPart = one.mPart,
                                   .mCopy = copy});
            // One more part fits when less than kCutRepeatSlackM is missing.
            if (!length.has_value() || *length <= 0.0 || *length - freeM >= kCutRepeatSlackM) {
                break;
            }
            laid.push_back(SizedPart{.mPart = one.mPart, .mCopy = copy, .mSizeM = *length});
            freeM -= *length;
        }
    }

    // What is left goes to `rest`, else stretches the repeated parts, else goes to the `at least`
    // parts, else is left over at the end.
    double repeatedM = 0.0;
    for (const SizedPart& one : laid) {
        repeatedM += one.mCopy.has_value() ? one.mSizeM : 0.0;
    }
    double restM = 0.0;
    double stretch = 1.0;
    double atLeastExtraM = 0.0;
    double leftOverM = 0.0;
    if (rests > 0) {
        restM = std::max(freeM, 0.0) / static_cast<double>(rests);
    }
    if (repeatedM > 0.0 && (rests == 0 || freeM < 0.0)) {
        stretch = (repeatedM + freeM) / repeatedM;
    } else if (rests == 0 && atLeasts > 0) {
        atLeastExtraM = freeM / static_cast<double>(atLeasts);
    } else if (rests == 0) {
        leftOverM = freeM;
    }
    for (SizedPart& one : laid) {
        switch (parts[one.mPart].mKind) {
        case SizeKind::Rest:
            one.mSizeM = restM;
            break;
        case SizeKind::AtLeast:
            one.mSizeM += atLeastExtraM;
            break;
        case SizeKind::Repeat:
            one.mSizeM *= stretch;
            break;
        case SizeKind::Length:
        case SizeKind::Rectangle:
            break;
        }
    }
    result.mOutcome = CutOutcome::Fits;
    result.mLeftOverM = leftOverM;
    return result;
}

} // namespace CityGrammar::Detail
