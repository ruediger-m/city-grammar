#pragma once

#include "Facades/Facade.hpp"

#include <CityGrammar/Export.hpp>
#include <CityGrammar/Result.hpp>

#include <format>
#include <optional>

// The level of detail of the library's meshes for the public GlbDetail, which MakeGlb and
// MakeBuildings both take.

namespace CityGrammar::Detail {

/// The level of detail for `detail`, or none when it isn't one of its values.
[[nodiscard]] inline std::optional<LevelOfDetail> LevelOf(GlbDetail detail) noexcept {
    switch (detail) {
    case GlbDetail::Simpler:
        return LevelOfDetail::Simpler;
    case GlbDetail::WallsAndRoofs:
        return LevelOfDetail::WallsAndRoofs;
    case GlbDetail::Full:
        return LevelOfDetail::Full;
    }
    return std::nullopt;
}

/// The error for a `detail` that LevelOf finds none for: ErrorCode::OutOfRange, at the key path
/// `detail`.
[[nodiscard]] inline Error DetailOutOfRange(GlbDetail detail) {
    return Error{.mCode = ErrorCode::OutOfRange,
                 .mMessage =
                     std::format("The detail {} is none of simpler, walls_and_roofs and full",
                                 static_cast<int>(detail)),
                 .mKeyPath = "detail"};
}

} // namespace CityGrammar::Detail
