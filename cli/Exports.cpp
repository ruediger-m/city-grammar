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
#include <CityGrammar/Surroundings.hpp>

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

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#endif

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

/// The file at `path` as one path that its other spellings, such as `./a.png` for `a.png`, give
/// too, as far as the system can tell before the file is written.
std::filesystem::path PlainPathOf(const std::string& path) {
    std::error_code error;
    std::filesystem::path plain = std::filesystem::weakly_canonical(PathOf(path), error);
    return error ? PathOf(path).lexically_normal() : plain;
}

/// Whether `a` and `b` name the same file. On Windows, which tells no capitals from small letters
/// in file names, `Ä.png` and `ä.png` do.
bool AreSameFile(const std::string& a, const std::string& b) {
    const std::filesystem::path plainA = PlainPathOf(a);
    const std::filesystem::path plainB = PlainPathOf(b);
#ifdef _WIN32
    // weakly_canonical keeps the letters of a part that doesn't exist yet as they are spelt. This
    // comparison is the one that Windows makes for file names, in every language.
    return CompareStringOrdinal(plainA.c_str(), -1, plainB.c_str(), -1, TRUE) == CSTR_EQUAL;
#else
    return plainA == plainB;
#endif
}

/// A mistake when two of `written`, or one of them and one of `read`, are the same file, which
/// names both options and files; else none. Files that aren't asked for don't count, and --save may
/// replace the file of --open, which holds the same Settlement.
std::optional<Error> SharedFile(std::span<const NamedFile> written,
                                std::span<const NamedFile> read) {
    const auto same = [](const NamedFile& a, const NamedFile& b) {
        return !a.mPath->empty() && !b.mPath->empty() && AreSameFile(*a.mPath, *b.mPath);
    };
    for (std::size_t i = 0; i < written.size(); ++i) {
        const NamedFile& file = written[i];
        for (const NamedFile& other : written.subspan(i + 1)) {
            if (same(file, other)) {
                return SettingsMistake(
                           std::format("{} \"{}\" and {} \"{}\" are the same file, and each file "
                                       "can hold only one of them.",
                                       file.mOption, *file.mPath, other.mOption, *other.mPath))
                    .error();
            }
        }
        for (const NamedFile& input : read) {
            if (same(file, input) && !(file.mOption == "--save" && input.mOption == "--open")) {
                return SettingsMistake(
                           std::format("{} \"{}\" would replace the file of {}, \"{}\".",
                                       file.mOption, *file.mPath, input.mOption, *input.mPath))
                    .error();
            }
        }
    }
    return std::nullopt;
}

} // namespace

Result<Exports> ReadExports(const ExportOptions& options, const OtherFiles& others) {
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
    const std::array<NamedFile, 4> all = {svg, png, map, glb};
    for (const std::optional<Error>& mistake :
         {NeedsFile(options.mStyle.has_value(), "--style", styled, "the Plan and the Map"),
          NeedsFile(options.mNoScaleBar, "--no-scale-bar", pictures, "the Plan"),
          NeedsFile(options.mTitle.has_value(), "--title", maps, "the Map"),
          NeedsFile(options.mPaper.has_value(), "--paper", maps, "the Map"),
          NeedsFile(options.mDetail.has_value(), "--detail", glbs, "the GLB file"),
          NeedsFile(options.mNoSurroundings, "--no-surroundings", all,
                    "the Plan, the Map and the GLB file")}) {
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
    exports.mSurroundings = !options.mNoSurroundings;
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

    const std::array<NamedFile, 5> written = {
        svg, png, map, glb, NamedFile{.mOption = "--save", .mPath = &others.mSave}};
    const std::array<NamedFile, 2> read = {
        NamedFile{.mOption = "--open", .mPath = &others.mOpen},
        NamedFile{.mOption = "--rules", .mPath = &others.mRules}};
    if (const std::optional<Error> mistake = SharedFile(written, read)) {
        return Unexpected(*mistake);
    }
    return exports;
}

Result<std::vector<MadeExport>> MakeExports(const ExportOptions& options, const Exports& exports,
                                            const Settlement& settlement, Executor& executor,
                                            LogSink& logSink) {
    std::vector<MadeExport> made;
    const bool anyExport = !options.mSvg.empty() || !options.mPng.empty() ||
                           !options.mMap.empty() || !options.mGlb.empty();
    std::optional<Surroundings> kept;
    if (anyExport && exports.mSurroundings) {
        Result<Surroundings> grown = MakeSurroundings(settlement, &executor, &logSink);
        if (grown) {
            kept = std::move(grown).value();
        } else if (grown.error().mCode == ErrorCode::NotEnoughMemory) {
            return Unexpected(std::move(grown).error());
        } else {
            PrintWarning(std::format("The Surroundings can't be made, so the files are written "
                                     "without them: {}",
                                     grown.error().mMessage));
        }
    }
    const Surroundings* surroundings = kept ? &*kept : nullptr;
    const std::vector<OriginValue> originValues = OriginValuesOf(settlement);
    if (!options.mSvg.empty() || !options.mPng.empty()) {
        const Plan plan = MakePlan(settlement, exports.mPlan, &logSink, {}, nullptr, surroundings);
        if (!options.mSvg.empty()) {
            Result<std::vector<std::uint8_t>> bytes =
                EncodeSvg(plan, kDefaultPlanSidePx, originValues);
            if (!bytes) {
                return Unexpected(std::move(bytes).error());
            }
            made.push_back(
                {.mOption = "--svg", .mPath = options.mSvg, .mBytes = std::move(bytes).value()});
        }
        if (!options.mPng.empty()) {
            Result<std::vector<std::uint8_t>> bytes = EncodePng(
                RasterisePlan(plan, kDefaultPlanSidePx, &executor, &logSink), originValues);
            if (!bytes) {
                return Unexpected(std::move(bytes).error());
            }
            made.push_back(
                {.mOption = "--png", .mPath = options.mPng, .mBytes = std::move(bytes).value()});
        }
    }
    if (!options.mMap.empty()) {
        Result<std::vector<std::uint8_t>> bytes =
            MakeMap(settlement, exports.mMap, &logSink, {}, nullptr, surroundings);
        if (!bytes) {
            return Unexpected(std::move(bytes).error());
        }
        made.push_back(
            {.mOption = "--map", .mPath = options.mMap, .mBytes = std::move(bytes).value()});
    }
    if (!options.mGlb.empty()) {
        Result<std::vector<std::uint8_t>> bytes =
            MakeGlb(settlement, exports.mGlb, &executor, &logSink, {}, nullptr, surroundings);
        if (!bytes) {
            return Unexpected(std::move(bytes).error());
        }
        made.push_back(
            {.mOption = "--glb", .mPath = options.mGlb, .mBytes = std::move(bytes).value()});
    }
    return made;
}

Result<void> WriteExports(std::span<const MadeExport> exports) {
    for (const MadeExport& made : exports) {
        // The bytes of a PNG or a GLB file, written as they are.
        const std::string_view bytes(reinterpret_cast<const char*>(made.mBytes.data()),
                                     made.mBytes.size());
        if (Result<void> written = WriteFile(made.mPath, made.mOption, bytes); !written) {
            return written;
        }
    }
    return {};
}

} // namespace CityGrammar::Cli
