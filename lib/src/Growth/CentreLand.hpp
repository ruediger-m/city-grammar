#pragma once

#include "Geometry/Grid.hpp"
#include "Geometry/Int128.hpp"
#include "Growth/CentreForms.hpp"
#include "Growth/Directions.hpp"
#include "Layout/Layout.hpp"

#include <cstddef>
#include <cstdint>
#include <functional>
#include <optional>
#include <span>
#include <vector>

// The land that Growth lays out at the Centre besides the streets: churchyards, and the ovals and
// largest pieces they are made of. Every random value comes from Hash(seed, StreamId::Growth,
// Phase, GrowthRoll, ...) (ADR 0001).

namespace CityGrammar::Detail {

/// The corners of a churchyard or a pond: every second direction of the table round the circle.
inline constexpr std::size_t kOvalCorners = 12;

/// How long a churchyard is for its width: beside the streets, on the green, where it lies along
/// the green, and in a town, as in the prototype.
inline constexpr double kChurchyardLongBeside = 1.25;
inline constexpr double kChurchyardLongOnGreen = 21.0 / 13.0;
inline constexpr double kChurchyardLongInTown = 1.7;

/// The steps, in metres, in which the place of a churchyard is looked for
/// outwards from the Centre, and how many are tried.
inline constexpr double kChurchyardStepM = 3.0;
inline constexpr std::size_t kChurchyardSteps = 40;

/// Twice the area of `area`, in square grid units.
[[nodiscard]] Int128 TwiceAreaSquareGu(const Rings& area);

/// The largest of `pieces`, the first of them when two are as large, tidied (TidyArea); empty when
/// there is none; std::nullopt when Clipper2 failed, as `pieces` then says.
[[nodiscard]] std::optional<Rings> Largest(std::optional<std::vector<Rings>> pieces);

/// The ring of an oval with kOvalCorners corners round `centre`, counter-clockwise, each corner
/// `halfLengthM(corner)` along `along` and `halfWidthM(corner)` across it, in metres, as far as its
/// direction round the circle says. Precondition: every corner lies within the grid limit.
[[nodiscard]] Ring Oval(const PointM& centre, const Direction& along,
                        const std::function<double(std::size_t)>& halfLengthM,
                        const std::function<double(std::size_t)>& halfWidthM);

/// Lays out a churchyard of Phase `phase` and fits it to its area.
class Churchyard {
public:
    /// A churchyard of `areaSquareM` square metres, `longForWide` times as long as it is wide.
    Churchyard(std::uint64_t seed, std::size_t phase, double areaSquareM, double longForWide);

    /// The ring of the churchyard round `centre`, along `along`, `scale` times its first size, an
    /// oval whose corners lie a little nearer or further by chance.
    [[nodiscard]] Ring RingAt(const PointM& centre, const Direction& along, double scale) const;

    /// Whether the line `line`, in metres, surely runs through RingAt(`centre`, `along`, 1.0),
    /// wherever its corners lie by chance. False says nothing.
    [[nodiscard]] bool SurelyCrossedBy(std::span<const PointM> line, const PointM& centre,
                                       const Direction& along) const;

    /// The churchyard round `centre` that `cut` leaves of its ring, as large as its area up to
    /// 0.2 %, or as near as 8 tries come; empty when nothing is left, std::nullopt when Clipper2
    /// failed. When `scale` is given, it gets the scale of the ring of the last try.
    [[nodiscard]] std::optional<Rings>
    Fit(const PointM& centre, const Direction& along,
        const std::function<std::optional<Rings>(const Ring&)>& cut, double* scale = nullptr) const;

private:
    std::uint64_t mSeed;
    std::size_t mPhase;
    double mAreaSquareM;
    double mLongForWide;
    double mHalfWidthM;
};

/// Whether every Block that AddBlocks will make of `outline`, without the land of `streets` and the
/// areas `amenities`, is at most kMaxBlockSquareM; std::nullopt when Clipper2 failed.
[[nodiscard]] std::optional<bool> BlocksFit(std::span<const Street> streets, const Rings& outline,
                                            std::span<const Rings* const> amenities);

/// A District's outline from `covered`, the land its streets and Amenities cover: grown by
/// kOutlineClosingM and shrunk back by as much, which fills the gaps up to twice that wide, and of
/// what is left the largest area; std::nullopt when Clipper2 failed.
[[nodiscard]] std::optional<Rings> CloseOutline(const Rings& covered);

/// Where `ring` lies against the land of the streets: whether it keeps clear of it; std::nullopt
/// when Clipper2 failed.
[[nodiscard]] std::optional<bool> KeepsClear(const Ring& ring, const Rings& streetLand);

/// The churchyard beside the Main Streets of `sketch`: the first place, outwards from the Centre
/// in its church directions, where its ring keeps clear of `streetLand`, moved one step back
/// towards the streets and cut along their land, so that it reaches to them. Empty when no place
/// keeps clear; std::nullopt when Clipper2 failed. Precondition: `streetLand` is the land of those
/// Main Streets.
[[nodiscard]] std::optional<Rings> ChurchyardBeside(const CentreSketch& sketch,
                                                    const Churchyard& churchyard,
                                                    const Rings& streetLand, std::uint64_t seed,
                                                    std::size_t phase);

} // namespace CityGrammar::Detail
