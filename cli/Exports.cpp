#include "Exports.hpp"

#include "Files.hpp"
#include "Messages.hpp"
#include "Words.hpp"

#include <CityGrammar/Executor.hpp>
#include <CityGrammar/Export.hpp>
#include <CityGrammar/Log.hpp>
#include <CityGrammar/Plan.hpp>
#include <CityGrammar/Result.hpp>
#include <CityGrammar/Settlement.hpp>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <format>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

namespace CityGrammar::Cli {

namespace {

/// One file that the tool writes: the option that names it and its path.
struct NamedFile {
    std::string_view mOption;
    const std::string* mPath = nullptr;
};

/// The value of `Enum` whose word in `words` is `word`, compared in small letters, or a mistake
/// that names `option`, calls `word` no `what` and lists `words`.
template <class Enum, std::size_t Count>
Result<Enum> EnumOfWord(const std::array<std::string_view, Count>& words, std::string_view word,
                        std::string_view option, std::string_view what, std::string_view whats) {
    const std::string small = InSmallLetters(word);
    const auto found = std::ranges::find_if(
        words, [&](std::string_view known) { return InSmallLetters(known) == small; });
    if (found == words.end()) {
        return SettingsMistake(
            std::format("{} \"{}\": there is no such {}. The {} are {}.", option, word, what, whats,
                        SentenceList(std::vector<std::string>(words.begin(), words.end()))));
    }
    return static_cast<Enum>(found - words.begin());
}

/// The options joined as alternatives, such as "--svg, --png or --map".
std::string Alternatives(std::span<const std::string_view> options) {
    std::string text;
    for (std::size_t i = 0; i < options.size(); ++i) {
        text += i == 0 ? "" : (i + 1 == options.size() ? " or " : ", ");
        text += options[i];
    }
    return text;
}

/// A mistake when `option` is `given` but none of `files` is asked for, which names `option`, what
/// it is for, `purpose`, and the options of `files`; else none.
std::optional<Error> NeedsFile(bool given, std::string_view option,
                               std::span<const NamedFile> files, std::string_view purpose) {
    if (!given ||
        std::ranges::any_of(files, [](const NamedFile& file) { return !file.mPath->empty(); })) {
        return std::nullopt;
    }
    std::vector<std::string_view> names;
    for (const NamedFile& file : files) {
        names.push_back(file.mOption);
    }
    return SettingsMistake(std::format("{} is for {}, but {} is missing.", option, purpose,
                                       Alternatives(names)))
        .error();
}

/// The file at `path` as one path that every other spelling of it gives too, as far as the
/// system can tell before it is written. On Windows, which tells no capitals from small letters
/// in file names, `A.png` and `a.png` give the same path, for the letters A to Z.
std::filesystem::path SamePathOf(const std::string& path) {
    std::error_code error;
    std::filesystem::path same = std::filesystem::weakly_canonical(PathOf(path), error);
    if (error) {
        same = PathOf(path).lexically_normal();
    }
#ifdef _WIN32
    // weakly_canonical keeps the letters of a part that doesn't exist yet as they are spelt.
    std::wstring small = same.native();
    for (wchar_t& letter : small) {
        if (letter >= L'A' && letter <= L'Z') {
            letter = static_cast<wchar_t>(letter - L'A' + L'a');
        }
    }
    same = small;
#endif
    return same;
}

/// Writes `bytes` to the file of `file`.
Result<void> WriteBytes(const NamedFile& file, const std::vector<std::uint8_t>& bytes) {
    // The bytes of a PNG or a GLB file, written as they are.
    const std::string_view text(reinterpret_cast<const char*>(bytes.data()), bytes.size());
    return WriteFile(*file.mPath, file.mOption, text);
}

} // namespace

Result<Exports> ReadExports(const ExportOptions& options, std::string_view save) {
    if (!options.mPlan.empty()) {
        return SettingsMistake(std::format("--plan \"{}\": --plan is gone. Write the Plan with "
                                           "--png for a PNG or --svg for an SVG.",
                                           options.mPlan));
    }
    const NamedFile svg{.mOption = "--svg", .mPath = &options.mSvg};
    const NamedFile png{.mOption = "--png", .mPath = &options.mPng};
    const NamedFile map{.mOption = "--map", .mPath = &options.mMap};
    const NamedFile glb{.mOption = "--glb", .mPath = &options.mGlb};
    const std::array<NamedFile, 3> styled = {svg, png, map};
    const std::array<NamedFile, 2> pictures = {svg, png};
    const std::array<NamedFile, 1> maps = {map};
    const std::array<NamedFile, 1> glbs = {glb};
    for (const std::optional<Error>& mistake :
         {NeedsFile(options.mStyle.has_value(), "--style", styled, "the Plan and the Map"),
          NeedsFile(options.mNoScaleBar, "--no-scale-bar", pictures, "the Plan"),
          NeedsFile(options.mTitle.has_value(), "--title", maps, "the Map"),
          NeedsFile(options.mPaper.has_value(), "--paper", maps, "the Map"),
          NeedsFile(options.mDetail.has_value(), "--detail", glbs, "the GLB file")}) {
        if (mistake) {
            return Unexpected(*mistake);
        }
    }

    Exports exports;
    if (options.mStyle) {
        const Result<PlanStyle> style =
            EnumOfWord<PlanStyle>(kStyleWords, *options.mStyle, "--style", "style", "styles");
        if (!style) {
            return Unexpected(style.error());
        }
        exports.mPlan.mStyle = *style;
        exports.mMap.mStyle = *style;
    }
    exports.mPlan.mScaleBar = !options.mNoScaleBar;
    if (options.mTitle) {
        exports.mMap.mTitle = *options.mTitle;
    }
    if (options.mPaper) {
        const Result<Paper> paper =
            EnumOfWord<Paper>(kPaperWords, *options.mPaper, "--paper", "paper", "papers");
        if (!paper) {
            return Unexpected(paper.error());
        }
        exports.mMap.mPaper = *paper;
    }
    if (options.mDetail) {
        const Result<GlbDetail> detail =
            EnumOfWord<GlbDetail>(kDetailWords, *options.mDetail, "--detail", "detail", "details");
        if (!detail) {
            return Unexpected(detail.error());
        }
        exports.mGlb.mDetail = *detail;
    }

    const std::string saveFile(save);
    const std::array<NamedFile, 5> files = {svg, png, map, glb,
                                            NamedFile{.mOption = "--save", .mPath = &saveFile}};
    for (std::size_t i = 0; i < files.size(); ++i) {
        for (std::size_t j = i + 1; j < files.size(); ++j) {
            if (!files.at(i).mPath->empty() && !files.at(j).mPath->empty() &&
                SamePathOf(*files.at(i).mPath) == SamePathOf(*files.at(j).mPath)) {
                return SettingsMistake(std::format(
                    "{} \"{}\" and {} \"{}\" are the same file, and each file can hold only one "
                    "of them.",
                    files.at(i).mOption, *files.at(i).mPath, files.at(j).mOption,
                    *files.at(j).mPath));
            }
        }
    }
    return exports;
}

Result<void> WriteExports(const ExportOptions& options, const Exports& exports,
                          const Settlement& settlement, Executor& executor, LogSink& logSink) {
    // Each export is made before any is written, so that a mistake leaves no file behind.
    std::vector<std::pair<NamedFile, std::vector<std::uint8_t>>> made;
    const std::vector<OriginValue> originValues = OriginValuesOf(settlement);
    if (!options.mSvg.empty() || !options.mPng.empty()) {
        const Plan plan = MakePlan(settlement, exports.mPlan, &logSink);
        if (!options.mSvg.empty()) {
            Result<std::vector<std::uint8_t>> bytes =
                EncodeSvg(plan, kDefaultPlanSidePx, originValues);
            if (!bytes) {
                return Unexpected(std::move(bytes).error());
            }
            made.emplace_back(NamedFile{.mOption = "--svg", .mPath = &options.mSvg},
                              std::move(bytes).value());
        }
        if (!options.mPng.empty()) {
            Result<std::vector<std::uint8_t>> bytes = EncodePng(
                RasterisePlan(plan, kDefaultPlanSidePx, &executor, &logSink), originValues);
            if (!bytes) {
                return Unexpected(std::move(bytes).error());
            }
            made.emplace_back(NamedFile{.mOption = "--png", .mPath = &options.mPng},
                              std::move(bytes).value());
        }
    }
    if (!options.mMap.empty()) {
        Result<std::vector<std::uint8_t>> bytes = MakeMap(settlement, exports.mMap, &logSink);
        if (!bytes) {
            return Unexpected(std::move(bytes).error());
        }
        made.emplace_back(NamedFile{.mOption = "--map", .mPath = &options.mMap},
                          std::move(bytes).value());
    }
    if (!options.mGlb.empty()) {
        Result<std::vector<std::uint8_t>> bytes =
            MakeGlb(settlement, exports.mGlb, &executor, &logSink);
        if (!bytes) {
            return Unexpected(std::move(bytes).error());
        }
        made.emplace_back(NamedFile{.mOption = "--glb", .mPath = &options.mGlb},
                          std::move(bytes).value());
    }
    for (const auto& [file, bytes] : made) {
        if (Result<void> written = WriteBytes(file, bytes); !written) {
            return written;
        }
    }
    return {};
}

} // namespace CityGrammar::Cli
