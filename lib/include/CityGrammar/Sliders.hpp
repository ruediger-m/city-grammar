#pragma once

#include <CityGrammar/Result.hpp>

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

// What a Rule File has, its Era, its District Kinds and its Sliders, and how its text changes when
// a person moves a Slider or sets it back (#97). Nothing is kept between two calls, so every
// function may be called from several threads at once.

namespace CityGrammar {

/// The unit of a Slider.
enum class SliderUnit : std::uint8_t {
    /// Metres, `unit = "m"` in a Rule File.
    Metres,
    /// Percent, from 0 to 100, `unit = "%"` in a Rule File.
    Percent,
};

/// A Slider of a Rule File, as a host shows it.
struct RuleFileSlider {
    /// Its name, such as "town_lot", which MoveSlider and SetSliderBack take.
    std::string mName = {};
    /// What it is called where it can be dragged, such as "Lot width".
    std::string mLabel = {};
    /// Its value, in its unit.
    double mValue = 0.0;
    /// The smallest value it can take, in its unit.
    double mMin = 0.0;
    /// The largest value it can take, in its unit.
    double mMax = 0.0;
    /// How far one step of dragging moves it, in its unit.
    double mStep = 0.0;
    /// Its unit.
    SliderUnit mUnit = SliderUnit::Metres;
    /// The names of the District Kinds whose rules use it, in the order of the file. Moving it
    /// changes the Districts of these District Kinds, and no others.
    std::vector<std::string> mDistrictKinds = {};
    /// The value of the Slider of the same name in the Rule File that ships for the same Era, in
    /// its unit, which SetSliderBack moves it to, so that it snaps to this Slider's limits as
    /// MoveSlider snaps a value; std::nullopt when it can't be set back, because no Rule File ships
    /// for the Era or the one that ships has no such Slider.
    std::optional<double> mShippedValue = std::nullopt;

    friend bool operator==(const RuleFileSlider&, const RuleFileSlider&) = default;
};

/// What a Rule File has, as a host shows it.
struct RuleFileContents {
    /// The Era it builds, such as "Pre-industrial".
    std::string mEra = {};
    /// The names of its District Kinds, in the order of the file.
    std::vector<std::string> mDistrictKinds = {};
    /// Its Sliders, in the order of the file.
    std::vector<RuleFileSlider> mSliders = {};
    /// Whether any rule that counts in one of its District Kinds asks about the fact `region`, so
    /// that a host shows the choice of the Region only where it changes something.
    bool mAsksAboutRegion = false;

    friend bool operator==(const RuleFileContents&, const RuleFileContents&) = default;
};

/// What the Rule File whose text is `text` has. Returns the error of reading it for a text with a
/// mistake: ErrorCode::RuleFileInvalid with its line, column and key path.
[[nodiscard]] Result<RuleFileContents> DescribeRuleFile(std::string_view text) noexcept;

/// The text of the Rule File `text` with the Slider `name` moved to `value`, in the Slider's unit.
///
/// Only the number of the Slider's `value` changes: comments, spaces, line ends, a byte order mark
/// and the order of the keys stay as they are. The value snaps to the nearest of `min`, every
/// `step` above it, and `max`, the higher of two that are as near, and is written as a person
/// writes it, such as `8.7`. When the file has this value already, however it writes it, the text
/// comes back as it is.
///
/// Returns ErrorCode::RuleFileInvalid, with line, column and key path, for a text with a mistake,
/// and ErrorCode::OutOfRange when no Slider is called `name`, with the most similar name if there
/// is one, or when `value` isn't finite.
[[nodiscard]] Result<std::string> MoveSlider(std::string_view text, std::string_view name,
                                             double value) noexcept;

/// The text of the Rule File `text` with the Slider `name` set back to its value in the Rule File
/// that ships for the same Era, moved as MoveSlider moves it, so that the value snaps to the limits
/// in `text`. RuleFileSlider::mShippedValue says beforehand whether a Slider can be set back.
///
/// Returns the errors of MoveSlider, and ErrorCode::OutOfRange with a message of its own when no
/// Rule File ships for the Era of `text`, or when the one that ships has no Slider called `name`,
/// such as one that a person added.
[[nodiscard]] Result<std::string> SetSliderBack(std::string_view text,
                                                std::string_view name) noexcept;

} // namespace CityGrammar
