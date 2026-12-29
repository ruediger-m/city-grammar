#include "Rules/Sliders.hpp"

#include "Basics/Assert.hpp"
#include "Rules/Facts.hpp"
#include "Rules/Notation.hpp"
#include "Rules/RuleFile.hpp"
#include "Rules/Suggestion.hpp"

#include <CityGrammar/Result.hpp>

#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <format>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <system_error>
#include <type_traits>
#include <utility>
#include <variant>
#include <vector>

namespace CityGrammar::Detail {

namespace {

// ---- Writing a number ---------------------------------------------------------------------------

// Enough for every double in fixed notation: 309 digits before the point and 767 after it at most.
constexpr std::size_t kNumberBuffer = 1100;

// `number` in fixed notation, with `decimals` decimals, or with as many as it needs to be read
// back exactly when `decimals` is empty. std::to_chars is the same on every system and ignores the
// language settings.
std::string FixedText(double number, std::optional<int> decimals) {
    std::array<char, kNumberBuffer> buffer{};
    const std::to_chars_result written =
        decimals.has_value() ? std::to_chars(buffer.data(), buffer.data() + buffer.size(), number,
                                             std::chars_format::fixed, *decimals)
                             : std::to_chars(buffer.data(), buffer.data() + buffer.size(), number,
                                             std::chars_format::fixed);
    CITY_GRAMMAR_ASSERT(written.ec == std::errc{}, "the buffer holds every double");
    return {buffer.data(), written.ptr};
}

// How many decimals `number` needs to be written exactly, as the shortest text that reads back as
// it: 1 for 0.1, 0 for 14.
int DecimalsOf(double number) {
    const std::string text = FixedText(number, std::nullopt);
    const std::size_t point = text.find('.');
    return point == std::string::npos ? 0 : static_cast<int>(text.size() - point - 1);
}

// `number` as a person writes it, with at most `decimals` decimals: no zeros at the end, and no
// point for a whole number.
std::string PlainText(double number, int decimals) {
    std::string text = FixedText(number, decimals);
    if (text.find('.') != std::string::npos) {
        text.erase(text.find_last_not_of('0') + 1);
        if (text.back() == '.') {
            text.pop_back();
        }
    }
    return text;
}

// The number that `text`, which FixedText wrote, stands for.
double NumberOf(std::string_view text) {
    double number = 0.0;
    const std::from_chars_result read =
        std::from_chars(text.data(), text.data() + text.size(), number, std::chars_format::fixed);
    CITY_GRAMMAR_ASSERT(read.ec == std::errc{} && read.ptr == text.data() + text.size(),
                        "FixedText writes numbers that from_chars reads");
    return number;
}

// The value a Slider snaps to, written as the file will have it.
struct Snapped {
    std::string mText;
    double mValue = 0.0;
};

// The value of `slider` nearest to `wanted`: `min`, every `step` above it, or `max`, the higher of
// two that are as near, counted in decimals. Each step is rounded to the decimals of `min`, `max`
// and `step`, so that sums such as 6 + 27 × 0.1 come out as 8.7.
Snapped Snap(const SliderDefinition& slider, double wanted) {
    const int decimals =
        std::max({DecimalsOf(slider.mMin), DecimalsOf(slider.mMax), DecimalsOf(slider.mStep)});
    const auto written = [&](double number) {
        std::string text = PlainText(number, decimals);
        const double value = NumberOf(text);
        return Snapped{.mText = std::move(text), .mValue = value};
    };
    // The step `k` above `min`, rounded. k is a double, so that a tiny step can't overflow it.
    const auto stepValue = [&](double k) {
        return written(slider.mMin + (k * slider.mStep)).mValue;
    };
    // The last step that is not above `max`. The division may be off by one either way.
    double last = std::floor((slider.mMax - slider.mMin) / slider.mStep);
    while (last > 0.0 && stepValue(last) > slider.mMax) {
        last -= 1.0;
    }
    // A step too small to change a large `min` changes nothing, and mustn't loop forever.
    while (stepValue(last + 1.0) <= slider.mMax && stepValue(last + 1.0) > stepValue(last)) {
        last += 1.0;
    }
    const double value = std::clamp(wanted, slider.mMin, slider.mMax);
    double lower = 0.0;
    double upper = 0.0;
    if (value >= stepValue(last)) {
        lower = stepValue(last);
        upper = slider.mMax;
    } else {
        double k = std::floor((value - slider.mMin) / slider.mStep);
        while (k > 0.0 && stepValue(k) > value) {
            k -= 1.0;
        }
        while (k + 1.0 < last && stepValue(k + 1.0) <= value) {
            k += 1.0;
        }
        lower = stepValue(k);
        upper = stepValue(k + 1.0);
    }
    // Half-way between two allowed values is a decimal with one decimal more than they have. The
    // double nearest to it, not the distances to both, decides, so that 0.15 is half-way between
    // 0.1 and 0.2, although the double 0.15 is a little below 0.15.
    const double halfWay = NumberOf(FixedText((lower + upper) / 2.0, decimals + 1));
    return written(value >= halfWay ? upper : lower);
}

// ---- Finding the number in the text -------------------------------------------------------------

// The byte of `text` at `position`, whose column counts code points. toml++ counts neither a byte
// order mark nor anything before it.
std::size_t ByteAt(std::string_view text, FilePosition position) {
    std::size_t byte = 0;
    for (std::int32_t line = 1; line < position.mLine; ++line) {
        byte = text.find('\n', byte) + 1;
    }
    constexpr std::string_view kByteOrderMark = "\xEF\xBB\xBF";
    if (position.mLine == 1 && text.starts_with(kByteOrderMark)) {
        byte = kByteOrderMark.size();
    }
    for (std::int32_t column = 1; column < position.mColumn; ++column) {
        // Skip the bytes that continue a code point.
        ++byte;
        while (byte < text.size() && (static_cast<unsigned char>(text[byte]) & 0xC0U) == 0x80U) {
            ++byte;
        }
    }
    return byte;
}

// Whether `c` can be part of a TOML number, such as `+1_000`, `0x1F`, `5e-3` or `inf`.
bool InNumber(char c) {
    return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_' ||
           c == '+' || c == '-' || c == '.';
}

Error NoSlider(std::string_view name, const RuleFile& file) {
    std::vector<std::string_view> names;
    for (const SliderDefinition& slider : file.mSliders) {
        names.emplace_back(slider.mName);
    }
    return Error{.mCode = ErrorCode::OutOfRange,
                 .mMessage = WithSuggestion(std::format("no Slider called `{}`", name),
                                            SuggestName(name, names))};
}

// ---- What a District Kind names -----------------------------------------------------------------

// The rule of `placement` that a Lot starts from.
constexpr std::array<std::string_view, 1> kPlacementStarts = {"Lot"};
// The rules of `buildings` that a building starts from.
constexpr std::array<std::string_view, 5> kBuildingsStarts = {
    "StreetWall", "CourtyardWall", "Gable", "StreetRoof", "CourtyardRoof"};

// Walks through what counts for one District Kind, and notes which Sliders and facts it names.
class NamesOfDistrictKind {
public:
    NamesOfDistrictKind(const DistrictKind& kind, std::size_t sliderCount)
        : mKind(kind), mSliders(sliderCount, false), mFacts(Facts().size(), false),
          mChoices(kind.mChoices.size(), false) {
        WalkAlwaysCounted();
        WalkRules(kind.mPlacementRules, kPlacementStarts);
        WalkRules(kind.mBuildingsRules, kBuildingsStarts);
        // The choices last, once each: their shares name only Sliders and facts, never another
        // choice or a rule.
        while (!mPendingChoices.empty()) {
            const std::size_t choice = mPendingChoices.back();
            mPendingChoices.pop_back();
            Walk(mKind.mChoices[choice].mFrom);
        }
    }

    // Whether the Slider with this index in RuleFile::mSliders is named.
    [[nodiscard]] bool NamesSlider(std::size_t slider) const { return mSliders[slider]; }

    // Whether the fact with this index in Facts() is named.
    [[nodiscard]] bool NamesFact(std::size_t fact) const { return mFacts[fact]; }

private:
    void WalkAlwaysCounted() {
        for (const BelongsCase& belongs : mKind.mBelongs) {
            Walk(belongs.mWhen.mValue);
        }
        for (const std::optional<Technique>* technique : {&mKind.mStreets, &mKind.mLots}) {
            if (technique->has_value()) {
                for (const TechniqueValue& value : (*technique)->mValues) {
                    Walk(value.mValue);
                }
            }
        }
        Walk(mKind.mStoreys);
        Walk(mKind.mStoreysAtMost);
        Walk(mKind.mRoof);
        Walk(mKind.mRoofPitch);
        for (const Cases<Calculation>* size :
             {&mKind.mBaseHeightM, &mKind.mGroundFloorHeightM, &mKind.mStoreyHeightM,
              &mKind.mAtticHeightM, &mKind.mEavesOverhangM, &mKind.mPlinthHeightM,
              &mKind.mWindowWidthM, &mKind.mWindowHeightM, &mKind.mWindowSillM,
              &mKind.mSetBackFloorM}) {
            Walk(*size);
        }
        for (const Cases<WordOrShares<std::size_t>>* colour :
             {&mKind.mWallColour, &mKind.mGroundFloorColour, &mKind.mRoofColour,
              &mKind.mUpperRoofColour, &mKind.mFrameColour}) {
            Walk(*colour);
        }
        for (const AmenityDefinition& amenity : mKind.mAmenities) {
            if (amenity.mWhen.has_value()) {
                Walk(amenity.mWhen->mValue);
            }
            Walk(amenity.mWidthM);
            Walk(amenity.mLengthM);
            Walk(amenity.mAreaSquareM);
            Walk(amenity.mTowerHeightM);
            Walk(amenity.mTowerTop);
        }
    }

    // Walks the rules of one section that `starts` reach. Each rule is walked once, so rules that
    // name each other in a circle end.
    template <std::size_t Count>
    void WalkRules(const std::vector<RuleDefinition>& rules,
                   const std::array<std::string_view, Count>& starts) {
        mRulesReached.assign(rules.size(), false);
        for (const std::string_view start : starts) {
            const auto found = std::ranges::find(rules, start, &RuleDefinition::mName);
            if (found != rules.end()) {
                Reach(static_cast<std::size_t>(found - rules.begin()));
            }
        }
        while (!mPendingRules.empty()) {
            const std::size_t rule = mPendingRules.back();
            mPendingRules.pop_back();
            Walk(rules[rule].mCases);
        }
    }

    void Reach(std::size_t rule) {
        if (!mRulesReached[rule]) {
            mRulesReached[rule] = true;
            mPendingRules.push_back(rule);
        }
    }

    void Walk(const Name& name) {
        switch (name.mKind) {
        case NameKind::Slider:
            mSliders[name.mIndex] = true;
            break;
        case NameKind::Fact:
            mFacts[name.mIndex] = true;
            break;
        case NameKind::Choice:
            if (!mChoices[name.mIndex]) {
                mChoices[name.mIndex] = true;
                mPendingChoices.push_back(name.mIndex);
            }
            break;
        case NameKind::Rule:
            Reach(name.mIndex);
            break;
        case NameKind::Shape:
            break;
        }
    }

    // Calculations, conditions and rules nest, so they are walked with a list of what is still to
    // see, not by recursion, as Notation.hpp asks.
    void Walk(const Calculation& calculation) {
        std::vector<const Calculation*> pending = {&calculation};
        while (!pending.empty()) {
            const Calculation& next = *pending.back();
            pending.pop_back();
            if (next.mKind == CalculationKind::Name) {
                Walk(next.mName);
            }
            for (const Calculation& term : next.mTerms) {
                pending.push_back(&term);
            }
        }
    }

    void Walk(const Condition& condition) {
        std::vector<const Condition*> pending = {&condition};
        while (!pending.empty()) {
            const Condition& next = *pending.back();
            pending.pop_back();
            if (next.mKind == ConditionKind::Fact || next.mKind == ConditionKind::IsWord) {
                Walk(next.mName);
            }
            for (const Calculation& side : next.mSides) {
                Walk(side);
            }
            for (const Condition& part : next.mParts) {
                pending.push_back(&part);
            }
        }
    }

    void Walk(const Shares& shares) {
        for (const Share& share : shares.mParts) {
            if (share.mKind == ShareKind::Slider) {
                Walk(share.mSlider);
            }
        }
    }

    void Walk(const Rule& rule) {
        if (rule.mKind == RuleKind::Shape) {
            Walk(rule.mShape);
            return;
        }
        if (rule.mFrom.has_value() && rule.mFrom->mKind == SideKind::Choice) {
            Walk(rule.mFrom->mChoice);
        }
        for (const CutPart& part : rule.mParts) {
            for (const Calculation& size : part.mSizes) {
                Walk(size);
            }
            Walk(part.mShape);
        }
    }

    void Walk(const Value& value) {
        if (value.mKind == ValueKind::Calculation) {
            Walk(value.mCalculation);
        } else if (value.mKind == ValueKind::Name) {
            Walk(value.mName);
        }
    }

    // A storey count, a roof, a colour or a tower top: a word names nothing.
    template <class... Kinds>
    void Walk(const std::variant<Kinds...>& value) {
        if constexpr ((std::is_same_v<Kinds, Calculation> || ...)) {
            if (const Calculation* calculation = std::get_if<Calculation>(&value)) {
                Walk(*calculation);
            }
        }
        if (const Shares* shares = std::get_if<Shares>(&value)) {
            Walk(*shares);
        }
    }

    template <class T>
    void Walk(const Cases<T>& cases) {
        for (const Case<T>& next : cases) {
            if (next.mWhen.has_value()) {
                Walk(next.mWhen->mValue);
            }
            if (next.mChance.has_value()) {
                Walk(next.mChance->mValue);
            }
            Walk(next.mDo.mValue);
        }
    }

    const DistrictKind& mKind;
    std::vector<bool> mSliders;
    std::vector<bool> mFacts;
    std::vector<bool> mChoices;
    std::vector<std::size_t> mPendingChoices;
    // For the section that WalkRules walks.
    std::vector<bool> mRulesReached;
    std::vector<std::size_t> mPendingRules;
};

} // namespace

Result<std::string> MoveSlider(std::string_view text, std::string_view name,
                               double value) noexcept {
    Result<RuleFile> read = ReadRuleFile(text);
    if (!read.has_value()) {
        return Unexpected(std::move(read).error());
    }
    const RuleFile& file = *read;
    const auto slider = std::ranges::find(file.mSliders, name, &SliderDefinition::mName);
    if (slider == file.mSliders.end()) {
        return Unexpected(NoSlider(name, file));
    }
    if (!std::isfinite(value)) {
        return Unexpected(
            Error{.mCode = ErrorCode::OutOfRange,
                  .mMessage = std::format("the Slider `{}` can't be moved to a value that isn't a "
                                          "finite number",
                                          name)});
    }
    const Snapped snapped = Snap(*slider, value);
    if (snapped.mValue == slider->mValue) {
        return std::string(text);
    }
    const std::size_t start = ByteAt(text, slider->mValuePosition);
    std::size_t end = start;
    while (end < text.size() && InNumber(text[end])) {
        ++end;
    }
    CITY_GRAMMAR_ASSERT(end > start, "the position of `value` is that of its number");
    std::string moved;
    moved.reserve(text.size() + snapped.mText.size());
    moved.append(text.substr(0, start));
    moved.append(snapped.mText);
    moved.append(text.substr(end));
    return moved;
}

std::span<const std::string_view> StartRules(Section section) noexcept {
    switch (section) {
    case Section::Placement:
        return kPlacementStarts;
    case Section::Buildings:
        return kBuildingsStarts;
    case Section::Lots:
        break;
    }
    return {};
}

std::vector<std::size_t> DistrictKindsUsing(const RuleFile& file, std::size_t slider) noexcept {
    CITY_GRAMMAR_ASSERT(slider < file.mSliders.size(), "the Slider is one of the file");
    std::vector<std::size_t> users;
    for (std::size_t kind = 0; kind < file.mDistrictKinds.size(); ++kind) {
        if (NamesOfDistrictKind(file.mDistrictKinds[kind], file.mSliders.size())
                .NamesSlider(slider)) {
            users.push_back(kind);
        }
    }
    return users;
}

bool AsksAboutRegion(const RuleFile& file) noexcept {
    const Fact* region = FindFact("region");
    CITY_GRAMMAR_ASSERT(region != nullptr, "`region` is a fact");
    const auto index = static_cast<std::size_t>(region - Facts().data());
    return std::ranges::any_of(file.mDistrictKinds, [&](const DistrictKind& kind) {
        return NamesOfDistrictKind(kind, file.mSliders.size()).NamesFact(index);
    });
}

} // namespace CityGrammar::Detail
