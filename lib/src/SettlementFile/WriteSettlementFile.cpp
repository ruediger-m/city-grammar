#include "Rules/Facts.hpp"
#include "Rules/Utf8.hpp"
#include "SettlementFile/CompassSides.hpp"
#include "SettlementFile/SettlementFileText.hpp"
#include "SettlementFile/Version.hpp"

#include <CityGrammar/Result.hpp>
#include <CityGrammar/RuleFiles.hpp>
#include <CityGrammar/SettlementFile.hpp>
#include <CityGrammar/SettlementSettings.hpp>

#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <format>
#include <limits>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

namespace CityGrammar::Detail {

namespace {

Error OutOfRange(std::string keyPath, std::string message) {
    return Error{.mCode = ErrorCode::OutOfRange,
                 .mMessage = std::move(message),
                 .mKeyPath = std::move(keyPath)};
}

// Whether TOML lets the character stand as it is in a string: not one of the control characters,
// which only an escape can write. A tab may stand as it is in every string, and a line feed in one
// of several lines.
bool StandsAsItIs(char32_t character, bool lineFeedAllowed) {
    constexpr char32_t kSpace = 0x20;
    constexpr char32_t kDelete = 0x7F;
    if (character == U'\n') {
        return lineFeedAllowed;
    }
    return character == U'\t' || (character >= kSpace && character != kDelete);
}

// Whether `text` stands between ''' as it is: TOML keeps everything between them, but can't hold
// ''' itself, a ' right before the closing ''', or a control character. A carriage return is one,
// because TOML may turn a carriage return and line feed into a line feed.
bool FitsLiteral(std::string_view text) {
    return text.find("'''") == std::string_view::npos && !text.ends_with('\'') &&
           std::ranges::all_of(DecodeUtf8(text).mCodePoints,
                               [](char32_t character) { return StandsAsItIs(character, true); });
}

// A TOML string with escapes, of one line between " or of several between """. Every \ is
// escaped, and so is each control character but the tab and, between """, the line feed. Between
// """, a " is escaped when another follows it or it is the last character, so that no three stand
// in a row and none runs into the closing three.
std::string Escaped(std::string_view text, bool severalLines) {
    const CodePoints characters = DecodeUtf8(text);
    std::string escaped;
    const std::size_t count = characters.mCodePoints.size();
    for (std::size_t i = 0; i < count; ++i) {
        const char32_t character = characters.mCodePoints[i];
        if (character == U'\\') {
            escaped += "\\\\";
        } else if (character == U'"') {
            const bool escape =
                !severalLines || i + 1 == count || characters.mCodePoints[i + 1] == U'"';
            escaped += escape ? "\\\"" : "\"";
        } else if (character == U'\r') {
            escaped += "\\r";
        } else if (StandsAsItIs(character, severalLines)) {
            const std::size_t start = characters.mByteOffsets[i];
            escaped += text.substr(start, characters.mByteOffsets[i + 1] - start);
        } else if (character == U'\n') {
            escaped += "\\n";
        } else {
            escaped += std::format("\\u{:04X}", static_cast<std::uint32_t>(character));
        }
    }
    return severalLines ? std::format("\"\"\"\n{}\"\"\"", escaped) : std::format("\"{}\"", escaped);
}

// A text of one line, such as the name of an Era, as a TOML string.
std::string Quoted(std::string_view text) {
    return Escaped(text, false);
}

// The text of a Rule File as a TOML string, on lines of its own. The line feed right after the
// opening quotes is not part of the text.
std::string RuleFileString(std::string_view text) {
    return FitsLiteral(text) ? std::format("'''\n{}'''", text) : Escaped(text, true);
}

// The mistake of a text that isn't valid UTF-8, or none.
std::optional<Error> CheckUtf8(std::string_view text, const std::string& keyPath) {
    if (DecodeUtf8(text).mValid) {
        return std::nullopt;
    }
    return OutOfRange(keyPath, std::format("`{}` is not valid UTF-8", keyPath));
}

// The mistake of a distance or width that isn't a finite number, or none.
std::optional<Error> CheckFinite(const std::optional<double>& value, std::string_view keyPath) {
    if (!value.has_value() || std::isfinite(*value)) {
        return std::nullopt;
    }
    return OutOfRange(std::string(keyPath),
                      std::format("`{}` is {}, which a Settlement File can't hold: it must be a "
                                  "finite number",
                                  keyPath, *value));
}

// The mistake of a river or railway that can't be written, or none.
std::optional<Error> CheckLines(const SettlementSettings& settings) {
    if (settings.mRiver.has_value()) {
        if (std::optional<Error> error =
                CheckFinite(settings.mRiver->mDistanceM, "river.distance")) {
            return error;
        }
        if (std::optional<Error> error = CheckFinite(settings.mRiver->mWidthM, "river.width")) {
            return error;
        }
    }
    if (settings.mRailway.has_value()) {
        return CheckFinite(settings.mRailway->mDistanceM, "railway.distance");
    }
    return std::nullopt;
}

// A finite number as TOML: the shortest text that reads back as the same number, without the
// language settings of the system, such as `280` or `45.5`. A whole number with more digits than
// a double holds exactly is written with an exponent, so that it never runs beyond TOML's whole
// numbers, and -0 as `-0.0`, which TOML doesn't read as 0.
std::string NumberText(double value) {
    constexpr double kExactWholeNumbers = 9'007'199'254'740'992.0;
    if (value == 0.0 && std::signbit(value)) {
        return "-0.0";
    }
    std::array<char, 32> characters{};
    char* const first = characters.data();
    char* const last = first + characters.size();
    const std::to_chars_result result =
        std::abs(value) >= kExactWholeNumbers
            ? std::to_chars(first, last, value, std::chars_format::scientific)
            : std::to_chars(first, last, value);
    return {characters.data(), result.ptr};
}

// The table `[name]` of a line, with each value that is set, after a blank line.
std::string LineTable(std::string_view name, const std::optional<CompassSide>& side,
                      const std::optional<double>& distanceM, const std::optional<double>& widthM) {
    std::string text = std::format("\n[{}]\n", name);
    if (side.has_value()) {
        text += std::format("side = {}\n", Quoted(CompassSideWord(*side)));
    }
    if (distanceM.has_value()) {
        text += std::format("distance = {}\n", NumberText(*distanceM));
    }
    if (widthM.has_value()) {
        text += std::format("width = {}\n", NumberText(*widthM));
    }
    return text;
}

// The first mistake that keeps `file` from being written, or none.
std::optional<Error> CheckFile(const SettlementFile& file) {
    const SettlementSettings& settings = file.mSettings;
    constexpr auto kLargestSeed =
        static_cast<std::uint64_t>(std::numeric_limits<std::int64_t>::max());
    if (settings.mSeed > kLargestSeed) {
        return OutOfRange("seed", std::format("the seed {} is above {}, the largest whole number "
                                              "that TOML holds",
                                              settings.mSeed, kLargestSeed));
    }
    if (settings.mPhases.empty()) {
        return OutOfRange("phases", "a Settlement needs at least one Phase");
    }
    if (std::optional<Error> error = CheckLines(settings)) {
        return error;
    }
    for (std::size_t i = 0; i < settings.mPhases.size(); ++i) {
        const PhaseSettings& phase = settings.mPhases[i];
        if (std::optional<Error> error = CheckUtf8(phase.mEra, std::format("phases[{}].era", i))) {
            return error;
        }
        if (phase.mDistrictKind.has_value()) {
            if (std::optional<Error> error =
                    CheckUtf8(*phase.mDistrictKind, std::format("phases[{}].district_kind", i))) {
                return error;
            }
        }
    }
    for (std::size_t i = 0; i < file.mRuleFiles.size(); ++i) {
        const RuleFileText& ruleFile = file.mRuleFiles[i];
        const std::string era = std::format("rule_files[{}].era", i);
        if (std::optional<Error> error = CheckUtf8(ruleFile.mEra, era)) {
            return error;
        }
        if (std::optional<Error> error =
                CheckUtf8(ruleFile.mText, std::format("rule_files[{}].text", i))) {
            return error;
        }
        for (std::size_t before = 0; before < i; ++before) {
            if (file.mRuleFiles[before].mEra == ruleFile.mEra) {
                return OutOfRange(era, std::format("the Era `{}` has two Rule Files, "
                                                   "rule_files[{}] and rule_files[{}]",
                                                   ruleFile.mEra, before, i));
            }
        }
    }
    return std::nullopt;
}

// Whether the text is that of the built-in Rule File for its Era, byte for byte.
bool IsBuiltIn(const RuleFileText& ruleFile) {
    return std::ranges::any_of(BuiltInRuleFiles(), [&ruleFile](const BuiltInRuleFile& builtIn) {
        return builtIn.mEra == ruleFile.mEra && builtIn.mText == ruleFile.mText;
    });
}

} // namespace

Result<std::string> WriteSettlementFile(const SettlementFile& file, Version thisVersion) noexcept {
    if (std::optional<Error> error = CheckFile(file)) {
        return Unexpected(std::move(*error));
    }
    const SettlementSettings& settings = file.mSettings;
    std::string text =
        std::format("format = {}\nmade_with = {}\nseed = {}\nborough = {}\n"
                    "region = {}\n",
                    kSettlementFileFormat, Quoted(VersionText(thisVersion)), settings.mSeed,
                    settings.mBorough ? "true" : "false", Quoted(RegionWord(settings.mRegion)));
    if (settings.mRiver.has_value()) {
        text += LineTable("river", settings.mRiver->mSide, settings.mRiver->mDistanceM,
                          settings.mRiver->mWidthM);
    }
    if (settings.mRailway.has_value()) {
        text += LineTable("railway", settings.mRailway->mSide, settings.mRailway->mDistanceM,
                          std::nullopt);
    }
    for (const PhaseSettings& phase : settings.mPhases) {
        text += std::format("\n[[phases]]\nera = {}\nmain_buildings = {}\n", Quoted(phase.mEra),
                            phase.mMainBuildings);
        if (phase.mDistrictKind.has_value()) {
            text += std::format("district_kind = {}\n", Quoted(*phase.mDistrictKind));
        }
        if (phase.mRank.has_value()) {
            text += std::format("rank = {}\n", Quoted(RankWord(*phase.mRank)));
        }
    }
    for (const RuleFileText& ruleFile : file.mRuleFiles) {
        if (IsBuiltIn(ruleFile)) {
            continue;
        }
        text += std::format("\n[[rule_files]]\nera = {}\ntext = {}\n", Quoted(ruleFile.mEra),
                            RuleFileString(ruleFile.mText));
    }
    return text;
}

} // namespace CityGrammar::Detail
