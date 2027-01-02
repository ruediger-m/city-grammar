#pragma once

#include <CityGrammar/Export.hpp>
#include <CityGrammar/Plan.hpp>
#include <CityGrammar/Result.hpp>

#include <array>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

// The files of a Settlement that the command `generate` writes beside its Settlement File: the Plan
// as an SVG and a PNG, the Map and the GLB file, with the Surroundings of a Borough.

namespace CityGrammar {
class Executor;
class LogSink;
class Settlement;
} // namespace CityGrammar

namespace CityGrammar::Cli {

/// The words of the option `--style`, in the order of PlanStyle.
inline constexpr std::array<std::string_view, 3> kStyleWords = {"coloured", "black_plan", "by_era"};

/// The words of the option `--paper`, in the order of Paper.
inline constexpr std::array<std::string_view, 5> kPaperWords = {"A4", "A3", "A2", "A1", "A0"};

/// The words of the option `--detail`, in the order of GlbDetail.
inline constexpr std::array<std::string_view, 3> kDetailWords = {"simpler", "walls_and_roofs",
                                                                 "full"};

/// The exports that `generate` was asked for, as the arguments spell them. A file that is empty
/// isn't asked for, and an option that is none wasn't given.
struct ExportOptions {
    /// The file to write the Plan to as an SVG.
    std::string mSvg;
    /// The file to write the Plan to as a PNG.
    std::string mPng;
    /// The file to write the Map to, as HTML.
    std::string mMap;
    /// The file to write the GLB file to.
    std::string mGlb;
    /// The word of --style: one of kStyleWords.
    std::optional<std::string> mStyle;
    /// Whether --no-scale-bar was given.
    bool mNoScaleBar = false;
    /// The title of the Map, from --title.
    std::optional<std::string> mTitle;
    /// The word of --paper: one of kPaperWords.
    std::optional<std::string> mPaper;
    /// The word of --detail: one of kDetailWords.
    std::optional<std::string> mDetail;
    /// Whether --no-surroundings was given.
    bool mNoSurroundings = false;
    /// The file of the option --plan, which is gone, so that the tool can say what took its place.
    std::string mPlan;
};

/// The other files that `generate` was given, as the arguments spell them, or empty. No export may
/// go into one of them.
struct OtherFiles {
    /// The Settlement File to write, from --save.
    std::string mSave;
    /// The Settlement File to read, from --open.
    std::string mOpen;
    /// The Rule File to read, from --rules.
    std::string mRules;
};

/// What the exports are made with, read from ExportOptions.
struct Exports {
    /// How the Plan of --svg and --png is drawn.
    PlanOptions mPlan = {};
    /// How the Map of --map is laid out.
    MapOptions mMap = {};
    /// How much the GLB file of --glb shows.
    GlbOptions mGlb = {};
    /// Whether the exports show the Surroundings of a Borough.
    bool mSurroundings = true;
};

/// The exports that `options` ask for, read before the Settlement is made, so that a mistake costs
/// none. `others` are the files that `generate` was given beside them.
///
/// Returns ErrorCode::OutOfRange with a message for the option --plan, which names --png and
/// --svg; for an option without the file it belongs to, such as --paper without --map, or
/// --no-surroundings without any of the four exports, which names the missing options; for a style,
/// paper or detail that doesn't exist, which lists those that do; for two files of the exports or
/// --save that are the same; and for one of them that would replace a file that is read, except
/// that --save may replace the file of --open.
[[nodiscard]] Result<Exports> ReadExports(const ExportOptions& options, const OtherFiles& others);

/// An export that is made, but not written yet.
struct MadeExport {
    /// The option that asked for it, such as "--png".
    std::string_view mOption;
    /// The file to write it to.
    std::string mPath;
    /// What to write into the file.
    std::vector<std::uint8_t> mBytes;
};

/// Each export of `settlement` that `options` ask for, made as `exports` say: the SVG, the PNG, the
/// Map and the GLB file in this order. It writes no file. The Plan's pictures have
/// kDefaultPlanSidePx along their longer side, and they, like the Map and the GLB file, hold the
/// origin values of the Settlement. Work runs on `executor`, and the library logs to `logSink`.
///
/// When at least one export is asked for and `exports` want the Surroundings, it makes them once,
/// with MakeSurroundings, and every export shows them; a Settlement that isn't a Borough has none.
/// When they can't be made, it warns on stderr, says why, and makes the exports without them.
///
/// Returns the library's error when an export can't be made, and ErrorCode::NotEnoughMemory when
/// there isn't enough memory for the Surroundings.
[[nodiscard]] Result<std::vector<MadeExport>> MakeExports(const ExportOptions& options,
                                                          const Exports& exports,
                                                          const Settlement& settlement,
                                                          Executor& executor, LogSink& logSink);

/// Writes each of `exports` to its file, in their order. Returns ErrorCode::FileWriteFailed for the
/// first that can't be written, with a message that names its option and its file. Those before it
/// stay.
[[nodiscard]] Result<void> WriteExports(std::span<const MadeExport> exports);

} // namespace CityGrammar::Cli
