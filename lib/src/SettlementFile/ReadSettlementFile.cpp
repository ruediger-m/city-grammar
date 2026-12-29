#include "Rules/Facts.hpp"
#include "Rules/Suggestion.hpp"
#include "Rules/TomlInput.hpp"
#include "SettlementFile/SettlementFileText.hpp"
#include "SettlementFile/Version.hpp"

#include <CityGrammar/Result.hpp>
#include <CityGrammar/SettlementFile.hpp>
#include <CityGrammar/SettlementSettings.hpp>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <format>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

// lib/CMakeLists.txt sets how toml++ is compiled here, as in every file that includes it: without
// exceptions (ADR 0002).
#include <toml++/toml.hpp>

namespace CityGrammar::Detail {

namespace {

constexpr std::array<std::string_view, 7> kTopKeys = {"format", "made_with", "seed",      "borough",
                                                      "region", "phases",    "rule_files"};
constexpr std::array<std::string_view, 4> kPhaseKeys = {"era", "main_buildings", "district_kind",
                                                        "rank"};
constexpr std::array<std::string_view, 2> kRuleFileKeys = {"era", "text"};

constexpr std::array<Region, 2> kRegions = {Region::North, Region::CentreAndSouth};
constexpr std::array<Rank, 4> kRanks = {Rank::Village, Rank::SmallTown, Rank::MiddleSizedTown,
                                        Rank::BigCity};

FilePosition PositionOf(const toml::source_position& position) {
    return ToFilePosition(position.line, position.column);
}

FilePosition PositionOf(const toml::node& node) {
    return PositionOf(node.source().begin);
}

FilePosition PositionOf(const toml::key& key) {
    return PositionOf(key.source().begin);
}

// Where a missing key of the top of the file is reported: the file's start.
constexpr FilePosition kStart = {.mLine = 1, .mColumn = 1};

std::string Join(std::string_view path, std::string_view key) {
    return path.empty() ? std::string(key) : std::format("{}.{}", path, key);
}

std::string Indexed(std::string_view path, std::size_t index) {
    return std::format("{}[{}]", path, index);
}

Error Mistake(FilePosition position, std::string path, std::string message) {
    return Error{.mCode = ErrorCode::SettlementFileInvalid,
                 .mMessage = std::move(message),
                 .mKeyPath = std::move(path),
                 .mLine = position.mLine,
                 .mColumn = position.mColumn};
}

// The first of several mistakes in the file, by line and then column.
class FirstMistake {
public:
    void Add(FilePosition position, std::string path, std::string message) {
        if (!mFirst.has_value() || Before(position, {mFirst->mLine, mFirst->mColumn})) {
            mFirst = Mistake(position, std::move(path), std::move(message));
        }
    }

    [[nodiscard]] const std::optional<Error>& First() const { return mFirst; }

private:
    std::optional<Error> mFirst;
};

// The words for a Region or Rank, in the order of `values`.
template <class T, std::size_t Count, class WordFunction>
std::array<std::string_view, Count> WordsOf(const std::array<T, Count>& values, WordFunction word) {
    std::array<std::string_view, Count> words = {};
    std::ranges::transform(values, words.begin(), word);
    return words;
}

// The words as a message lists them, such as "`north` or `centre_and_south`".
std::string OneOf(std::span<const std::string_view> words) {
    std::string text;
    for (std::size_t index = 0; index < words.size(); ++index) {
        if (index > 0) {
            text += index + 1 == words.size() ? " or " : ", ";
        }
        text += std::format("`{}`", words[index]);
    }
    return text;
}

class FileReader {
public:
    FileReader(const toml::table& root, Version thisVersion)
        : mRoot(root), mThisVersion(thisVersion) {}

    Result<SettlementFile> Read() {
        SettlementFile file;
        // `format` and `made_with` come before everything else: a file from a later version may
        // mean anything.
        if (std::optional<Error> error = ReadTop(file)) {
            return Unexpected(std::move(*error));
        }
        CheckKeys(mRoot, "", kTopKeys);
        ReadSettings(file.mSettings);
        ReadRuleFiles(file.mRuleFiles);
        if (mUnknown.First().has_value() && mMadeWith > mThisVersion) {
            const Error& unknown = *mUnknown.First();
            return Unexpected(Mistake({unknown.mLine, unknown.mColumn}, unknown.mKeyPath,
                                      std::format("{}. {}", unknown.mMessage, TooOld())));
        }
        if (mMistakes.First().has_value()) {
            return Unexpected(*mMistakes.First());
        }
        return file;
    }

private:
    // ---- Mistakes

    void Report(FilePosition position, const std::string& path, std::string message) {
        mMistakes.Add(position, path, std::move(message));
    }

    // A key or word that this version doesn't know, which a later version may.
    void ReportUnknown(FilePosition position, const std::string& path, std::string message) {
        mUnknown.Add(position, path, message);
        Report(position, path, std::move(message));
    }

    void CheckKeys(const toml::table& table, std::string_view path,
                   std::span<const std::string_view> names) {
        for (const auto& [key, node] : table) {
            if (std::ranges::find(names, key.str()) == names.end()) {
                ReportUnknown(PositionOf(key), Join(path, key.str()),
                              WithSuggestion(std::format("no key called `{}`", key.str()),
                                             SuggestName(key.str(), names)));
            }
        }
    }

    // The sentence that says that this version is too old for the file.
    [[nodiscard]] std::string TooOld() const {
        return std::format("The file was made with City Grammar {}, and this version, {}, is too "
                           "old for it.",
                           VersionText(mMadeWith), VersionText(mThisVersion));
    }

    // ---- The top of the file

    // Reads `made_with` into the file and checks `format`. An error when either is missing or
    // broken, or when this version is too old for the file.
    std::optional<Error> ReadTop(SettlementFile& file) {
        FirstMistake mistakes;
        const toml::node* format = mRoot.get("format");
        std::optional<std::int64_t> formatNumber;
        if (format == nullptr) {
            mistakes.Add(kStart, "format", "the file needs `format = 1` at its top");
        } else if (const toml::value<std::int64_t>* number = format->as_integer()) {
            formatNumber = number->get();
            if (*formatNumber < kSettlementFileFormat) {
                mistakes.Add(PositionOf(*format), "format",
                             std::format("there is no format {}. This version reads format {}.",
                                         *formatNumber, kSettlementFileFormat));
            }
        } else {
            mistakes.Add(PositionOf(*format), "format",
                         "`format` must be a whole number, such as 1");
        }
        const toml::node* madeWith = mRoot.get("made_with");
        if (madeWith == nullptr) {
            mistakes.Add(kStart, "made_with",
                         "the file needs `made_with`, the version of City Grammar that made it");
        } else {
            const toml::value<std::string>* text = madeWith->as_string();
            const std::optional<Version> version =
                text != nullptr ? ParseVersion(text->get()) : std::nullopt;
            if (version.has_value()) {
                mMadeWith = *version;
                file.mMadeWith = text->get();
            } else {
                mistakes.Add(PositionOf(*madeWith), "made_with",
                             "`made_with` must be a version of City Grammar, three whole numbers "
                             "with dots in quotes, such as \"1.2.0\"");
            }
        }
        if (mistakes.First().has_value()) {
            return mistakes.First();
        }
        if (mMadeWith.mMajor > mThisVersion.mMajor) {
            return Mistake(PositionOf(*madeWith), "made_with",
                           std::format("This version can't open the file. {}", TooOld()));
        }
        if (formatNumber.has_value() && *formatNumber > kSettlementFileFormat) {
            return Mistake(
                PositionOf(*format), "format",
                std::format("format {} is newer than format {}, which this version reads. {}",
                            *formatNumber, kSettlementFileFormat, TooOld()));
        }
        return std::nullopt;
    }

    // ---- Values

    // The node of a key that the table must have, or null after reporting that it is missing.
    const toml::node* Required(const toml::table& table, std::string_view key,
                               const std::string& path, FilePosition where, std::string_view what) {
        const toml::node* node = table.get(key);
        if (node == nullptr) {
            Report(where, Join(path, key), std::format("{} needs `{}`", what, key));
        }
        return node;
    }

    std::optional<std::string> ReadText(const toml::node& node, const std::string& path,
                                        std::string_view key) {
        if (const toml::value<std::string>* text = node.as_string()) {
            return text->get();
        }
        Report(PositionOf(node), path, std::format("`{}` must be a text in quotes", key));
        return std::nullopt;
    }

    // A word of `words`, as the index of it.
    std::optional<std::size_t> ReadWord(const toml::node& node, const std::string& path,
                                        std::string_view key, std::string_view what,
                                        std::span<const std::string_view> words) {
        const toml::value<std::string>* text = node.as_string();
        if (text == nullptr) {
            Report(PositionOf(node), path, std::format("`{}` must be {}", key, OneOf(words)));
            return std::nullopt;
        }
        const auto found = std::ranges::find(words, text->get());
        if (found == words.end()) {
            ReportUnknown(PositionOf(node), path,
                          WithSuggestion(std::format("no {} called `{}`", what, text->get()),
                                         SuggestName(text->get(), words)));
            return std::nullopt;
        }
        return static_cast<std::size_t>(found - words.begin());
    }

    // The list of tables at the top key `key`, each `[[key]]`, maybe empty, or null after
    // reporting a mistake.
    const toml::array* TablesOf(const toml::node& node, const std::string& key) {
        const toml::array* list = node.as_array();
        if (list != nullptr && (list->empty() || list->is_array_of_tables())) {
            return list;
        }
        Report(PositionOf(node), key,
               std::format("`{}` must be a list of tables, each `[[{}]]`", key, key));
        return nullptr;
    }

    // ---- The settings

    void ReadSettings(SettlementSettings& settings) {
        if (const toml::node* seed = Required(mRoot, "seed", "", kStart, "the file")) {
            const toml::value<std::int64_t>* number = seed->as_integer();
            if (number == nullptr || number->get() < 0) {
                Report(PositionOf(*seed), "seed",
                       "`seed` must be a whole number from 0 to 9223372036854775807");
            } else {
                settings.mSeed = static_cast<std::uint64_t>(number->get());
            }
        }
        if (const toml::node* borough = mRoot.get("borough")) {
            if (const toml::value<bool>* yes = borough->as_boolean()) {
                settings.mBorough = yes->get();
            } else {
                Report(PositionOf(*borough), "borough", "`borough` must be `true` or `false`");
            }
        }
        if (const toml::node* region = mRoot.get("region")) {
            const std::array words = WordsOf(kRegions, RegionWord);
            if (const std::optional<std::size_t> index =
                    ReadWord(*region, "region", "region", "Region", words)) {
                settings.mRegion = kRegions.at(*index);
            }
        }
        const toml::node* phases = mRoot.get("phases");
        if (phases == nullptr) {
            Report(kStart, "phases", "the file needs at least one Phase, each `[[phases]]`");
            return;
        }
        const toml::array* list = TablesOf(*phases, "phases");
        if (list == nullptr) {
            return;
        }
        if (list->empty()) {
            Report(PositionOf(*phases), "phases", "a Settlement needs at least one Phase");
            return;
        }
        // TablesOf has made sure that each is a table.
        std::size_t index = 0;
        for (const toml::node& element : *list) {
            if (const toml::table* table = element.as_table()) {
                settings.mPhases.push_back(ReadPhase(*table, Indexed("phases", index)));
            }
            ++index;
        }
    }

    PhaseSettings ReadPhase(const toml::table& table, const std::string& path) {
        PhaseSettings phase;
        CheckKeys(table, path, kPhaseKeys);
        const FilePosition where = PositionOf(table);
        if (const toml::node* era = Required(table, "era", path, where, "a Phase")) {
            phase.mEra = ReadText(*era, Join(path, "era"), "era").value_or("");
        }
        if (const toml::node* count = Required(table, "main_buildings", path, where, "a Phase")) {
            if (const toml::value<std::int64_t>* number = count->as_integer()) {
                phase.mMainBuildings = number->get();
            } else {
                Report(PositionOf(*count), Join(path, "main_buildings"),
                       "`main_buildings` must be a whole number");
            }
        }
        if (const toml::node* kind = table.get("district_kind")) {
            phase.mDistrictKind = ReadText(*kind, Join(path, "district_kind"), "district_kind");
        }
        if (const toml::node* rank = table.get("rank")) {
            const std::array words = WordsOf(kRanks, RankWord);
            if (const std::optional<std::size_t> index =
                    ReadWord(*rank, Join(path, "rank"), "rank", "Rank", words)) {
                phase.mRank = kRanks.at(*index);
            }
        }
        return phase;
    }

    // ---- The Rule Files

    void ReadRuleFiles(std::vector<RuleFileText>& ruleFiles) {
        const toml::node* node = mRoot.get("rule_files");
        if (node == nullptr) {
            return;
        }
        const toml::array* list = TablesOf(*node, "rule_files");
        if (list == nullptr) {
            return;
        }
        // The index in `list` of each Rule File, to name the first of two for one Era.
        std::vector<std::size_t> indexes;
        // TablesOf has made sure that each is a table.
        for (std::size_t i = 0; i < list->size(); ++i) {
            const toml::table* element = list->get(i)->as_table();
            if (element == nullptr) {
                continue;
            }
            const toml::table& table = *element;
            const std::string path = Indexed("rule_files", i);
            CheckKeys(table, path, kRuleFileKeys);
            const FilePosition where = PositionOf(table);
            const toml::node* era = Required(table, "era", path, where, "a Rule File");
            const toml::node* text = Required(table, "text", path, where, "a Rule File");
            std::optional<std::string> eraText =
                era != nullptr ? ReadText(*era, Join(path, "era"), "era") : std::nullopt;
            std::optional<std::string> ruleFileText =
                text != nullptr ? ReadText(*text, Join(path, "text"), "text") : std::nullopt;
            if (!eraText.has_value() || !ruleFileText.has_value()) {
                continue;
            }
            const auto same = std::ranges::find(ruleFiles, *eraText, &RuleFileText::mEra);
            if (same != ruleFiles.end()) {
                Report(PositionOf(*era), Join(path, "era"),
                       std::format("the Era `{}` has two Rule Files, rule_files[{}] and "
                                   "rule_files[{}]",
                                   *eraText,
                                   indexes.at(static_cast<std::size_t>(same - ruleFiles.begin())),
                                   i));
                continue;
            }
            ruleFiles.push_back({.mEra = std::move(*eraText), .mText = std::move(*ruleFileText)});
            indexes.push_back(i);
        }
    }

    const toml::table& mRoot;
    Version mThisVersion;
    // The version that made the file, once ReadTop has read it.
    Version mMadeWith;
    FirstMistake mMistakes;
    // The first key or word that this version doesn't know, also among mMistakes.
    FirstMistake mUnknown;
};

} // namespace

Result<SettlementFile> ReadSettlementFile(std::string_view text, Version thisVersion) noexcept {
    const TomlInput input = GuardToml(text);
    const toml::parse_result parsed = toml::parse(input.mText);
    std::optional<TomlMistake> parseMistake;
    if (!parsed) {
        const toml::parse_error& error = parsed.error();
        parseMistake = TomlMistake{
            .mPosition = PositionOf(error.source().begin),
            .mMessage = std::format("the file is not valid TOML: {}", error.description())};
    }
    if (std::optional<TomlMistake> mistake = FirstTomlMistake(input, std::move(parseMistake))) {
        return Unexpected(Mistake(mistake->mPosition, "", std::move(mistake->mMessage)));
    }
    return FileReader(parsed.table(), thisVersion).Read();
}

} // namespace CityGrammar::Detail
