#pragma once

#include "Rules/Evaluation.hpp"
#include "Rules/Facts.hpp"
#include "Rules/RuleFile.hpp"

#include <CityGrammar/Result.hpp>

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string_view>

// Carries out the rules of `buildings` on one surface of a building: a wall, a gable or a side of a
// roof. Each is a rectangle that `across` and `up` cut, until only Shapes are left. What the facts
// of a piece are, and what a Shape makes there, the caller says through a Surface.

namespace CityGrammar::Detail {

/// How deep the rules of `buildings` may call each other on one surface. A Rule File that goes
/// deeper has a mistake.
inline constexpr std::size_t kMostFacadeRuleLevels = 64;

/// How many parts the cuts may make on one surface. A Rule File that makes more has a mistake.
inline constexpr std::size_t kMostPartsOnWall = 10'000;

/// How much a cut on a surface may be too long and still fit, in grid units: the ends of a wall are
/// rounded to the grid, as the corners of a Lot are for Placement.
inline constexpr std::int64_t kFacadeRoundingGu = 2;

/// A rectangle of a surface that a rule is applied to, in metres in the surface's frame: `across`
/// runs from mLeftM to mRightM, `up` from mBottomM to mTopM.
struct RulePiece {
    double mLeftM = 0.0;
    double mRightM = 0.0;
    double mBottomM = 0.0;
    double mTopM = 0.0;
    /// From KeyOfPart and KeyOfRepeatedPart: the whole surface has the key of its Place.
    std::uint64_t mKey = 0;
};

/// What the rules on one surface ask of it.
class Surface {
public:
    /// The facts on `piece`: those of the building, and those of the surface there.
    [[nodiscard]] virtual FactValues FactsOf(const RulePiece& piece) const = 0;
    /// Makes the Shape called `shape` in `piece`. A Shape the surface doesn't have makes nothing.
    virtual void MakeShape(std::string_view shape, const RulePiece& piece) = 0;

protected:
    Surface() = default;
    Surface(const Surface&) = default;
    Surface(Surface&&) = default;
    Surface& operator=(const Surface&) = default;
    Surface& operator=(Surface&&) = default;
    ~Surface() = default;
};

/// The number fact `name` of a building, which the caller has set. Precondition: it is a number.
[[nodiscard]] double NumberFact(const FactValues& facts, std::string_view name) noexcept;

/// How many storeys a building has: its fact `building.storeys`, rounded down, and at least 1.
[[nodiscard]] std::size_t StoreyCountOf(const FactValues& facts) noexcept;

/// The index of the rule of `buildings` of `kind` called `name`, or none.
[[nodiscard]] std::optional<std::size_t> FindRule(const DistrictKind& kind,
                                                  std::string_view name) noexcept;

/// Carries out the rule at `rule` of `kind` on `whole`, the whole surface, and makes its Shapes
/// on `surface`.
///
/// `up` cuts from mBottomM to mTopM, `across` from mLeftM to mRightM, and `from right` turns
/// `across` round. The sizes of a cut are those of CutSizesOf, with a tolerance of
/// kFacadeRoundingGu, and what it leaves at its end stays plain. `a x b` puts b across the cut:
/// from the bottom of the piece for `across`, from the left for `up`, and leaves the rest plain. A
/// cut that doesn't fit, whose sizes give no value, or that is `back`, `around` or
/// `from paired_side`, doesn't apply, and the next case is tried. A piece where no case applies
/// stays plain. The keys of the pieces come from KeyOfPart and KeyOfRepeatedPart, starting from
/// `whole.mKey`, while Place::mBuilding stays that of `place`.
///
/// Returns a mistake of ErrorCode::RuleFileInvalid, with the position and key path of a rule's
/// case, when rules call each other more than kMostFacadeRuleLevels deep or make more than
/// kMostPartsOnWall parts. Its message calls the surface `surfaceName`, such as "wall". Otherwise
/// returns none. Preconditions: `rule` is a rule of `kind`, and `evaluator` one for `kind`.
[[nodiscard]] std::optional<Error> CarryOutRules(std::size_t rule, const RulePiece& whole,
                                                 std::string_view surfaceName, Evaluator& evaluator,
                                                 const DistrictKind& kind, const Place& place,
                                                 Surface& surface);

} // namespace CityGrammar::Detail
