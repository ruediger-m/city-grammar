#include "Facades/SurfaceRules.hpp"

#include "Basics/Assert.hpp"
#include "Geometry/Grid.hpp"
#include "Rules/CutSizes.hpp"
#include "Rules/Evaluation.hpp"
#include "Rules/Facts.hpp"
#include "Rules/Notation.hpp"
#include "Rules/RuleFile.hpp"

#include <CityGrammar/Result.hpp>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <format>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <variant>

namespace CityGrammar::Detail {

namespace {

// Where the case of a rule stands in the Rule File, for a mistake found while carrying it out.
struct CaseRef {
    FilePosition mPosition = {};
    std::string_view mKeyPath = {};
};

// Carries out the rules of `buildings` on one surface. The way it tries the cases of a rule,
// reports a mistake and reads a side follows Placement's Lot, which keeps its own copy for now:
// Placement comes after Facades among the layers, and may share this once it uses CutSizesOf too.
class SurfaceRules {
public:
    SurfaceRules(Evaluator& evaluator, const DistrictKind& kind, const Place& place,
                 std::string_view surfaceName, Surface& surface) noexcept
        : mEvaluator(evaluator), mKind(kind), mPlace(place), mSurfaceName(surfaceName),
          mSurface(surface) {}

    // Carries out the rule at `rule` on the whole surface. Returns the mistake in the file, if any.
    std::optional<Error> Run(std::size_t rule, const RulePiece& whole) {
        ApplyRule(rule, whole, 1, nullptr);
        return mError;
    }

private:
    [[nodiscard]] Place PlaceOf(std::uint64_t key) const noexcept {
        Place place = mPlace;
        place.mPiece = key;
        return place;
    }

    void Fail(const CaseRef& where, std::string message) {
        if (!mError.has_value()) {
            mError = Error{.mCode = ErrorCode::RuleFileInvalid,
                           .mMessage = std::move(message),
                           .mKeyPath = std::string(where.mKeyPath),
                           .mLine = where.mPosition.mLine,
                           .mColumn = where.mPosition.mColumn};
        }
    }

    void FailTooManyParts(const CaseRef& here) {
        Fail(here, std::format("the rules make more than {} parts on one {}", kMostPartsOnWall,
                               mSurfaceName));
    }

    // Counts one more part on the surface. Returns false, having failed with the case `here`, when
    // there are more than kMostPartsOnWall.
    bool CountPart(const CaseRef& here) {
        if (++mParts > kMostPartsOnWall) {
            FailTooManyParts(here);
            return false;
        }
        return true;
    }

    // Carries out the rule at `rule` on `piece`, `level` rules deep, named by the case `caller`.
    void ApplyRule(std::size_t rule, const RulePiece& piece, std::size_t level,
                   const CaseRef* caller) {
        if (mError.has_value()) {
            return;
        }
        if (level > kMostFacadeRuleLevels) {
            CITY_GRAMMAR_ASSERT(caller != nullptr, "a rule deeper than the first has a caller");
            Fail(caller != nullptr ? *caller : CaseRef{},
                 std::format("the rules call each other more than {} levels deep",
                             kMostFacadeRuleLevels));
            return;
        }
        CITY_GRAMMAR_ASSERT(rule < mKind.mBuildingsRules.size(), "the rule exists");
        const RuleDefinition& definition = mKind.mBuildingsRules[rule];
        const Place place = PlaceOf(piece.mKey);
        const FactValues facts = mSurface.FactsOf(piece);
        std::optional<std::size_t> at =
            mEvaluator.FirstCase(definition.mCases, definition.mName, facts, place);
        while (at.has_value()) {
            const Located<Rule>& what = definition.mCases[*at].mDo;
            const CaseRef here{.mPosition = what.mPosition,
                               .mKeyPath = *at < definition.mCaseKeyPaths.size()
                                               ? std::string_view(definition.mCaseKeyPaths[*at])
                                               : std::string_view{}};
            if (what.mValue.mKind == RuleKind::Shape) {
                ApplyName(what.mValue.mShape, piece, level, here);
                return;
            }
            if (TryCut(what.mValue, piece, facts, level, here)) {
                return;
            }
            at = mEvaluator.FirstCase(definition.mCases, definition.mName, facts, place, *at + 1);
        }
        // No case applies: the piece stays plain, which is no mistake.
    }

    // Makes `name`, a rule or a Shape, of `piece`, which the case `here` gave.
    void ApplyName(const Name& name, const RulePiece& piece, std::size_t level,
                   const CaseRef& here) {
        if (mError.has_value()) {
            return;
        }
        if (name.mKind == NameKind::Rule) {
            ApplyRule(name.mIndex, piece, level + 1, &here);
            return;
        }
        CITY_GRAMMAR_ASSERT(name.mKind == NameKind::Shape && name.mIndex < Shapes().size(),
                            "a rule names rules and Shapes");
        if (name.mIndex >= Shapes().size()) {
            return;
        }
        mSurface.MakeShape(Shapes()[name.mIndex].mName, piece);
    }

    // Which side an `across` cut starts from: whether it is the right one. None when the cut
    // doesn't apply.
    std::optional<bool> FromRight(const std::optional<Side>& side, const FactValues& facts,
                                  const Place& place) {
        if (!side.has_value()) {
            return false;
        }
        switch (side->mKind) {
        case SideKind::Left:
            return false;
        case SideKind::Right:
            return true;
        case SideKind::PairedSide:
            // A surface of a building has no partner.
            return std::nullopt;
        case SideKind::Choice:
            break;
        }
        const std::optional<NumberOrWord> result =
            mEvaluator.ChoiceResult(side->mChoice.mIndex, facts, place);
        const std::string* word = result.has_value() ? std::get_if<std::string>(&*result) : nullptr;
        if (word == nullptr) {
            return std::nullopt;
        }
        return *word == "right";
    }

    // Carries out the cut `rule` on `piece`, whose facts are `facts`, the case `here`. Returns
    // whether it applies; when it doesn't, it has made nothing.
    bool TryCut(const Rule& rule, const RulePiece& piece, const FactValues& facts,
                std::size_t level, const CaseRef& here) {
        if (rule.mDirection != CutDirection::Across && rule.mDirection != CutDirection::Up) {
            // `back` and `around` mean nothing on a surface of a building.
            return false;
        }
        const bool across = rule.mDirection == CutDirection::Across;
        const Place place = PlaceOf(piece.mKey);
        const std::optional<bool> fromRight = FromRight(rule.mFrom, facts, place);
        if (!fromRight.has_value()) {
            return false;
        }
        // `from right` turns only `across` round.
        const bool reversed = across && *fromRight;
        const double lengthM = across ? piece.mRightM - piece.mLeftM : piece.mTopM - piece.mBottomM;
        const double widthM = across ? piece.mTopM - piece.mBottomM : piece.mRightM - piece.mLeftM;
        const double toleranceM = GuToMetres(kFacadeRoundingGu);
        const auto size = [&](const SizeRequest& request) -> std::optional<double> {
            const Place at =
                request.mCopy.has_value()
                    ? PlaceOf(KeyOfRepeatedPart(piece.mKey, request.mPart, *request.mCopy))
                    : place;
            return mEvaluator.Calculate(*request.mCalculation, facts, at);
        };
        const std::size_t mostParts = kMostPartsOnWall - std::min(mParts, kMostPartsOnWall);
        const CutSizes sizes =
            CutSizesOf(rule.mParts, lengthM, widthM, toleranceM, mostParts, SizeRef(size));
        if (sizes.mOutcome == CutOutcome::TooManyParts) {
            FailTooManyParts(here);
            return true;
        }
        if (sizes.mOutcome == CutOutcome::DoesNotFit) {
            return false;
        }

        // Lay the parts out from the start side. The last part takes a strip at the end that is
        // as thin as rounding.
        std::size_t last = sizes.mParts.size();
        for (std::size_t i = 0; i < sizes.mParts.size(); ++i) {
            last = sizes.mParts[i].mSizeM > 0.0 ? i : last;
        }
        const bool fillsEnd = sizes.mLeftOverM <= toleranceM;
        double atM = 0.0;
        for (std::size_t i = 0; i < sizes.mParts.size() && !mError.has_value(); ++i) {
            const SizedPart& one = sizes.mParts[i];
            // Never beyond the piece, where fixed sizes are too long by rounding.
            const double beginM = std::min(atM, lengthM);
            atM = std::min(atM + one.mSizeM, lengthM);
            if (one.mSizeM <= 0.0) {
                continue;
            }
            if (!CountPart(here)) {
                return true;
            }
            const bool atEnd = i == last && fillsEnd;
            RulePiece sub = Along(piece, across, reversed, beginM, atEnd ? lengthM : atM);
            sub.mKey = one.mCopy.has_value() ? KeyOfRepeatedPart(piece.mKey, one.mPart, *one.mCopy)
                                             : KeyOfPart(piece.mKey, one.mPart);
            if (one.mCrossM.has_value()) {
                // `a x b` puts b across the cut, from the bottom or the left. The rest is plain.
                const double crossM = *one.mCrossM;
                if (crossM <= 0.0) {
                    continue;
                }
                if (widthM - crossM > toleranceM) {
                    sub = Along(sub, !across, false, 0.0, crossM);
                }
            }
            ApplyName(rule.mParts[one.mPart].mShape, sub, level, here);
        }
        return true;
    }

    // The part of `piece` from `beginM` to `endM` along `across` or up, counted from its right
    // side when `reversed`. An end at 0 or at the piece's length takes the piece's side exactly.
    static RulePiece Along(const RulePiece& piece, bool across, bool reversed, double beginM,
                           double endM) noexcept {
        RulePiece part = piece;
        if (!across) {
            const double heightM = piece.mTopM - piece.mBottomM;
            part.mBottomM = beginM <= 0.0 ? piece.mBottomM : piece.mBottomM + beginM;
            part.mTopM = endM >= heightM ? piece.mTopM : piece.mBottomM + endM;
            return part;
        }
        const double widthM = piece.mRightM - piece.mLeftM;
        if (!reversed) {
            part.mLeftM = beginM <= 0.0 ? piece.mLeftM : piece.mLeftM + beginM;
            part.mRightM = endM >= widthM ? piece.mRightM : piece.mLeftM + endM;
        } else {
            part.mRightM = beginM <= 0.0 ? piece.mRightM : piece.mRightM - beginM;
            part.mLeftM = endM >= widthM ? piece.mLeftM : piece.mRightM - endM;
        }
        return part;
    }

    Evaluator& mEvaluator;
    const DistrictKind& mKind;
    Place mPlace;
    std::string_view mSurfaceName;
    Surface& mSurface;
    std::size_t mParts = 0;
    std::optional<Error> mError = std::nullopt;
};

} // namespace

double NumberFact(const FactValues& facts, std::string_view name) noexcept {
    const auto* value = std::get_if<double>(&facts.Get(name));
    CITY_GRAMMAR_ASSERT(value != nullptr, "the fact is a number");
    return value != nullptr ? *value : 0.0;
}

std::size_t StoreyCountOf(const FactValues& facts) noexcept {
    const double storeys = std::floor(NumberFact(facts, "building.storeys"));
    return storeys >= 1.0 ? static_cast<std::size_t>(storeys) : 1;
}

std::optional<std::size_t> FindRule(const DistrictKind& kind, std::string_view name) noexcept {
    for (std::size_t i = 0; i < kind.mBuildingsRules.size(); ++i) {
        if (kind.mBuildingsRules[i].mName == name) {
            return i;
        }
    }
    return std::nullopt;
}

std::optional<Error> CarryOutRules(std::size_t rule, const RulePiece& whole,
                                   std::string_view surfaceName, Evaluator& evaluator,
                                   const DistrictKind& kind, const Place& place, Surface& surface) {
    return SurfaceRules(evaluator, kind, place, surfaceName, surface).Run(rule, whole);
}

} // namespace CityGrammar::Detail
