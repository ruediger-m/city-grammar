#include "Basics/Hash.hpp"
#include "Layout/Layout.hpp"
#include "Layout/StreetLand.hpp"
#include "Objects/BuildingObjects.hpp"
#include "Rules/Colours.hpp"
#include "Rules/Evaluation.hpp"
#include "Rules/Notation.hpp"
#include "Rules/RuleFile.hpp"
#include "Settlement/SettlementAccess.hpp"
#include "fakes/FakeExecutors.hpp"
#include "fakes/RecordingLogSink.hpp"
#include "unit/Export/BuildingsChecks.hpp"
#include "unit/Settlement/HostSettlements.hpp"

#include <CityGrammar/Buildings.hpp>
#include <CityGrammar/Executor.hpp>
#include <CityGrammar/Export.hpp>
#include <CityGrammar/Log.hpp>
#include <CityGrammar/Result.hpp>
#include <CityGrammar/Settlement.hpp>
#include <CityGrammar/SettlementSettings.hpp>
#include <CityGrammar/Sliders.hpp>

#include <gtest/gtest.h>

#include <algorithm>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <format>
#include <functional>
#include <memory>
#include <optional>
#include <set>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

// MakeBuildings after an edit (#385): it makes only the buildings of the Districts that the edit
// changed, takes over the others from the last result, and still gives the result from scratch,
// byte for byte.

using CityGrammar::BuildingsOfSettlement;
using CityGrammar::DistrictBuildings;
using CityGrammar::ErrorCode;
using CityGrammar::GlbDetail;
using CityGrammar::LogLevel;
using CityGrammar::LogSource;
using CityGrammar::MakeBuildings;
using CityGrammar::PhaseSettings;
using CityGrammar::Result;
using CityGrammar::Settlement;
using CityGrammar::SettlementSettings;
using CityGrammar::ThreadPool;
using CityGrammar::Detail::Calculation;
using CityGrammar::Detail::CalculationKind;
using CityGrammar::Detail::Case;
using CityGrammar::Detail::Cases;
using CityGrammar::Detail::ColourUse;
using CityGrammar::Detail::DistrictKind;
using CityGrammar::Detail::Layout;
using CityGrammar::Detail::Rule;
using CityGrammar::Detail::RuleFile;
using CityGrammar::Detail::RuleKind;
using CityGrammar::Detail::SettlementAccess;
using CityGrammar::Detail::SettlementOrigin;
using CityGrammar::Detail::Shares;
using CityGrammar::Detail::TowerTop;
using CityGrammar::Detail::WordOrShares;
using CityGrammar::Testing::DifferenceOf;
using CityGrammar::Testing::RecordingLogSink;
using CityGrammar::Testing::StoppingExecutor;

namespace {

ThreadPool& Pool() {
    static ThreadPool sPool(4);
    return sPool;
}

// The Districts of a result, as numbers.
using Districts = std::set<std::size_t>;

// `text` with the first `from` after `marker` replaced by `to`; a failure when there is none.
std::string Replaced(std::string_view text, std::string_view marker, std::string_view from,
                     std::string_view to) {
    const std::size_t after = text.find(marker);
    const std::size_t at = after == std::string_view::npos ? after : text.find(from, after);
    if (at == std::string_view::npos) {
        ADD_FAILURE() << "no `" << from << "` after `" << marker << "`";
        return std::string(text);
    }
    std::string replaced(text);
    replaced.replace(at, from.size(), to);
    return replaced;
}

// The texts of the three Rule Files, in the order of the Rule Files that ship.
struct Texts {
    std::string mPreIndustrial;
    std::string mGruenderzeit;
    std::string mContemporary;

    [[nodiscard]] std::vector<std::string_view> Views() const {
        return {mPreIndustrial, mGruenderzeit, mContemporary};
    }
};

// The Rule Files that ship, with the Gründerzeit's changed for the tests: a Slider `plinth` that
// only `plinth_height` of the tenements names, and a District Kind `tenement_copies` that takes
// over everything of the tenements with `based_on`.
const Texts& BaseTexts() {
    static const Texts sTexts = [] {
        Texts texts{.mPreIndustrial = std::string(HostSettlements::ShippedText("Pre-industrial")),
                    .mGruenderzeit = std::string(HostSettlements::ShippedText("Gründerzeit")),
                    .mContemporary = std::string(HostSettlements::ShippedText("Contemporary"))};
        texts.mGruenderzeit = Replaced(texts.mGruenderzeit, "[sliders]", "[sliders]\n",
                                       "[sliders]\nplinth = { value = 0.9, min = 0.3, max = 1.5, "
                                       "step = 0.1, unit = \"m\", label = \"Plinth\" }\n");
        texts.mGruenderzeit = Replaced(texts.mGruenderzeit, "plinth_height = [", "  { do = 0.9 },",
                                       "  { do = \"plinth\" },");
        texts.mGruenderzeit += "\n[tenement_copies]\nbased_on = \"tenements\"\nbelongs = []\n";
        return texts;
    }();
    return sTexts;
}

// A Phase of each Era: a village, tenements, the copies of the tenements and the village edge.
SettlementSettings ThreeErasSettings(std::size_t phases = 4, std::uint64_t seed = 1) {
    SettlementSettings settings{
        .mSeed = seed,
        .mPhases = {
            PhaseSettings{
                .mEra = "Pre-industrial", .mMainBuildings = 60, .mDistrictKind = "village"},
            PhaseSettings{
                .mEra = "Gründerzeit", .mMainBuildings = 60, .mDistrictKind = "tenements"},
            PhaseSettings{
                .mEra = "Gründerzeit", .mMainBuildings = 40, .mDistrictKind = "tenement_copies"},
            PhaseSettings{
                .mEra = "Contemporary", .mMainBuildings = 50, .mDistrictKind = "village_edge"}}};
    settings.mPhases.resize(phases);
    return settings;
}

std::shared_ptr<const Settlement> SettlementOf(const SettlementSettings& settings,
                                               const Texts& texts,
                                               const Settlement* last = nullptr) {
    const std::vector<std::string_view> views = texts.Views();
    Result<Settlement> made =
        CityGrammar::MakeSettlement(settings, views, &Pool(), nullptr, {}, nullptr, last);
    if (!made.has_value()) {
        ADD_FAILURE() << made.error().mMessage;
        return nullptr;
    }
    return std::make_shared<const Settlement>(std::move(made).value());
}

const std::shared_ptr<const Settlement>& ThreeEras() {
    static const std::shared_ptr<const Settlement> sMade =
        SettlementOf(ThreeErasSettings(), BaseTexts());
    return sMade;
}

// The Districts of `layout` of the Era `era` whose District Kind is one of `kinds`.
Districts DistrictsOf(const Layout& layout, std::string_view era,
                      const std::vector<std::string_view>& kinds) {
    Districts found;
    for (std::size_t d = 0; d < layout.mDistricts.size(); ++d) {
        if (layout.mDistricts[d].mEra == era &&
            std::ranges::find(kinds, layout.mDistricts[d].mDistrictKind) != kinds.end()) {
            found.insert(d);
        }
    }
    return found;
}

Districts AllOf(const Layout& layout) {
    Districts all;
    for (std::size_t d = 0; d < layout.mDistricts.size(); ++d) {
        all.insert(d);
    }
    return all;
}

// The Districts that MakeBuildings made again for `made` after `last`: all when `last` is in
// another level of detail, else those whose hash of what they are made from is another.
Districts MadeAgain(const BuildingsOfSettlement& made, const BuildingsOfSettlement& last) {
    Districts again;
    for (std::size_t d = 0; d < made.mDistricts.size(); ++d) {
        if (made.mDetail != last.mDetail || d >= last.mDistricts.size() ||
            made.mDistricts[d].mMadeFrom != last.mDistricts[d].mMadeFrom) {
            again.insert(d);
        }
    }
    return again;
}

// The number of Districts taken over that the info record of `log` says, or none.
std::optional<std::size_t> TakenOverInLog(const RecordingLogSink& log) {
    for (const RecordingLogSink::Record& record : log.RecordsFrom(LogSource::Settlement)) {
        const std::size_t at = record.mMessage.find(" parts, took over ");
        if (record.mLevel == LogLevel::Info && at != std::string::npos) {
            return std::stoul(
                record.mMessage.substr(at + std::string_view(" parts, took over ").size()));
        }
    }
    return std::nullopt;
}

// What differs between `made` after `last` and `scratch`, made without a last result: the Parts,
// the hashes and what they are made from, and whether a District changed, which is whether its
// hash differs from that in `last`. Empty when nothing does.
std::string DifferenceFromScratch(const BuildingsOfSettlement& made,
                                  const BuildingsOfSettlement& scratch,
                                  const BuildingsOfSettlement& last) {
    std::string difference = DifferenceOf(made, scratch);
    if (!difference.empty()) {
        return difference;
    }
    for (std::size_t d = 0; d < made.mDistricts.size(); ++d) {
        const DistrictBuildings& district = made.mDistricts[d];
        const bool changed = !(last.mDetail == made.mDetail && d < last.mDistricts.size() &&
                               last.mDistricts[d].mHash == district.mHash);
        if (district.mMadeFrom != scratch.mDistricts[d].mMadeFrom) {
            return std::format("District {} is made from another hash", d);
        }
        if (district.mChanged != changed) {
            return std::format("District {} says wrongly whether it changed", d);
        }
    }
    return "";
}

BuildingsOfSettlement BuildingsOf(const Settlement& settlement, GlbDetail detail,
                                  CityGrammar::Executor* executor,
                                  const BuildingsOfSettlement* last = nullptr,
                                  CityGrammar::LogSink* logSink = nullptr) {
    Result<BuildingsOfSettlement> made = MakeBuildings(settlement, detail, executor, logSink, last);
    if (!made.has_value()) {
        ADD_FAILURE() << made.error().mMessage;
        return {};
    }
    return std::move(made).value();
}

// Makes the buildings of `settlement` after `last`, on one thread and on several, and checks them
// against those from scratch, and that it made again exactly `expected`. Returns the result.
BuildingsOfSettlement CheckEdit(const Settlement& settlement, GlbDetail detail,
                                const BuildingsOfSettlement& last, const Districts& expected) {
    const BuildingsOfSettlement scratch = BuildingsOf(settlement, detail, &Pool());
    RecordingLogSink log(LogLevel::Info);
    const BuildingsOfSettlement made = BuildingsOf(settlement, detail, &Pool(), &last, &log);
    const BuildingsOfSettlement oneThread = BuildingsOf(settlement, detail, nullptr, &last);
    EXPECT_EQ(DifferenceFromScratch(made, scratch, last), "");
    EXPECT_EQ(DifferenceFromScratch(oneThread, scratch, last), "");
    const Districts again = MadeAgain(made, last);
    EXPECT_EQ(again, expected);
    EXPECT_EQ(TakenOverInLog(log), made.mDistricts.size() - again.size());
    return made;
}

// The Districts of `made` that changed.
Districts ChangedOf(const BuildingsOfSettlement& made) {
    Districts changed;
    for (std::size_t d = 0; d < made.mDistricts.size(); ++d) {
        if (made.mDistricts[d].mChanged) {
            changed.insert(d);
        }
    }
    return changed;
}

TEST(MakeBuildingsAfterAnEdit, MakesAgainOnlyTheDistrictsThatTheEditChanged) {
    const std::shared_ptr<const Settlement>& base = ThreeEras();
    ASSERT_NE(base, nullptr);
    const Layout& baseLayout = SettlementAccess::LayoutOf(*base);
    ASSERT_FALSE(DistrictsOf(baseLayout, "Pre-industrial", {"village"}).empty());
    ASSERT_FALSE(DistrictsOf(baseLayout, "Gründerzeit", {"tenements"}).empty());
    ASSERT_FALSE(DistrictsOf(baseLayout, "Gründerzeit", {"tenement_copies"}).empty());
    ASSERT_FALSE(DistrictsOf(baseLayout, "Contemporary", {"village_edge"}).empty());
    const BuildingsOfSettlement last = BuildingsOf(*base, GlbDetail::Simpler, &Pool());
    const Texts& texts = BaseTexts();

    struct Edit {
        std::string_view mName;
        Texts mTexts;
        // Whether the Layout stays as it was, so that only the Rule Files count.
        bool mSameLayout = true;
        // The Districts it makes again, by the Era and the District Kinds.
        std::string_view mEra;
        std::vector<std::string_view> mKinds;
    };
    Texts comment = texts;
    comment.mPreIndustrial = "# A comment at the top.\n" + comment.mPreIndustrial;
    comment.mGruenderzeit = "# A comment at the top.\n" + comment.mGruenderzeit;
    comment.mContemporary = "# A comment at the top.\n" + comment.mContemporary;
    Texts label = texts;
    label.mGruenderzeit =
        Replaced(label.mGruenderzeit, "[sliders]", "\"Rear buildings\"", "\"Back buildings\"");
    label.mPreIndustrial =
        Replaced(label.mPreIndustrial, "[sliders]", "\"Yards joined\"", "\"Joined yards\"");
    // The villas and their Slider aren't in the Settlement.
    Texts unusedSlider = texts;
    unusedSlider.mGruenderzeit =
        CityGrammar::MoveSlider(texts.mGruenderzeit, "villa_width", 24).value();
    Texts tenementColour = texts;
    tenementColour.mGruenderzeit =
        Replaced(tenementColour.mGruenderzeit, "[tenements.buildings]",
                 "\"25%: ochre | 25%: sand | 19%: cream", "\"25%: rose | 25%: sand | 19%: cream");
    Texts villageColour = texts;
    villageColour.mPreIndustrial =
        Replaced(villageColour.mPreIndustrial, "[village.buildings]",
                 "\"33%: cream | 25%: white | 17%: ochre", "\"33%: rose | 25%: white | 17%: ochre");
    Texts edgeColour = texts;
    edgeColour.mContemporary = Replaced(edgeColour.mContemporary, "[village_edge.buildings]",
                                        "\"45%: white | 22%: cream", "\"45%: blue | 22%: cream");
    Texts tenementSize = texts;
    tenementSize.mGruenderzeit = Replaced(tenementSize.mGruenderzeit, "window_width = [",
                                          "  { do = 1.15 },", "  { do = 1.3 },");
    Texts tenementRule = texts;
    tenementRule.mGruenderzeit = Replaced(tenementRule.mGruenderzeit, "[tenements.buildings]",
                                          "Column = \"up { rest: Floors | 0.45: Cornice }\"",
                                          "Column = \"up { rest: Floors | 0.6: Cornice }\"");
    Texts buildingsSlider = texts;
    buildingsSlider.mGruenderzeit =
        CityGrammar::MoveSlider(texts.mGruenderzeit, "plinth", 1.2).value();

    const std::vector<Edit> edits = {
        {.mName = "none", .mTexts = texts, .mEra = "", .mKinds = {}},
        {.mName = "a comment at the top", .mTexts = comment, .mEra = "", .mKinds = {}},
        {.mName = "a label", .mTexts = label, .mEra = "", .mKinds = {}},
        {.mName = "a Slider that nothing in buildings uses",
         .mTexts = unusedSlider,
         .mEra = "",
         .mKinds = {}},
        {.mName = "a colour of the tenements",
         .mTexts = tenementColour,
         .mEra = "Gründerzeit",
         .mKinds = {"tenements", "tenement_copies"}},
        {.mName = "a colour of the village",
         .mTexts = villageColour,
         .mEra = "Pre-industrial",
         .mKinds = {"village"}},
        {.mName = "a colour of the village edge",
         .mTexts = edgeColour,
         .mEra = "Contemporary",
         .mKinds = {"village_edge"}},
        {.mName = "a size of the tenements",
         .mTexts = tenementSize,
         .mEra = "Gründerzeit",
         .mKinds = {"tenements", "tenement_copies"}},
        {.mName = "a rule of the tenements",
         .mTexts = tenementRule,
         .mEra = "Gründerzeit",
         .mKinds = {"tenements", "tenement_copies"}},
        {.mName = "a Slider that only buildings use",
         .mTexts = buildingsSlider,
         .mEra = "Gründerzeit",
         .mKinds = {"tenements", "tenement_copies"}},
    };
    for (const Edit& edit : edits) {
        SCOPED_TRACE(edit.mName);
        const std::shared_ptr<const Settlement> edited =
            SettlementOf(ThreeErasSettings(), edit.mTexts, base.get());
        ASSERT_NE(edited, nullptr);
        const Layout& layout = SettlementAccess::LayoutOf(*edited);
        ASSERT_EQ(layout == baseLayout, edit.mSameLayout);
        const Districts expected = DistrictsOf(layout, edit.mEra, edit.mKinds);
        const BuildingsOfSettlement made = CheckEdit(*edited, GlbDetail::Simpler, last, expected);
        // What was made again looks different, so the check has something to find.
        if (!expected.empty()) {
            const Districts changed = ChangedOf(made);
            EXPECT_TRUE(std::ranges::includes(expected, changed));
            EXPECT_FALSE(changed.empty());
        }
    }

    {
        SCOPED_TRACE("the level of detail");
        static_cast<void>(CheckEdit(*base, GlbDetail::Full, last, AllOf(baseLayout)));
    }
    {
        SCOPED_TRACE("the seed");
        const std::shared_ptr<const Settlement> reseeded =
            SettlementOf(ThreeErasSettings(4, 2), texts, base.get());
        ASSERT_NE(reseeded, nullptr);
        static_cast<void>(CheckEdit(*reseeded, GlbDetail::Simpler, last,
                                    AllOf(SettlementAccess::LayoutOf(*reseeded))));
    }
}

// Whether what the buildings of District `district` are made from differs between the Layouts
// `before` and `after`, as far as a test can see it: a Footprint of it, or the facts of the Lot of
// one of its Main Buildings.
bool InputsDiffer(const Layout& before, const Layout& after, std::size_t district,
                  const std::vector<CityGrammar::Detail::Ring>& reachBefore,
                  const std::vector<CityGrammar::Detail::Ring>& reachAfter) {
    for (std::uint32_t f = 0; f < after.mFootprints.size(); ++f) {
        const CityGrammar::Detail::Footprint& footprint = after.mFootprints[f];
        if (after.mBlocks[after.mLots[footprint.mLot].mBlock].mDistrict != district) {
            continue;
        }
        if (f >= before.mFootprints.size() || !(before.mFootprints[f] == footprint)) {
            return true;
        }
        const CityGrammar::Detail::FactValues factsBefore = CityGrammar::Detail::FactsOfLot(
            before, footprint.mLot, CityGrammar::Region::CentreAndSouth, reachBefore);
        const CityGrammar::Detail::FactValues factsAfter = CityGrammar::Detail::FactsOfLot(
            after, footprint.mLot, CityGrammar::Region::CentreAndSouth, reachAfter);
        if (!(factsBefore.mValues == factsAfter.mValues)) {
            return true;
        }
    }
    return false;
}

TEST(MakeBuildingsAfterAnEdit, MakesANewPhaseAndOlderDistrictsOnlyWhereAFactOfABuildingChanged) {
    const std::shared_ptr<const Settlement>& all = ThreeEras();
    ASSERT_NE(all, nullptr);
    const std::shared_ptr<const Settlement> three = SettlementOf(ThreeErasSettings(3), BaseTexts());
    ASSERT_NE(three, nullptr);
    const BuildingsOfSettlement last = BuildingsOf(*three, GlbDetail::Simpler, &Pool());
    const Layout& before = SettlementAccess::LayoutOf(*three);
    const Layout& after = SettlementAccess::LayoutOf(*all);
    ASSERT_GT(after.mDistricts.size(), before.mDistricts.size());

    const BuildingsOfSettlement scratch = BuildingsOf(*all, GlbDetail::Simpler, &Pool());
    const BuildingsOfSettlement made = BuildingsOf(*all, GlbDetail::Simpler, &Pool(), &last);
    const BuildingsOfSettlement oneThread = BuildingsOf(*all, GlbDetail::Simpler, nullptr, &last);
    EXPECT_EQ(DifferenceFromScratch(made, scratch, last), "");
    EXPECT_EQ(DifferenceFromScratch(oneThread, scratch, last), "");

    const Districts again = MadeAgain(made, last);
    const std::optional<CityGrammar::Detail::Rings> reachBefore =
        CityGrammar::Detail::StreetReach(before);
    const std::optional<CityGrammar::Detail::Rings> reachAfter =
        CityGrammar::Detail::StreetReach(after);
    ASSERT_TRUE(reachBefore.has_value() && reachAfter.has_value());
    std::size_t takenOver = 0;
    for (std::size_t d = 0; d < after.mDistricts.size(); ++d) {
        SCOPED_TRACE(d);
        if (d >= before.mDistricts.size()) {
            EXPECT_TRUE(again.contains(d)) << "a new District";
        } else if (again.contains(d)) {
            EXPECT_TRUE(InputsDiffer(before, after, d, *reachBefore, *reachAfter));
        } else {
            ++takenOver;
        }
    }
    EXPECT_GT(takenOver, 0U);
}

// The Districts of `after` with a Main Building whose Lot has other facts than in `before`, which
// has the same Lots and Footprints.
Districts WithOtherFacts(const Layout& before, const Layout& after) {
    const std::optional<CityGrammar::Detail::Rings> reachBefore =
        CityGrammar::Detail::StreetReach(before);
    const std::optional<CityGrammar::Detail::Rings> reachAfter =
        CityGrammar::Detail::StreetReach(after);
    EXPECT_TRUE(reachBefore.has_value() && reachAfter.has_value());
    Districts found;
    for (const CityGrammar::Detail::Footprint& footprint : after.mFootprints) {
        if (footprint.mPart != CityGrammar::Detail::BuildingPart::MainBuilding ||
            !reachBefore.has_value() || !reachAfter.has_value()) {
            continue;
        }
        const CityGrammar::Detail::FactValues one = CityGrammar::Detail::FactsOfLot(
            before, footprint.mLot, CityGrammar::Region::CentreAndSouth, *reachBefore);
        const CityGrammar::Detail::FactValues other = CityGrammar::Detail::FactsOfLot(
            after, footprint.mLot, CityGrammar::Region::CentreAndSouth, *reachAfter);
        if (!(one.mValues == other.mValues)) {
            found.insert(after.mBlocks[after.mLots[footprint.mLot].mBlock].mDistrict);
        }
    }
    return found;
}

TEST(MakeBuildingsAfterAnEdit, MakesAgainTheDistrictsWhereOnlyAFactOfABuildingChanged) {
    // A street that becomes a Main Street changes `street.main` of the Lots along it, and nothing
    // of the Footprints, which stay as they are here.
    const std::shared_ptr<const Settlement>& settlement = ThreeEras();
    ASSERT_NE(settlement, nullptr);
    const Layout& before = SettlementAccess::LayoutOf(*settlement);
    const BuildingsOfSettlement last = BuildingsOf(*settlement, GlbDetail::Simpler, &Pool());
    std::size_t checked = 0;
    for (std::size_t street = 0; street < before.mStreets.size() && checked < 3; ++street) {
        if (before.mStreets[street].mIsMainStreet) {
            continue;
        }
        Layout after = before;
        after.mStreets[street].mIsMainStreet = true;
        const Districts expected = WithOtherFacts(before, after);
        if (expected.empty() || expected == AllOf(after)) {
            continue;
        }
        SCOPED_TRACE(street);
        ++checked;
        const Settlement edited =
            SettlementAccess::Make(std::move(after), SettlementAccess::OriginOf(*settlement));
        static_cast<void>(CheckEdit(edited, GlbDetail::Simpler, last, expected));
    }
    EXPECT_EQ(checked, 3U);
}

// ---------------------------------------------------------------------------------------------
// Edits of the Rule Files as they are read, one for each key, rule and choice of [kind.buildings].

// Changes `value` so that it gives another result, where it can. Returns whether it changed it.
bool ChangeValue(Calculation& calculation) {
    // The old value times 1.25.
    Calculation factor;
    factor.mKind = CalculationKind::Number;
    factor.mNumber = 1.25;
    Calculation product;
    product.mKind = CalculationKind::Product;
    product.mTerms.push_back(std::move(calculation));
    product.mTerms.push_back(std::move(factor));
    product.mOperators.push_back(CityGrammar::Detail::Operator::Times);
    calculation = std::move(product);
    return true;
}

bool ChangeValue(Shares& shares) {
    // Each part gets the result of the next, so the same results stay possible.
    if (shares.mParts.size() < 2) {
        return false;
    }
    const CityGrammar::Detail::NumberOrWord first = shares.mParts.front().mResult;
    for (std::size_t i = 0; i + 1 < shares.mParts.size(); ++i) {
        shares.mParts[i].mResult = shares.mParts[i + 1].mResult;
    }
    shares.mParts.back().mResult = first;
    return true;
}

// Whether two parts of a cut are the same: of the same kind, with the same shape and with sizes
// that are the same numbers.
bool SamePart(const CityGrammar::Detail::CutPart& one, const CityGrammar::Detail::CutPart& other) {
    if (one.mKind != other.mKind || one.mShape.mKind != other.mShape.mKind ||
        one.mShape.mIndex != other.mShape.mIndex || one.mSizes.size() != other.mSizes.size()) {
        return false;
    }
    for (std::size_t i = 0; i < one.mSizes.size(); ++i) {
        if (one.mSizes[i].mKind != CalculationKind::Number ||
            other.mSizes[i].mKind != CalculationKind::Number ||
            one.mSizes[i].mNumber != other.mSizes[i].mNumber) {
            return false;
        }
    }
    return true;
}

bool ChangeValue(Rule& rule) {
    // A cut of parts that are all the same, such as `across { rest: Door | rest: Door }`, stays.
    if (rule.mKind != RuleKind::Cut || rule.mParts.size() < 2 ||
        std::ranges::all_of(rule.mParts, [&rule](const CityGrammar::Detail::CutPart& part) {
            return SamePart(part, rule.mParts.front());
        })) {
        return false;
    }
    std::ranges::rotate(rule.mParts, rule.mParts.end() - 1);
    return true;
}

// Another colour of `use`, or a frame colour for the frames.
std::size_t OtherColour(std::size_t colour) {
    const std::span<const CityGrammar::Detail::NamedColour> colours =
        CityGrammar::Detail::Colours();
    const std::size_t white = CityGrammar::Detail::ColourIndex("white_frame");
    const std::size_t dark = CityGrammar::Detail::ColourIndex("dark_frame");
    if (colour == white || colour == dark) {
        return colour == white ? dark : white;
    }
    const ColourUse use = colours[colour].mUse;
    for (std::size_t next = 1; next < colours.size(); ++next) {
        const std::size_t other = (colour + next) % colours.size();
        if (colours[other].mUse == use) {
            return other;
        }
    }
    return colour;
}

bool ChangeValue(WordOrShares<std::size_t>& value) {
    if (std::size_t* colour = std::get_if<std::size_t>(&value)) {
        *colour = OtherColour(*colour);
        return true;
    }
    return ChangeValue(std::get<Shares>(value));
}

bool ChangeValue(WordOrShares<TowerTop>& value) {
    if (TowerTop* top = std::get_if<TowerTop>(&value)) {
        *top = *top == TowerTop::Spire ? TowerTop::Pyramid : TowerTop::Spire;
        return true;
    }
    return ChangeValue(std::get<Shares>(value));
}

// Puts the last case first, which has no condition in most values, or changes the value of the
// only one.
template <class T>
bool Change(Cases<T>& cases) {
    if (cases.size() >= 2) {
        std::ranges::rotate(cases, cases.end() - 1);
        return true;
    }
    return !cases.empty() && ChangeValue(cases.front().mDo.mValue);
}

// One edit of a read Rule File: which file and District Kind, what it changes, and how.
struct RuleEdit {
    std::size_t mFile = 0;
    std::size_t mKind = 0;
    std::string mName;
    std::function<bool(DistrictKind&)> mChange;
};

// An edit for each key, rule and choice of [kind.buildings] of each District Kind of `files`, and
// for `tower_top` of the church.
std::vector<RuleEdit> EditsOf(const std::vector<RuleFile>& files) {
    std::vector<RuleEdit> edits;
    for (std::size_t f = 0; f < files.size(); ++f) {
        for (std::size_t k = 0; k < files[f].mDistrictKinds.size(); ++k) {
            const DistrictKind& kind = files[f].mDistrictKinds[k];
            const auto add = [&](std::string name, std::function<bool(DistrictKind&)> change) {
                edits.push_back({.mFile = f,
                                 .mKind = k,
                                 .mName = std::format("{} {}", kind.mName, name),
                                 .mChange = std::move(change)});
            };
            using Colour = Cases<WordOrShares<std::size_t>> DistrictKind::*;
            for (const auto& [name, key] : std::vector<std::pair<std::string, Colour>>{
                     {"wall_colour", &DistrictKind::mWallColour},
                     {"ground_floor_colour", &DistrictKind::mGroundFloorColour},
                     {"roof_colour", &DistrictKind::mRoofColour},
                     {"upper_roof_colour", &DistrictKind::mUpperRoofColour},
                     {"frame_colour", &DistrictKind::mFrameColour}}) {
                add(name, [key](DistrictKind& changed) { return Change(changed.*key); });
            }
            using Size = Cases<Calculation> DistrictKind::*;
            for (const auto& [name, key] : std::vector<std::pair<std::string, Size>>{
                     {"eaves_overhang", &DistrictKind::mEavesOverhangM},
                     {"plinth_height", &DistrictKind::mPlinthHeightM},
                     {"window_width", &DistrictKind::mWindowWidthM},
                     {"window_height", &DistrictKind::mWindowHeightM},
                     {"window_sill", &DistrictKind::mWindowSillM},
                     {"set_back_floor", &DistrictKind::mSetBackFloorM}}) {
                add(name, [key](DistrictKind& changed) { return Change(changed.*key); });
            }
            for (std::size_t r = 0; r < kind.mBuildingsRules.size(); ++r) {
                add(kind.mBuildingsRules[r].mName, [r](DistrictKind& changed) {
                    Cases<Rule>& cases = changed.mBuildingsRules[r].mCases;
                    // A rule with one case changes its cut, else its first case comes last, so
                    // that the rule still ends in the case that always fits.
                    if (cases.size() >= 2) {
                        std::ranges::rotate(cases, cases.begin() + 1);
                        return true;
                    }
                    return !cases.empty() && ChangeValue(cases.front().mDo.mValue);
                });
            }
            for (std::size_t c = 0; c < kind.mChoices.size(); ++c) {
                add(kind.mChoices[c].mName,
                    [c](DistrictKind& changed) { return Change(changed.mChoices[c].mFrom); });
            }
            add("tower_top", [](DistrictKind& changed) {
                const auto church =
                    std::ranges::find(changed.mAmenities, CityGrammar::Detail::AmenityKind::Church,
                                      &CityGrammar::Detail::AmenityDefinition::mKind);
                if (church == changed.mAmenities.end()) {
                    return false;
                }
                if (church->mTowerTop.empty()) {
                    church->mTowerTop.push_back(
                        {.mDo = {.mValue = WordOrShares<TowerTop>(TowerTop::Onion)}});
                    return true;
                }
                return Change(church->mTowerTop);
            });
        }
    }
    return edits;
}

// A Settlement with the Layout of `settlement` and the Rule Files `files`.
Settlement WithFiles(const Settlement& settlement, std::vector<RuleFile> files) {
    SettlementOrigin origin = SettlementAccess::OriginOf(settlement);
    origin.mRuleFiles = std::move(files);
    return SettlementAccess::Make(Layout(SettlementAccess::LayoutOf(settlement)),
                                  std::move(origin));
}

// The Settlements whose Layouts have a District of each District Kind of the Rule Files that ship,
// and of the copies of the tenements, all small.
const std::vector<std::shared_ptr<const Settlement>>& KindsSettlements() {
    static const std::vector<std::shared_ptr<const Settlement>> sMade = [] {
        const auto phase = [](std::string_view era, std::int64_t mainBuildings,
                              std::string_view kind) {
            return PhaseSettings{.mEra = std::string(era),
                                 .mMainBuildings = mainBuildings,
                                 .mDistrictKind = std::string(kind)};
        };
        std::vector<std::shared_ptr<const Settlement>> made = {ThreeEras()};
        for (const std::vector<PhaseSettings>& phases : std::vector<std::vector<PhaseSettings>>{
                 {phase("Pre-industrial", 80, "grown_town"), phase("Gründerzeit", 30, "rows"),
                  phase("Gründerzeit", 30, "villas"), phase("Contemporary", 30, "apartments"),
                  phase("Contemporary", 30, "inner_city")},
                 {phase("Pre-industrial", 80, "planned_town")},
                 {phase("Pre-industrial", 30, "green_village")}}) {
            made.push_back(SettlementOf({.mSeed = 3, .mPhases = phases}, BaseTexts()));
        }
        return made;
    }();
    return sMade;
}

// What happened to the edits of one Rule File.
struct EditCounts {
    // The edits of District Kinds that the Settlement has.
    std::size_t mSeen = 0;
    // Those that changed something, and whose buildings could still be made.
    std::size_t mApplied = 0;
    // Those of them that changed the look of a District.
    std::size_t mVisible = 0;
};

// Goes through the edits of Rule File `file` in `settlement`, one after the other, each with the
// result of the one before as `last`, and checks each against the result from scratch.
EditCounts CheckEveryEdit(const Settlement& settlement, std::size_t file) {
    EditCounts counts;
    std::vector<RuleFile> files = SettlementAccess::OriginOf(settlement).mRuleFiles;
    const Layout& layout = SettlementAccess::LayoutOf(settlement);
    BuildingsOfSettlement last = BuildingsOf(settlement, GlbDetail::Simpler, &Pool());
    for (const RuleEdit& edit : EditsOf(files)) {
        const DistrictKind& kind = files[edit.mFile].mDistrictKinds[edit.mKind];
        const Districts ofKind = DistrictsOf(layout, files[edit.mFile].mEra, {kind.mName});
        if (edit.mFile != file || ofKind.empty()) {
            continue;
        }
        SCOPED_TRACE(edit.mName);
        ++counts.mSeen;
        std::vector<RuleFile> changed = files;
        if (!edit.mChange(changed[edit.mFile].mDistrictKinds[edit.mKind])) {
            continue;
        }
        const Settlement edited = WithFiles(settlement, changed);
        const Result<BuildingsOfSettlement> scratch =
            MakeBuildings(edited, GlbDetail::Simpler, &Pool(), nullptr);
        const Result<BuildingsOfSettlement> made =
            MakeBuildings(edited, GlbDetail::Simpler, &Pool(), nullptr, &last);
        if (!scratch.has_value()) {
            // An edit that makes a building impossible fails as from scratch, and is undone.
            EXPECT_FALSE(made.has_value());
            EXPECT_EQ(made.has_value() ? "" : made.error().mMessage, scratch.error().mMessage);
            continue;
        }
        ++counts.mApplied;
        EXPECT_TRUE(made.has_value());
        if (!made.has_value()) {
            continue;
        }
        EXPECT_EQ(DifferenceFromScratch(*made, *scratch, last), "");
        EXPECT_EQ(MadeAgain(*made, last), ofKind);
        counts.mVisible += ChangedOf(*made).empty() ? 0U : 1U;
        files = std::move(changed);
        last = std::move(made).value();
    }
    return counts;
}

void CheckEveryEditOfFile(std::size_t file) {
    EditCounts counts;
    for (const std::shared_ptr<const Settlement>& settlement : KindsSettlements()) {
        ASSERT_NE(settlement, nullptr);
        const EditCounts one = CheckEveryEdit(*settlement, file);
        counts.mSeen += one.mSeen;
        counts.mApplied += one.mApplied;
        counts.mVisible += one.mVisible;
    }
    // Only some can't be changed this way, such as a rule that is a single Shape, or a key that the
    // District Kind leaves out; and many of the others show, though some rules are only for
    // Amenities that these small Settlements lack.
    EXPECT_GT(counts.mSeen, 30U);
    EXPECT_GT(counts.mApplied * 3, counts.mSeen * 2);
    EXPECT_GT(counts.mVisible * 3, counts.mApplied);
}

TEST(MakeBuildingsAfterAnEdit, GivesTheResultFromScratchAfterEachEditOfThePreIndustrialRules) {
    CheckEveryEditOfFile(0);
}

TEST(MakeBuildingsAfterAnEdit, GivesTheResultFromScratchAfterEachEditOfTheGruenderzeitRules) {
    CheckEveryEditOfFile(1);
}

TEST(MakeBuildingsAfterAnEdit, GivesTheResultFromScratchAfterEachEditOfTheContemporaryRules) {
    CheckEveryEditOfFile(2);
}

TEST(MakeBuildingsAfterAnEdit, GivesTheResultFromScratchAfter30RandomEditsSomeOfThemStopped) {
    const std::shared_ptr<const Settlement>& settlement = ThreeEras();
    ASSERT_NE(settlement, nullptr);
    std::vector<RuleFile> files = SettlementAccess::OriginOf(*settlement).mRuleFiles;
    const std::vector<RuleEdit> edits = EditsOf(files);
    GlbDetail detail = GlbDetail::Simpler;
    BuildingsOfSettlement last = BuildingsOf(*settlement, detail, &Pool());
    std::size_t stopped = 0;
    std::size_t finished = 0;
    for (std::uint64_t step = 0; step < 30; ++step) {
        const auto roll = [step](std::uint64_t what, std::uint64_t count) {
            return CityGrammar::Detail::Hash(385, CityGrammar::Detail::StreamId::Chance, step,
                                             what) %
                   count;
        };
        std::vector<RuleFile> changed = files;
        std::string name;
        switch (roll(0, 6)) {
        case 0: {
            // A Slider, to a value it may have.
            RuleFile& file = changed[roll(1, changed.size())];
            if (!file.mSliders.empty()) {
                CityGrammar::Detail::SliderDefinition& slider =
                    file.mSliders[roll(2, file.mSliders.size())];
                slider.mValue = slider.mMin + (static_cast<double>(roll(3, 5)) *
                                               (slider.mMax - slider.mMin) / 4.0);
                name = std::format("Slider {} at {}", slider.mName, slider.mValue);
            }
            break;
        }
        case 1:
            detail = roll(1, 2) == 0 ? GlbDetail::Simpler : GlbDetail::Full;
            name = std::format("detail {}", static_cast<int>(detail));
            break;
        default: {
            const RuleEdit& edit = edits[roll(1, edits.size())];
            static_cast<void>(edit.mChange(changed[edit.mFile].mDistrictKinds[edit.mKind]));
            name = edit.mName;
            break;
        }
        }
        SCOPED_TRACE(std::format("step {}: {}", step, name));
        const Settlement edited = WithFiles(*settlement, changed);
        const Result<BuildingsOfSettlement> scratch =
            MakeBuildings(edited, detail, &Pool(), nullptr);
        if (!scratch.has_value()) {
            // An edit that makes a building impossible fails as from scratch, and is undone.
            const Result<BuildingsOfSettlement> made =
                MakeBuildings(edited, detail, &Pool(), nullptr, &last);
            EXPECT_FALSE(made.has_value());
            continue;
        }
        // Counts the tasks of the whole work, which it checks as any other.
        std::atomic<bool> never = false;
        StoppingExecutor counting(never, static_cast<std::size_t>(-1), &Pool());
        const Result<BuildingsOfSettlement> made =
            MakeBuildings(edited, detail, &counting, nullptr, &last);
        ASSERT_TRUE(made.has_value()) << made.error().mMessage;
        EXPECT_EQ(DifferenceFromScratch(*made, *scratch, last), "");
        // Half of the edits is stopped at one of those tasks, in the hashes of what the buildings
        // are made from, in making them or in comparing them, and the host keeps its last finished
        // result, while the Rule Files go on as edited.
        files = std::move(changed);
        if (roll(4, 2) == 0) {
            std::atomic<bool> stop = false;
            StoppingExecutor executor(stop, roll(5, counting.Tasks()), &Pool());
            const Result<BuildingsOfSettlement> cut =
                MakeBuildings(edited, detail, &executor, nullptr, &last, {}, &stop);
            ASSERT_FALSE(cut.has_value());
            EXPECT_EQ(cut.error().mCode, ErrorCode::Stopped);
            ++stopped;
            continue;
        }
        ++finished;
        last = std::move(made).value();
    }
    EXPECT_GE(stopped, 5U);
    EXPECT_GE(finished, 10U);
}

} // namespace
