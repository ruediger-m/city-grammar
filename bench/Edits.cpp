#include "Edits.hpp"

#include <CityGrammar/Result.hpp>
#include <CityGrammar/RuleFiles.hpp>
#include <CityGrammar/SettlementSettings.hpp>
#include <CityGrammar/Sliders.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace CityGrammar::Bench {

namespace {

// What EditKind::Nothing puts at the top of the Rule File.
constexpr std::string_view kNothingComment =
    "# An edit of city-grammar-bench, which changes nothing else.\n";

// Where EditKind::Buildings looks for the colour of the walls of the tenements, and what it puts in
// its place: the case without a condition, which most walls take.
constexpr std::string_view kTenementBuildings = "\n[tenements.buildings]\n";
constexpr std::string_view kWallColour = "\nwall_colour = [\n";
constexpr std::string_view kWallColourBefore = "25%: ochre";
constexpr std::string_view kWallColourAfter = "25%: white";

Unexpected NothingToChange(std::string message) {
    return Unexpected(Error{.mCode = ErrorCode::OutOfRange,
                            .mMessage = std::move(message) +
                                        ": a Rule File has changed, and the edit has to follow"});
}

// The text of the Rule File of the Gründerzeit in `from`, or null without one.
std::string* GruenderzeitText(MadeFrom& from) {
    for (std::string& text : from.mRuleFiles) {
        const Result<RuleFileContents> contents = DescribeRuleFile(text);
        if (contents && contents.value().mEra == kGruenderzeit) {
            return &text;
        }
    }
    return nullptr;
}

// `text` with the Slider `name` one step up.
Result<std::string> SliderUp(const std::string& text, std::string_view name) {
    Result<RuleFileContents> contents = DescribeRuleFile(text);
    if (!contents) {
        return Unexpected(std::move(contents).error());
    }
    const auto& sliders = contents.value().mSliders;
    const auto slider = std::ranges::find(sliders, name, &RuleFileSlider::mName);
    if (slider == sliders.end()) {
        return NothingToChange("The Rule File of the Gründerzeit has no Slider " +
                               std::string(name));
    }
    Result<std::string> moved = MoveSlider(text, name, slider->mValue + slider->mStep);
    if (moved && moved.value() == text) {
        return NothingToChange("The Slider " + std::string(name) +
                               " of the Gründerzeit is at its most already");
    }
    return moved;
}

// The part of `text` from the first `start` up to the first `end` after it, or up to its end
// without one. Empty when `text` has no `start`.
std::string_view Between(std::string_view text, std::string_view start, std::string_view end) {
    const std::size_t from = text.find(start);
    if (from == std::string_view::npos) {
        return {};
    }
    const std::size_t to = text.find(end, from + start.size());
    return text.substr(from, to == std::string_view::npos ? std::string_view::npos : to - from);
}

// `text` with another colour for the walls of the tenements.
Result<std::string> AnotherWallColour(const std::string& text) {
    const std::string_view section = Between(text, kTenementBuildings, "\n[");
    const std::string_view cases = Between(section, kWallColour, "\n]");
    const std::size_t colour = cases.find(kWallColourBefore);
    if (colour == std::string_view::npos) {
        return NothingToChange("The Rule File of the Gründerzeit has no \"" +
                               std::string(kWallColourBefore) +
                               "\" in the wall_colour of [tenements.buildings]");
    }
    std::string edited = text;
    edited.replace(static_cast<std::size_t>(cases.data() - text.data()) + colour,
                   kWallColourBefore.size(), kWallColourAfter);
    return edited;
}

// `from` with its Rule File of the Gründerzeit changed by `edit(text)`, or the error of `edit`.
template <class EditFunction>
Result<MadeFrom> EditGruenderzeit(MadeFrom from, const EditFunction& edit) {
    std::string* const text = GruenderzeitText(from);
    if (text == nullptr) {
        return NothingToChange("No Rule File is of the Gründerzeit");
    }
    Result<std::string> changed = edit(*text);
    if (!changed) {
        return Unexpected(std::move(changed).error());
    }
    *text = std::move(changed).value();
    return from;
}

// `from` with kEditMainBuildings more Main Buildings in its first Phase, or else in its last.
Result<MadeFrom> MoreMainBuildings(MadeFrom from, bool first) {
    if (from.mSettings.mPhases.empty()) {
        return NothingToChange("The Settlement has no Phase");
    }
    PhaseSettings& phase = first ? from.mSettings.mPhases.front() : from.mSettings.mPhases.back();
    phase.mMainBuildings += kEditMainBuildings;
    return from;
}

} // namespace

SettlementSettings SettingsOf(const BenchSettlement& settlement, std::uint64_t seed) {
    SettlementSettings settings{.mSeed = seed};
    for (const BenchPhase& phase : settlement.mPhases) {
        settings.mPhases.push_back(PhaseSettings{
            .mEra = std::string(phase.mEra),
            .mMainBuildings = phase.mMainBuildings,
            .mDistrictKind = phase.mDistrictKind.empty()
                                 ? std::nullopt
                                 : std::optional<std::string>(std::string(phase.mDistrictKind)),
            .mRank = phase.mRank});
    }
    return settings;
}

std::vector<std::string_view> TextsOf(const MadeFrom& from) {
    return {from.mRuleFiles.begin(), from.mRuleFiles.end()};
}

MadeFrom MadeFromOf(const BenchSettlement& settlement, std::uint64_t seed) {
    MadeFrom from{.mSettings = SettingsOf(settlement, seed)};
    for (const BuiltInRuleFile& file : BuiltInRuleFiles()) {
        from.mRuleFiles.emplace_back(file.mText);
    }
    return from;
}

Result<MadeFrom> ApplyEdit(EditKind kind, const MadeFrom& from) {
    switch (kind) {
    case EditKind::Nothing:
        return EditGruenderzeit(from, [](const std::string& text) -> Result<std::string> {
            return std::string(kNothingComment) + text;
        });
    case EditKind::Seed: {
        MadeFrom edited = from;
        ++edited.mSettings.mSeed;
        return edited;
    }
    case EditKind::FirstPhase:
        return MoreMainBuildings(from, true);
    case EditKind::LastPhase:
        return MoreMainBuildings(from, false);
    case EditKind::Streets:
        return EditGruenderzeit(
            from, [](const std::string& text) { return SliderUp(text, "tenement_block"); });
    case EditKind::Lots:
        return EditGruenderzeit(
            from, [](const std::string& text) { return SliderUp(text, "tenement_width"); });
    case EditKind::Placement:
        return EditGruenderzeit(
            from, [](const std::string& text) { return SliderUp(text, "rear_share"); });
    case EditKind::Buildings:
        return EditGruenderzeit(from, AnotherWallColour);
    }
    return NothingToChange("The edit is none of EditKind");
}

} // namespace CityGrammar::Bench
