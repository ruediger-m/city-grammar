#include "Basics/Assert.hpp"
#include "Rules/Notation.hpp"
#include "Rules/RuleFile.hpp"
#include "Rules/Sliders.hpp"

#include <CityGrammar/Result.hpp>
#include <CityGrammar/RuleFiles.hpp>
#include <CityGrammar/Sliders.hpp>

#include <algorithm>
#include <cstddef>
#include <format>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

// The public face of Rules/Sliders.hpp: what a Rule File has, in types of their own that name no
// private type, and setting a Slider back to the value it ships with.

namespace CityGrammar {

namespace {

// The Rule File that ships for `era`, read, or std::nullopt when none ships for it. A Rule File
// that ships is read in the tests, so a mistake in one is a bug of ours: it asserts, and without
// assertions counts as if none shipped.
std::optional<Detail::RuleFile> ShippedFor(std::string_view era) {
    const auto shipped = std::ranges::find(BuiltInRuleFiles(), era, &BuiltInRuleFile::mEra);
    if (shipped == BuiltInRuleFiles().end()) {
        return std::nullopt;
    }
    Result<Detail::RuleFile> read = Detail::ReadRuleFile(shipped->mText);
    CITY_GRAMMAR_ASSERT(read.has_value(), "a Rule File that ships has no mistake");
    if (!read.has_value()) {
        return std::nullopt;
    }
    return std::move(read).value();
}

// The value of the Slider `name` in `shipped`, or std::nullopt when it has none.
std::optional<double> ShippedValue(const std::optional<Detail::RuleFile>& shipped,
                                   std::string_view name) {
    if (!shipped.has_value()) {
        return std::nullopt;
    }
    const auto slider =
        std::ranges::find(shipped->mSliders, name, &Detail::SliderDefinition::mName);
    if (slider == shipped->mSliders.end()) {
        return std::nullopt;
    }
    return slider->mValue;
}

SliderUnit PublicUnit(Detail::SliderUnit unit) noexcept {
    switch (unit) {
    case Detail::SliderUnit::Metres:
        return SliderUnit::Metres;
    case Detail::SliderUnit::Percent:
        break;
    }
    return SliderUnit::Percent;
}

} // namespace

Result<RuleFileContents> DescribeRuleFile(std::string_view text) noexcept {
    Result<Detail::RuleFile> read = Detail::ReadRuleFile(text);
    if (!read.has_value()) {
        return Unexpected(std::move(read).error());
    }
    const Detail::RuleFile& file = *read;
    const std::optional<Detail::RuleFile> shipped = ShippedFor(file.mEra);
    RuleFileContents contents{.mEra = file.mEra, .mAsksAboutRegion = Detail::AsksAboutRegion(file)};
    for (const Detail::DistrictKind& kind : file.mDistrictKinds) {
        contents.mDistrictKinds.push_back(kind.mName);
    }
    for (std::size_t i = 0; i < file.mSliders.size(); ++i) {
        const Detail::SliderDefinition& slider = file.mSliders[i];
        RuleFileSlider shown{.mName = slider.mName,
                             .mLabel = slider.mLabel,
                             .mValue = slider.mValue,
                             .mMin = slider.mMin,
                             .mMax = slider.mMax,
                             .mStep = slider.mStep,
                             .mUnit = PublicUnit(slider.mUnit),
                             .mShippedValue = ShippedValue(shipped, slider.mName)};
        for (const std::size_t kind : Detail::DistrictKindsUsing(file, i)) {
            shown.mDistrictKinds.push_back(file.mDistrictKinds[kind].mName);
        }
        contents.mSliders.push_back(std::move(shown));
    }
    return contents;
}

Result<std::string> MoveSlider(std::string_view text, std::string_view name,
                               double value) noexcept {
    return Detail::MoveSlider(text, name, value);
}

Result<std::string> SetSliderBack(std::string_view text, std::string_view name) noexcept {
    Result<Detail::RuleFile> read = Detail::ReadRuleFile(text);
    if (!read.has_value()) {
        return Unexpected(std::move(read).error());
    }
    const Detail::RuleFile& file = *read;
    if (std::ranges::find(file.mSliders, name, &Detail::SliderDefinition::mName) ==
        file.mSliders.end()) {
        // A Slider that isn't there gets MoveSlider's message, with the most similar name, whatever
        // the value.
        return Detail::MoveSlider(text, name, 0.0);
    }
    const std::optional<Detail::RuleFile> shipped = ShippedFor(file.mEra);
    if (!shipped.has_value()) {
        return Unexpected(Error{
            .mCode = ErrorCode::OutOfRange,
            .mMessage = std::format("the Slider `{}` can't be set back: no Rule File ships for "
                                    "the Era `{}`",
                                    name, file.mEra)});
    }
    const std::optional<double> value = ShippedValue(shipped, name);
    if (!value.has_value()) {
        return Unexpected(Error{
            .mCode = ErrorCode::OutOfRange,
            .mMessage = std::format("the Slider `{}` can't be set back: the Rule File that ships "
                                    "for the Era `{}` has no Slider of that name",
                                    name, file.mEra)});
    }
    return Detail::MoveSlider(text, name, *value);
}

} // namespace CityGrammar
