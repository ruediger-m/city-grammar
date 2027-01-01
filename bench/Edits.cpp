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

// `text` with another colour for the walls of the tenements.
Result<std::string> AnotherWallColour(const std::string& text) {
    const std::size_t section = text.find(kTenementBuildings);
    const std::size_t sectionEnd = section == std::string::npos
                                       ? std::string::npos
                                       : text.find("\n[", section + kTenementBuildings.size());
    const std::size_t list = section == std::string::npos
                                 ? std::string::npos
                                 : text.find(kWallColour, section + kTenementBuildings.size());
    const std::size_t listEnd =
        list == std::string::npos ? std::string::npos : text.find("\n]", list + kWallColour.size());
    const std::size_t colour =
        list == std::string::npos ? std::string::npos : text.find(kWallColourBefore, list);
    if (colour == std::string::npos || colour > listEnd || listEnd > sectionEnd) {
        return NothingToChange("The Rule File of the Gründerzeit has no \"" +
                               std::string(kWallColourBefore) +
                               "\" in the wall_colour of [tenements.buildings]");
    }
    std::string edited = text;
    edited.replace(colour, kWallColourBefore.size(), kWallColourAfter);
    return edited;
}

// The text of the Rule File of the Gründerzeit `text` with the edit `kind`, one that changes it.
Result<std::string> EditedText(EditKind kind, const std::string& text) {
    switch (kind) {
    case EditKind::Nothing:
        return std::string(kNothingComment) + text;
    case EditKind::Streets:
        return SliderUp(text, "tenement_block");
    case EditKind::Lots:
        return SliderUp(text, "tenement_width");
    case EditKind::Placement:
        return SliderUp(text, "rear_share");
    case EditKind::Buildings:
        return AnotherWallColour(text);
    case EditKind::Seed:
    case EditKind::FirstPhase:
    case EditKind::LastPhase:
        break;
    }
    return NothingToChange("The edit changes no Rule File");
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

MadeFrom MadeFromOf(const BenchSettlement& settlement, std::uint64_t seed) {
    MadeFrom from{.mSettings = SettingsOf(settlement, seed)};
    for (const BuiltInRuleFile& file : BuiltInRuleFiles()) {
        from.mRuleFiles.emplace_back(file.mText);
    }
    return from;
}

Result<MadeFrom> ApplyEdit(EditKind kind, const MadeFrom& from) {
    MadeFrom edited = from;
    if (kind == EditKind::Seed) {
        ++edited.mSettings.mSeed;
        return edited;
    }
    if (kind == EditKind::FirstPhase || kind == EditKind::LastPhase) {
        if (edited.mSettings.mPhases.empty()) {
            return NothingToChange("The Settlement has no Phase");
        }
        PhaseSettings& phase = kind == EditKind::FirstPhase ? edited.mSettings.mPhases.front()
                                                            : edited.mSettings.mPhases.back();
        phase.mMainBuildings += kEditMainBuildings;
        return edited;
    }

    std::string* const text = GruenderzeitText(edited);
    if (text == nullptr) {
        return NothingToChange("No Rule File is of the Gründerzeit");
    }
    Result<std::string> changed = EditedText(kind, *text);
    if (!changed) {
        return Unexpected(std::move(changed).error());
    }
    *text = std::move(changed).value();
    return edited;
}

} // namespace CityGrammar::Bench
