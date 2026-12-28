#pragma once

#include <CityGrammar/Colour.hpp>
#include <CityGrammar/Plan.hpp>

#include <array>
#include <optional>

// The scale bar of a Plan: a line with a tick at each end and its length beside it, drawn as
// strokes in a strip of its own below the drawing, so it covers nothing and needs no font.

namespace CityGrammar::Detail {

/// The lengths a scale bar may have, in metres, from the shortest up.
inline constexpr std::array<double, 5> kScaleBarLengthsM{50.0, 100.0, 200.0, 500.0, 1000.0};

/// The colour of every stroke of the scale bar, in every style.
inline constexpr Rgb8 kScaleBarColour{.mRed = 0x1d, .mGreen = 0x1d, .mBlue = 0x1d};

/// How far the scale bar starts from the western edge of the Plan, in metres.
inline constexpr double kScaleBarInsetM = 10.0;

/// The length of the scale bar of a drawing `widthM` metres wide, margins included: the longest of
/// kScaleBarLengthsM that is at most a quarter of that width, or std::nullopt when even the
/// shortest is longer.
[[nodiscard]] std::optional<double> ScaleBarLengthM(double widthM) noexcept;

/// Adds a scale bar below the drawing of `plan`, when ScaleBarLengthM gives it one. Its strip is as
/// wide as the Plan's area and a twentieth of that high, and the area grows to the south by it, so
/// the drawing above stays as it was. The bar starts kScaleBarInsetM from the western edge, in the
/// middle of the strip's height, with the length beside it, such as `200 m`, its digits a sixtieth
/// of the width high. It is one stroke in kScaleBarColour, in the layer `scale-bar`, after every
/// other shape: its first line is the bar, from west to east, then the two ticks, then the lines of
/// the digits and the letter. Precondition: the Plan's area has a finite width of more than 0.
void AddScaleBar(Plan& plan);

} // namespace CityGrammar::Detail
