#include "Rules/RuleFile.hpp"

#include "Basics/Assert.hpp"
#include "Rules/Colours.hpp"
#include "Rules/Facts.hpp"
#include "Rules/Notation.hpp"
#include "Rules/Suggestion.hpp"
#include "Rules/Tokens.hpp"
#include "Rules/Utf8.hpp"

#include <CityGrammar/Result.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <format>
#include <initializer_list>
#include <limits>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

// lib/CMakeLists.txt sets how toml++ is compiled here: without exceptions (ADR 0002).
#include <toml++/toml.hpp>

namespace CityGrammar::Detail {

namespace {

// ---- Positions, paths and mistakes --------------------------------------------------------------

std::int32_t ToInt32(std::uint64_t value) {
    constexpr auto kLargest = static_cast<std::uint64_t>(std::numeric_limits<std::int32_t>::max());
    return static_cast<std::int32_t>(std::min(value, kLargest));
}

FilePosition PositionOf(const toml::source_position& position) {
    return {.mLine = ToInt32(position.line), .mColumn = ToInt32(position.column)};
}

FilePosition PositionOf(const toml::node& node) {
    return PositionOf(node.source().begin);
}

FilePosition PositionOf(const toml::key& key) {
    return PositionOf(key.source().begin);
}

bool Before(FilePosition first, FilePosition second) {
    return first.mLine < second.mLine ||
           (first.mLine == second.mLine && first.mColumn < second.mColumn);
}

// The position `columns` characters to the right of `position`.
FilePosition MovedRight(FilePosition position, std::int64_t columns) {
    constexpr std::int64_t kLargest = std::numeric_limits<std::int32_t>::max();
    const std::int64_t column = std::clamp(position.mColumn + columns, std::int64_t{1}, kLargest);
    return {.mLine = position.mLine, .mColumn = static_cast<std::int32_t>(column)};
}

std::string Join(std::string_view path, std::string_view key) {
    return path.empty() ? std::string(key) : std::format("{}.{}", path, key);
}

std::string Indexed(std::string_view path, std::size_t index) {
    return std::format("{}[{}]", path, index);
}

// The words as a message lists them, such as "`green`, `join` or `cut`".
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

// The number as the file would write it, such as "12.5".
std::string NumberText(double number) {
    return std::format("{}", number);
}

// A result of shares as the file writes it, such as "brick" or "4".
std::string ResultText(const NumberOrWord& result) {
    if (const std::string* word = std::get_if<std::string>(&result)) {
        return *word;
    }
    const double* number = std::get_if<double>(&result);
    return number != nullptr ? NumberText(*number) : std::string{};
}

// Whether two results of shares are the same. Unlike ==, it can't throw.
bool SameResult(const NumberOrWord& first, const NumberOrWord& second) {
    const std::string* firstWord = std::get_if<std::string>(&first);
    const std::string* secondWord = std::get_if<std::string>(&second);
    if (firstWord != nullptr || secondWord != nullptr) {
        return firstWord != nullptr && secondWord != nullptr && *firstWord == *secondWord;
    }
    const double* firstNumber = std::get_if<double>(&first);
    const double* secondNumber = std::get_if<double>(&second);
    return firstNumber != nullptr && secondNumber != nullptr && *firstNumber == *secondNumber;
}

// A mistake in a Rule File, at `position` and under the key `path`.
Error Mistake(FilePosition position, std::string path, std::string message) {
    return Error{.mCode = ErrorCode::RuleFileInvalid,
                 .mMessage = std::move(message),
                 .mKeyPath = std::move(path),
                 .mLine = position.mLine,
                 .mColumn = position.mColumn};
}

// The mistakes found so far, of which the first in the file wins.
class Mistakes {
public:
    void Add(FilePosition position, std::string path, std::string message) {
        ++mCount;
        if (!mFirst.has_value() || Before(position, {mFirst->mLine, mFirst->mColumn})) {
            mFirst = Mistake(position, std::move(path), std::move(message));
        }
    }

    [[nodiscard]] std::size_t Count() const { return mCount; }

    [[nodiscard]] std::optional<Error> First() const { return mFirst; }

private:
    std::optional<Error> mFirst;
    std::size_t mCount = 0;
};

// Finds where a character of the file stands in its bytes, to tell whether a text stands there as
// it is.
class Lines {
public:
    explicit Lines(std::string_view text) : mText(text) {
        for (std::size_t i = 0; i < text.size(); ++i) {
            if (text[i] == '\n') {
                mStarts.push_back(i + 1);
            }
        }
    }

    // Whether `value`, the text of a TOML string whose opening quote stands at `quote`, stands
    // there as it is: on one line, without escapes and not in triple quotes.
    [[nodiscard]] bool StandsAsItIs(FilePosition quote, std::string_view value) const {
        const std::size_t start = ByteAt(quote);
        if (start == std::string_view::npos) {
            return false;
        }
        const char mark = mText[start];
        if (mark != '"' && mark != '\'') {
            return false;
        }
        const std::string_view rest = mText.substr(start + 1);
        if (rest.size() >= 2 && rest[0] == mark && rest[1] == mark) {
            return false;
        }
        return rest.size() > value.size() && rest.substr(0, value.size()) == value &&
               rest[value.size()] == mark && value.find('\n') == std::string_view::npos;
    }

private:
    // The byte where the character at `position` starts, or npos when the file has none there.
    [[nodiscard]] std::size_t ByteAt(FilePosition position) const {
        if (position.mLine < 1 || static_cast<std::size_t>(position.mLine) > mStarts.size() ||
            position.mColumn < 1) {
            return std::string_view::npos;
        }
        std::size_t byte = mStarts[static_cast<std::size_t>(position.mLine) - 1];
        for (std::int32_t column = 1; column < position.mColumn; ++column) {
            if (byte >= mText.size() || mText[byte] == '\n') {
                return std::string_view::npos;
            }
            ++byte;
            // Skips the continuation bytes of a character in UTF-8.
            constexpr unsigned char kContinuationMask = 0xC0;
            constexpr unsigned char kContinuation = 0x80;
            while (byte < mText.size() &&
                   (static_cast<unsigned char>(mText[byte]) & kContinuationMask) == kContinuation) {
                ++byte;
            }
        }
        return byte < mText.size() ? byte : std::string_view::npos;
    }

    std::string_view mText;
    std::vector<std::size_t> mStarts = {0};
};

// The keys and values of a table, in the order the file writes them. toml++ sorts them by name.
std::vector<std::pair<const toml::key*, const toml::node*>> InFileOrder(const toml::table& table) {
    std::vector<std::pair<const toml::key*, const toml::node*>> entries;
    for (const auto& [key, node] : table) {
        entries.emplace_back(&key, &node);
    }
    std::ranges::stable_sort(entries, [](const auto& first, const auto& second) {
        return Before(PositionOf(*first.first), PositionOf(*second.first));
    });
    return entries;
}

// The earliest position of `node` and of everything in it.
FilePosition Earliest(const toml::node& node, FilePosition earliest) {
    const auto consider = [&earliest](FilePosition position) {
        if (position.mLine > 0 && (earliest.mLine == 0 || Before(position, earliest))) {
            earliest = position;
        }
    };
    consider(PositionOf(node));
    if (const toml::table* table = node.as_table()) {
        for (const auto& [key, value] : *table) {
            consider(PositionOf(key));
            earliest = Earliest(value, earliest);
        }
    } else if (const toml::array* array = node.as_array()) {
        for (const toml::node& value : *array) {
            earliest = Earliest(value, earliest);
        }
    }
    return earliest;
}

// ---- The names a file uses ----------------------------------------------------------------------

constexpr std::array<std::string_view, 3> kTopKeys = {"format", "era", "sliders"};
constexpr std::array<std::string_view, 6> kSliderKeys = {"value", "min",  "max",
                                                         "step",  "unit", "label"};
constexpr std::string_view kPer100M = "main_buildings_per_100_m";
constexpr std::string_view kPerHectare = "main_buildings_per_hectare";
constexpr std::array<std::string_view, 10> kDistrictKindKeys = {
    "belongs",   "streets",   "lots",     "choices", "placement",
    "buildings", "amenities", "based_on", kPer100M,  kPerHectare};
constexpr std::array<std::string_view, 8> kPlacementKeys = {
    "storeys",     "storeys_at_most",     "roof",          "roof_pitch",
    "base_height", "ground_floor_height", "storey_height", "attic_height"};
// The keys of `buildings` that say how a building looks, besides its rules: the five colours, then
// the six sizes.
constexpr std::array<std::string_view, 11> kBuildingsKeys = {
    "wall_colour",   "ground_floor_colour", "roof_colour",   "upper_roof_colour",
    "frame_colour",  "eaves_overhang",      "plinth_height", "window_width",
    "window_height", "window_sill",         "set_back_floor"};
// The index of `key` in kBuildingsKeys. A name that it lacks doesn't compile, because
// AssertionFailed can't be called in a constant expression.
consteval std::size_t LookKey(std::string_view key) {
    const auto found = std::ranges::find(kBuildingsKeys, key);
    if (found == kBuildingsKeys.end()) {
        AssertionFailed(__FILE__, __LINE__, "LookKey", "a key of kBuildingsKeys");
    }
    return static_cast<std::size_t>(found - kBuildingsKeys.begin());
}
// The facts of Buildings that are not about a whole building, which these keys can't ask about.
constexpr std::array<std::string_view, 3> kFactsOfParts = {"storey.number", "storey.top",
                                                           "wall.faces"};
constexpr std::array<std::string_view, 2> kFrameColours = {"white_frame", "dark_frame"};
constexpr std::array<std::string_view, 2> kChoiceKeys = {"per", "from"};
constexpr std::array<std::string_view, 3> kCaseKeys = {"do", "when", "chance"};
constexpr std::array<std::string_view, 2> kBelongsKeys = {"when", "share"};
constexpr std::array<std::string_view, 3> kLeftovers = {"green", "join", "cut"};
constexpr std::array<std::string_view, 5> kPers = {"building", "lot", "pair", "block", "district"};
constexpr std::array<ChoicePer, 5> kPerValues = {
    ChoicePer::Building, ChoicePer::Lot, ChoicePer::Pair, ChoicePer::Block, ChoicePer::District};
constexpr std::array<std::string_view, 9> kAmenityKeys = {
    "one_per", "at_most", "where", "when", "width", "length", "area", "tower_height", "tower_top"};
// The keys of `amenities` that only `church` can have.
constexpr std::array<std::string_view, 2> kTowerKeys = {"tower_height", "tower_top"};
// In the order of TowerTop.
constexpr std::array<std::string_view, 4> kTowerTops = {"saddle_roof", "pyramid", "onion", "spire"};
constexpr std::array<std::string_view, 8> kAmenityWhereWords = {
    "centre", "main_street", "side_street", "corner", "square", "park", "outer_edge", "field_side"};
constexpr std::array<AmenityWhere, 8> kAmenityWhereValues = {
    AmenityWhere::Centre,    AmenityWhere::MainStreet, AmenityWhere::SideStreet,
    AmenityWhere::Corner,    AmenityWhere::Square,     AmenityWhere::Park,
    AmenityWhere::OuterEdge, AmenityWhere::FieldSide};
constexpr double kHundred = 100.0;

// A rule's name starts with a capital letter, as the names of shapes do. Outside ASCII, only the
// small letters of Latin-1, such as `ö`, are told apart, and every other character counts as a
// capital: a name can be in any language, and many have no capitals.
bool IsRuleName(std::string_view key) {
    const std::vector<char32_t> characters = DecodeUtf8(key).mCodePoints;
    if (characters.empty()) {
        return false;
    }
    constexpr char32_t kLastAscii = 0x7F;
    constexpr char32_t kFirstSmallLatin1 = 0xDF;
    constexpr char32_t kLastSmallLatin1 = 0xFF;
    const char32_t first = characters.front();
    return first <= kLastAscii ? first >= U'A' && first <= U'Z'
                               : first < kFirstSmallLatin1 || first > kLastSmallLatin1;
}

// The facts that exist for a whole District or Block too.
std::vector<std::string> FactsEverywhere() {
    std::vector<std::string> names;
    for (const Fact& fact : Facts()) {
        if (fact.mEverywhere) {
            names.emplace_back(fact.mName);
        }
    }
    return names;
}

// The facts of Buildings that are about a whole building.
std::vector<std::string> FactsOfAWholeBuilding() {
    std::vector<std::string> names = FactsIn(Section::Buildings);
    std::erase_if(names, [](const std::string& name) {
        return std::ranges::find(kFactsOfParts, name) != kFactsOfParts.end();
    });
    return names;
}

// The facts the cases of a choice may use.
std::vector<std::string> FactsForChoice(ChoicePer per) {
    switch (per) {
    case ChoicePer::District:
        return FactsEverywhere();
    case ChoicePer::Block: {
        std::vector<std::string> names = FactsEverywhere();
        names.emplace_back("block.area");
        names.emplace_back("block.depth");
        return names;
    }
    case ChoicePer::Lot:
    case ChoicePer::Pair:
    case ChoicePer::Building:
        break;
    }
    return FactsIn(Section::Lots);
}

// The ways a Value is made. GCC sees members as uninitialised when they are designated.
Value NumberValue(double number) {
    Value value;
    value.mNumber = number;
    return value;
}

Value CalculationValue(Calculation calculation) {
    Value value;
    value.mKind = ValueKind::Calculation;
    value.mCalculation = std::move(calculation);
    return value;
}

Value NameValue(Name name) {
    Value value;
    value.mKind = ValueKind::Name;
    value.mName = std::move(name);
    return value;
}

Value WordValue(std::string_view word) {
    Value value;
    value.mKind = ValueKind::Word;
    value.mWord = word;
    return value;
}

// ---- What the first pass finds ------------------------------------------------------------------

// A key and its value, with the key path that names it.
struct Entry {
    std::string mName = {};
    const toml::key* mKey = nullptr;
    const toml::node* mNode = nullptr;
    std::string mPath = {};
};

// A District Kind as the file writes it, with its values still unread.
struct RawDistrictKind {
    std::string mName = {};
    FilePosition mFirst = {};
    std::optional<Entry> mBasedOn = {};
    std::optional<Entry> mBelongs = {};
    std::optional<Entry> mStreets = {};
    std::optional<Entry> mLots = {};
    std::optional<Entry> mStoreys = {};
    std::optional<Entry> mStoreysAtMost = {};
    std::optional<Entry> mRoof = {};
    std::optional<Entry> mRoofPitch = {};
    std::optional<Entry> mBaseHeight = {};
    std::optional<Entry> mGroundFloorHeight = {};
    std::optional<Entry> mStoreyHeight = {};
    std::optional<Entry> mAtticHeight = {};
    // The keys of `buildings` that say how a building looks, in the order of kBuildingsKeys.
    std::array<std::optional<Entry>, kBuildingsKeys.size()> mLook = {};
    // `main_buildings_per_100_m` or `main_buildings_per_hectare`, whichever stands first.
    std::optional<Entry> mMainBuildingsFit = {};
    std::vector<Entry> mChoices = {};
    std::vector<Entry> mPlacementRules = {};
    std::vector<Entry> mBuildingsRules = {};
    std::vector<Entry> mAmenities = {};
};

// `base`, with each entry of `own` in place of the one of the same name, and the others after it.
std::vector<Entry> TakeOverOneByOne(const std::vector<Entry>& base, const std::vector<Entry>& own) {
    std::vector<Entry> merged = base;
    for (const Entry& entry : own) {
        const auto same = std::ranges::find(merged, entry.mName, &Entry::mName);
        if (same == merged.end()) {
            merged.push_back(entry);
        } else {
            *same = entry;
        }
    }
    return merged;
}

RawDistrictKind Merge(const RawDistrictKind& own, const RawDistrictKind& base) {
    RawDistrictKind merged = own;
    const auto takeWhole = [](std::optional<Entry>& entry, const std::optional<Entry>& from) {
        if (!entry.has_value()) {
            entry = from;
        }
    };
    takeWhole(merged.mBelongs, base.mBelongs);
    takeWhole(merged.mStreets, base.mStreets);
    takeWhole(merged.mLots, base.mLots);
    takeWhole(merged.mStoreys, base.mStoreys);
    takeWhole(merged.mStoreysAtMost, base.mStoreysAtMost);
    takeWhole(merged.mRoof, base.mRoof);
    takeWhole(merged.mRoofPitch, base.mRoofPitch);
    takeWhole(merged.mBaseHeight, base.mBaseHeight);
    takeWhole(merged.mGroundFloorHeight, base.mGroundFloorHeight);
    takeWhole(merged.mStoreyHeight, base.mStoreyHeight);
    takeWhole(merged.mAtticHeight, base.mAtticHeight);
    for (std::size_t i = 0; i < merged.mLook.size(); ++i) {
        takeWhole(merged.mLook[i], base.mLook[i]);
    }
    // Either key of its own replaces the base's, whichever key that has.
    takeWhole(merged.mMainBuildingsFit, base.mMainBuildingsFit);
    merged.mChoices = TakeOverOneByOne(base.mChoices, own.mChoices);
    merged.mPlacementRules = TakeOverOneByOne(base.mPlacementRules, own.mPlacementRules);
    merged.mBuildingsRules = TakeOverOneByOne(base.mBuildingsRules, own.mBuildingsRules);
    merged.mAmenities = TakeOverOneByOne(base.mAmenities, own.mAmenities);
    return merged;
}

// A text of the file and where it stands.
struct Text {
    std::string_view mText;
    FilePosition mPosition;
    bool mExact = false;
};

// ---- Keys with too many parts -------------------------------------------------------------------

// The most parts a key may have, such as the 2 of `town.choices`. toml++ makes a table inside a
// table for each part, without a limit, and walks and destroys them by recursion, so a long key
// would overflow the stack. No key that a Rule File knows needs more than 4. Together with
// TOML_MAX_NESTED_VALUES in lib/CMakeLists.txt this bounds how deep the tables nest.
constexpr std::size_t kMostKeyParts = 16;

// A key with more than kMostKeyParts parts, by its bytes in the file.
struct LongKey {
    // Where the key starts.
    std::size_t mStart = 0;
    // The dot behind its last part that may be there.
    std::size_t mCut = 0;
};

// The byte behind the TOML string whose opening quote stands at `start`, or behind what there is of
// it when it doesn't end.
std::size_t EndOfString(std::string_view text, std::size_t start) {
    constexpr std::size_t kTriple = 3;
    const char mark = text[start];
    const std::string triple(kTriple, mark);
    const bool isTriple = text.substr(start, kTriple) == triple;
    std::size_t i = start + (isTriple ? kTriple : 1);
    while (i < text.size()) {
        if (mark == '"' && text[i] == '\\') {
            i += 2;
        } else if (isTriple && text.substr(i, kTriple) == triple) {
            // Up to two quotes may stand right before the closing three.
            i += kTriple;
            for (int extra = 0; extra < 2 && i < text.size() && text[i] == mark; ++extra) {
                ++i;
            }
            return i;
        } else if (!isTriple && (text[i] == mark || text[i] == '\n')) {
            return text[i] == mark ? i + 1 : i;
        } else {
            ++i;
        }
    }
    return text.size();
}

// The first key with too many parts, if any. Up to the first mistake of TOML it sees the strings
// and comments as toml++ does, and toml++ reads nothing behind that mistake.
std::optional<LongKey> FindLongKey(std::string_view text) {
    LongKey key;
    std::size_t dots = 0;
    // The last character of the key so far that is no space, or a null character before the key.
    char last = '\0';
    std::size_t i = 0;
    while (i < text.size()) {
        const char c = text[i];
        if (c == '#') {
            i = std::min(text.find('\n', i), text.size());
            continue;
        }
        if (std::string_view("[]{}=,\n").find(c) != std::string_view::npos) {
            last = '\0';
            dots = 0;
            ++i;
            continue;
        }
        if (c == ' ' || c == '\t' || c == '\r') {
            ++i;
            continue;
        }
        if (last == '\0') {
            key.mStart = i;
        }
        if (c == '.') {
            // Two dots in a row are a mistake that toml++ stops at.
            dots = last == '.' ? 0 : dots + 1;
            if (dots == kMostKeyParts) {
                key.mCut = i;
                return key;
            }
        }
        last = c;
        i = c == '"' || c == '\'' ? EndOfString(text, i) : i + 1;
    }
    return std::nullopt;
}

// The position of the character at `byte`.
FilePosition PositionAt(std::string_view text, std::size_t byte) {
    const std::string_view before = text.substr(0, byte);
    const std::size_t lineBreak = before.rfind('\n');
    const std::size_t lineStart = lineBreak == std::string_view::npos ? 0 : lineBreak + 1;
    return {.mLine = ToInt32(static_cast<std::uint64_t>(std::ranges::count(before, '\n')) + 1),
            .mColumn = ToInt32(DecodeUtf8(before.substr(lineStart)).mCodePoints.size() + 1)};
}

// ---- The reader ---------------------------------------------------------------------------------

class FileReader {
public:
    FileReader(std::string_view text, const toml::table& root) : mLines(text), mRoot(root) {}

    Result<RuleFile> Read() {
        // `format` comes before everything else: a file of another format may mean anything.
        if (std::optional<Error> format = CheckFormat()) {
            return Unexpected(std::move(*format));
        }
        RuleFile file;
        std::vector<RawDistrictKind> districtKinds;
        const toml::node* era = nullptr;
        for (const auto& [key, node] : InFileOrder(mRoot)) {
            const std::string_view name = key->str();
            if (name == "format") {
                continue;
            }
            if (name == "era") {
                era = node;
            } else if (name == "sliders") {
                ReadSliders(*node, file);
            } else if (const toml::table* table = node->as_table()) {
                districtKinds.push_back(FindParts(*key, *table));
            } else {
                ReportUnknownKey(*key, "", kTopKeys);
            }
        }
        if (era == nullptr) {
            mMistakes.Add({1, 1}, "era", "the file needs an `era`, such as `era = \"Baroque\"`");
        } else if (const std::optional<std::string_view> name = era->value<std::string_view>()) {
            file.mEra = *name;
        } else {
            mMistakes.Add(PositionOf(*era), "era", "`era` must be a text");
        }
        std::ranges::stable_sort(districtKinds,
                                 [](const RawDistrictKind& first, const RawDistrictKind& second) {
                                     return Before(first.mFirst, second.mFirst);
                                 });
        for (const RawDistrictKind& districtKind : districtKinds) {
            if (std::optional<DistrictKind> read = ReadDistrictKind(districtKind, districtKinds)) {
                file.mDistrictKinds.push_back(std::move(*read));
            }
        }
        if (std::optional<Error> first = mMistakes.First()) {
            return Unexpected(std::move(*first));
        }
        return file;
    }

private:
    // ---- Mistakes

    void Report(FilePosition position, const std::string& path, std::string message) {
        mMistakes.Add(position, path, std::move(message));
    }

    void ReportUnknownKey(const toml::key& key, std::string_view path,
                          std::span<const std::string_view> names, std::string_view hint = {}) {
        std::string message = WithSuggestion(std::format("no key called `{}`", key.str()),
                                             SuggestName(key.str(), names));
        if (!hint.empty() && message.find("Did you mean") == std::string::npos) {
            message += std::format(": {}", hint);
        }
        Report(PositionOf(key), Join(path, key.str()), std::move(message));
    }

    void CheckKeys(const toml::table& table, std::string_view path,
                   std::span<const std::string_view> names) {
        for (const auto& [key, node] : InFileOrder(table)) {
            if (std::ranges::find(names, key->str()) == names.end()) {
                ReportUnknownKey(*key, path, names);
            }
        }
    }

    // Whether the text names a Slider or choice that has a mistake of its own. A mistake that the
    // text then seems to have may come from that one, so only that one is reported.
    [[nodiscard]] bool NamesFailed(std::string_view text) const {
        return std::ranges::any_of(Tokenise(text), [this](const Token& token) {
            return token.mKind == TokenKind::Name &&
                   std::ranges::find(mFailedNames, token.mText) != mFailedNames.end();
        });
    }

    // Reports a mistake that the notation found in `text`, at offset `column` from 1.
    void ReportInText(const Text& text, const std::string& path, const Error& error) {
        if (NamesFailed(text.mText)) {
            ++mHiddenCount;
        } else {
            Report(At(text, error.mColumn - 1), path, error.mMessage);
        }
    }

    // The position of the code point at `offset` in a text, or of the text when it doesn't stand
    // in the file as it is.
    static FilePosition At(const Text& text, std::int64_t offset) {
        return text.mExact ? MovedRight(text.mPosition, offset) : text.mPosition;
    }

    template <class T>
    static FilePosition At(const Located<T>& located, std::size_t offset) {
        return located.mExact ? MovedRight(located.mPosition, static_cast<std::int64_t>(offset))
                              : located.mPosition;
    }

    // ---- Plain values

    [[nodiscard]] std::optional<Text> TextOf(const toml::node& node) const {
        const toml::value<std::string>* string = node.as_string();
        if (string == nullptr) {
            return std::nullopt;
        }
        const std::string_view value = string->get();
        const FilePosition quote = PositionOf(node);
        if (mLines.StandsAsItIs(quote, value)) {
            return Text{.mText = value, .mPosition = MovedRight(quote, 1), .mExact = true};
        }
        return Text{.mText = value, .mPosition = quote, .mExact = false};
    }

    // Reads a text with `read`, a function of the notation.
    template <class T, class ReadFunction>
    std::optional<Located<T>> ReadText(const Text& text, const std::string& path,
                                       ReadFunction read) {
        Result<T> result = read(text.mText);
        if (!result) {
            ReportInText(text, path, result.error());
            return std::nullopt;
        }
        return Located<T>{.mValue = std::move(result).value(),
                          .mPosition = text.mPosition,
                          .mExact = text.mExact};
    }

    // A number, finite. `name` is what the message calls it.
    std::optional<double> ReadNumber(const toml::node& node, const std::string& path,
                                     std::string_view name) {
        if (const toml::value<std::int64_t>* whole = node.as_integer()) {
            return static_cast<double>(whole->get());
        }
        if (const toml::value<double>* number = node.as_floating_point()) {
            const double value = number->get();
            if (std::isnan(value)) {
                Report(PositionOf(node), path, "`nan` is not a number a Rule File can use");
                return std::nullopt;
            }
            if (std::isinf(value)) {
                Report(PositionOf(node), path, "`inf` is not a number a Rule File can use");
                return std::nullopt;
            }
            return value;
        }
        Report(PositionOf(node), path, std::format("`{}` must be a number", name));
        return std::nullopt;
    }

    // A number from 0 to 100.
    std::optional<double> ReadPercentage(const toml::node& node, const std::string& path,
                                         std::string_view name) {
        const std::optional<double> number = ReadNumber(node, path, name);
        if (number.has_value() && (*number < 0.0 || *number > kHundred)) {
            Report(PositionOf(node), path,
                   std::format("`{}` is a percentage from 0 to 100, not {}", name,
                               NumberText(*number)));
            return std::nullopt;
        }
        return number;
    }

    // ---- The top of the file

    [[nodiscard]] std::optional<Error> CheckFormat() const {
        const toml::node* format = mRoot.get("format");
        const auto mistake = [](FilePosition position, std::string message) {
            return Mistake(position, "format", std::move(message));
        };
        if (format == nullptr) {
            return mistake({1, 1}, "the file needs `format = 1` at its top");
        }
        const toml::value<std::int64_t>* number = format->as_integer();
        if (number == nullptr) {
            return mistake(PositionOf(*format), "`format` must be a whole number, such as 1");
        }
        if (number->get() != 1) {
            return mistake(
                PositionOf(*format),
                std::format("format {} is not one this program reads. It reads format 1.",
                            number->get()));
        }
        return std::nullopt;
    }

    void ReadSliders(const toml::node& node, RuleFile& file) {
        const toml::table* sliders = node.as_table();
        if (sliders == nullptr) {
            Report(PositionOf(node), "sliders", "`sliders` must be a table");
            return;
        }
        for (const auto& [key, value] : InFileOrder(*sliders)) {
            const std::string path = Join("sliders", key->str());
            const std::size_t before = mMistakes.Count();
            SliderDefinition slider = ReadSlider(*key, *value, path);
            if (mMistakes.Count() != before) {
                mFailedNames.push_back(slider.mName);
            }
            const bool usable = std::isfinite(slider.mMax) && slider.mMax >= 0.0;
            mSliders.push_back(Slider{
                .mName = slider.mName, .mUnit = slider.mUnit, .mMax = usable ? slider.mMax : 0.0});
            file.mSliders.push_back(std::move(slider));
        }
    }

    SliderDefinition ReadSlider(const toml::key& key, const toml::node& node,
                                const std::string& path) {
        SliderDefinition slider{.mName = std::string(key.str()), .mPosition = PositionOf(key)};
        const toml::table* table = node.as_table();
        if (table == nullptr) {
            Report(PositionOf(node), path,
                   "a Slider is a table with `value`, `min`, `max`, `step`, `unit` and `label`");
            return slider;
        }
        CheckKeys(*table, path, kSliderKeys);
        const auto field = [&](std::string_view name) -> const toml::node* {
            const toml::node* found = table->get(name);
            if (found == nullptr) {
                Report(PositionOf(key), path,
                       std::format("the Slider `{}` needs `{}`", key.str(), name));
            }
            return found;
        };
        // The node of a number that was read into `target`, or null.
        const auto number = [&](std::string_view name, double& target) -> const toml::node* {
            const toml::node* found = field(name);
            if (found == nullptr) {
                return nullptr;
            }
            const std::optional<double> read = ReadNumber(*found, Join(path, name), name);
            if (!read.has_value()) {
                return nullptr;
            }
            target = *read;
            return found;
        };
        const toml::node* value = number("value", slider.mValue);
        if (value != nullptr) {
            slider.mValuePosition = PositionOf(*value);
        }
        const toml::node* min = number("min", slider.mMin);
        const toml::node* max = number("max", slider.mMax);
        const toml::node* step = number("step", slider.mStep);
        bool percent = false;
        if (const toml::node* unit = field("unit")) {
            const std::optional<std::string_view> text = unit->value<std::string_view>();
            if (text == "m") {
                slider.mUnit = SliderUnit::Metres;
            } else if (text == "%") {
                slider.mUnit = SliderUnit::Percent;
                percent = true;
            } else {
                Report(PositionOf(*unit), Join(path, "unit"), "`unit` is \"m\" or \"%\"");
            }
        }
        if (const toml::node* label = field("label")) {
            if (const std::optional<std::string_view> text = label->value<std::string_view>()) {
                slider.mLabel = *text;
            } else {
                Report(PositionOf(*label), Join(path, "label"), "`label` must be a text");
            }
        }
        // Each check runs whenever its own fields were read, so that the first mistake in the file
        // is found even when the Slider has others.
        if (min != nullptr && slider.mMin < 0.0) {
            Report(PositionOf(*min), Join(path, "min"), "`min` of a Slider can't be below 0");
        }
        if (max != nullptr && percent && slider.mMax > kHundred) {
            Report(PositionOf(*max), Join(path, "max"),
                   "`max` of a Slider in percent can't be above 100");
        }
        if (value != nullptr && min != nullptr && max != nullptr &&
            (slider.mValue < slider.mMin || slider.mValue > slider.mMax)) {
            Report(PositionOf(*value), Join(path, "value"),
                   std::format("`value` {} is outside the limits of `{}`, {} to {}",
                               NumberText(slider.mValue), slider.mName, NumberText(slider.mMin),
                               NumberText(slider.mMax)));
        }
        if (step != nullptr && slider.mStep <= 0.0) {
            Report(PositionOf(*step), Join(path, "step"), "`step` must be above 0");
        }
        return slider;
    }

    // ---- The first pass over a District Kind: its parts, still unread

    // The entries of a table that a key holds, or none when it holds something else.
    const toml::table* TableOf(const toml::key& key, const toml::node& node,
                               const std::string& path) {
        const toml::table* table = node.as_table();
        if (table == nullptr) {
            Report(PositionOf(node), path, std::format("`{}` must be a table", key.str()));
        }
        return table;
    }

    RawDistrictKind FindParts(const toml::key& districtKindKey, const toml::table& table) {
        RawDistrictKind districtKind{.mName = std::string(districtKindKey.str()),
                                     .mFirst = Earliest(table, PositionOf(districtKindKey))};
        const std::string& districtKindPath = districtKind.mName;
        const auto entry = [](const toml::key& key, const toml::node& node, std::string path) {
            return Entry{.mName = std::string(key.str()),
                         .mKey = &key,
                         .mNode = &node,
                         .mPath = std::move(path)};
        };
        for (const auto& [key, node] : InFileOrder(table)) {
            const std::string_view name = key->str();
            const std::string path = Join(districtKindPath, name);
            if (name == "based_on") {
                districtKind.mBasedOn = entry(*key, *node, path);
            } else if (name == "belongs") {
                districtKind.mBelongs = entry(*key, *node, path);
            } else if (name == "streets" || name == "lots") {
                if (TableOf(*key, *node, path) != nullptr) {
                    (name == "streets" ? districtKind.mStreets : districtKind.mLots) =
                        entry(*key, *node, path);
                }
            } else if (name == "choices") {
                if (const toml::table* choices = TableOf(*key, *node, path)) {
                    for (const auto& [choiceKey, choice] : InFileOrder(*choices)) {
                        districtKind.mChoices.push_back(
                            entry(*choiceKey, *choice, Join(path, choiceKey->str())));
                    }
                }
            } else if (name == "placement") {
                if (const toml::table* placement = TableOf(*key, *node, path)) {
                    for (const auto& [partKey, part] : InFileOrder(*placement)) {
                        const std::string_view partName = partKey->str();
                        const std::string partPath = Join(path, partName);
                        if (partName == "storeys") {
                            districtKind.mStoreys = entry(*partKey, *part, partPath);
                        } else if (partName == "storeys_at_most") {
                            districtKind.mStoreysAtMost = entry(*partKey, *part, partPath);
                        } else if (partName == "roof") {
                            districtKind.mRoof = entry(*partKey, *part, partPath);
                        } else if (partName == "roof_pitch") {
                            districtKind.mRoofPitch = entry(*partKey, *part, partPath);
                        } else if (partName == "base_height") {
                            districtKind.mBaseHeight = entry(*partKey, *part, partPath);
                        } else if (partName == "ground_floor_height") {
                            districtKind.mGroundFloorHeight = entry(*partKey, *part, partPath);
                        } else if (partName == "storey_height") {
                            districtKind.mStoreyHeight = entry(*partKey, *part, partPath);
                        } else if (partName == "attic_height") {
                            districtKind.mAtticHeight = entry(*partKey, *part, partPath);
                        } else if (IsRuleName(partName)) {
                            districtKind.mPlacementRules.push_back(
                                entry(*partKey, *part, partPath));
                        } else {
                            ReportUnknownKey(*partKey, path, kPlacementKeys,
                                             "the name of a rule starts with a capital letter");
                        }
                    }
                }
            } else if (name == "buildings") {
                if (const toml::table* buildings = TableOf(*key, *node, path)) {
                    for (const auto& [ruleKey, rule] : InFileOrder(*buildings)) {
                        const auto look = std::ranges::find(kBuildingsKeys, ruleKey->str());
                        if (look != kBuildingsKeys.end()) {
                            districtKind.mLook.at(
                                static_cast<std::size_t>(look - kBuildingsKeys.begin())) =
                                entry(*ruleKey, *rule, Join(path, ruleKey->str()));
                        } else if (IsRuleName(ruleKey->str())) {
                            districtKind.mBuildingsRules.push_back(
                                entry(*ruleKey, *rule, Join(path, ruleKey->str())));
                        } else {
                            ReportUnknownKey(*ruleKey, path, kBuildingsKeys,
                                             "the name of a rule starts with a capital letter");
                        }
                    }
                }
            } else if (name == kPer100M || name == kPerHectare) {
                if (districtKind.mMainBuildingsFit.has_value()) {
                    Report(PositionOf(*key), path,
                           std::format("a District Kind has `{}` or `{}`, not both", kPer100M,
                                       kPerHectare));
                } else {
                    districtKind.mMainBuildingsFit = entry(*key, *node, path);
                }
            } else if (name == "amenities") {
                if (const toml::table* amenities = TableOf(*key, *node, path)) {
                    for (const auto& [amenityKey, amenity] : InFileOrder(*amenities)) {
                        districtKind.mAmenities.push_back(
                            entry(*amenityKey, *amenity, Join(path, amenityKey->str())));
                    }
                }
            } else {
                ReportUnknownKey(*key, districtKindPath, kDistrictKindKeys);
            }
        }
        return districtKind;
    }

    // ---- The second pass over a District Kind: its values, read as it sees them

    // The District Kind that `districtKind` is based on, or `districtKind` itself when it is based
    // on none. Null after a mistake.
    const RawDistrictKind* FindBase(const RawDistrictKind& districtKind,
                                    const std::vector<RawDistrictKind>& districtKinds) {
        if (!districtKind.mBasedOn.has_value()) {
            return &districtKind;
        }
        const Entry& basedOn = *districtKind.mBasedOn;
        const std::optional<std::string_view> name = basedOn.mNode->value<std::string_view>();
        if (!name.has_value()) {
            Report(PositionOf(*basedOn.mNode), basedOn.mPath,
                   "`based_on` must be the name of a District Kind");
            return nullptr;
        }
        const auto base = std::ranges::find(districtKinds, *name, &RawDistrictKind::mName);
        if (base == districtKinds.end()) {
            std::vector<std::string_view> names;
            for (const RawDistrictKind& other : districtKinds) {
                if (other.mName != districtKind.mName) {
                    names.emplace_back(other.mName);
                }
            }
            Report(PositionOf(*basedOn.mKey), basedOn.mPath,
                   WithSuggestion(std::format("no District Kind called `{}`", *name),
                                  SuggestName(*name, names)));
            return nullptr;
        }
        if (base->mBasedOn.has_value()) {
            Report(PositionOf(*basedOn.mKey), basedOn.mPath,
                   std::format("`{}` is based on another District Kind itself, and a District "
                               "Kind can only be based on one that isn't",
                               *name));
            return nullptr;
        }
        return &*base;
    }

    std::optional<DistrictKind>
    ReadDistrictKind(const RawDistrictKind& own,
                     const std::vector<RawDistrictKind>& districtKinds) {
        const RawDistrictKind* base = FindBase(own, districtKinds);
        if (base == nullptr) {
            // Without its base, most of what the District Kind names would seem to be missing.
            return std::nullopt;
        }
        const RawDistrictKind districtKind = base == &own ? own : Merge(own, *base);
        DistrictKind read{.mName = districtKind.mName};
        if (base != &own) {
            read.mBasedOn = base->mName;
        }
        const std::vector<std::string> failedBefore = mFailedNames;

        // The choices come first, because the other texts need their results.
        std::vector<Choice> choices;
        std::vector<std::optional<ChoicePer>> pers;
        for (const Entry& entry : districtKind.mChoices) {
            choices.push_back(Choice{.mName = entry.mName});
            pers.emplace_back(std::nullopt);
        }
        for (std::size_t i = 0; i < districtKind.mChoices.size(); ++i) {
            for (Choice& choice : choices) {
                choice.mAllowed = false;
            }
            std::optional<ChoiceDefinition> choice = ReadChoice(districtKind.mChoices[i], choices);
            if (choice.has_value()) {
                pers[i] = choice->mPer;
                choices[i].mResults = choice->mResults;
                read.mChoices.push_back(std::move(*choice));
            } else {
                mFailedNames.push_back(districtKind.mChoices[i].mName);
            }
        }

        std::vector<std::string> placementRules;
        for (const Entry& entry : districtKind.mPlacementRules) {
            placementRules.push_back(entry.mName);
        }
        std::vector<std::string> buildingsRules;
        for (const Entry& entry : districtKind.mBuildingsRules) {
            buildingsRules.push_back(entry.mName);
        }
        const auto scope = [&](std::vector<std::string> facts, auto allowed) {
            Scope made{.mSliders = mSliders, .mChoices = choices, .mFacts = std::move(facts)};
            for (std::size_t i = 0; i < made.mChoices.size(); ++i) {
                made.mChoices[i].mAllowed = pers[i].has_value() && allowed(*pers[i]);
            }
            return made;
        };
        const auto none = [](ChoicePer) {
            return false;
        };
        const auto all = [](ChoicePer) {
            return true;
        };

        if (districtKind.mBelongs.has_value()) {
            read.mBelongs = ReadBelongs(*districtKind.mBelongs, scope(FactsEverywhere(), none));
        }
        if (districtKind.mStreets.has_value()) {
            read.mStreets = ReadTechnique(
                *districtKind.mStreets,
                scope(FactsEverywhere(), [](ChoicePer per) { return per == ChoicePer::District; }));
        }
        if (districtKind.mLots.has_value()) {
            read.mLots =
                ReadTechnique(*districtKind.mLots, scope(FactsIn(Section::Lots), [](ChoicePer per) {
                    return per != ChoicePer::Building;
                }));
        }
        if (districtKind.mMainBuildingsFit.has_value()) {
            read.mMainBuildingsFit = ReadMainBuildingsFit(*districtKind.mMainBuildingsFit);
        }
        // The facts of Placement and `building.part`: a side wing can be lower than its Main
        // Building, and have another roof. Only rules may use the choices.
        const auto buildingScope = [&scope, &none](std::initializer_list<std::string_view> more) {
            std::vector<std::string> facts = FactsIn(Section::Placement);
            facts.emplace_back("building.part");
            for (const std::string_view fact : more) {
                facts.emplace_back(fact);
            }
            return scope(std::move(facts), none);
        };
        if (districtKind.mStoreys.has_value()) {
            const Entry& entry = *districtKind.mStoreys;
            const Scope storeys = buildingScope({});
            read.mStoreys =
                ReadCases<Storeys>(*entry.mNode, entry.mPath, storeys,
                                   [this](const toml::node& node, const std::string& path,
                                          const Scope& in) { return ReadStoreys(node, path, in); });
        }
        if (districtKind.mStoreysAtMost.has_value()) {
            const Entry& entry = *districtKind.mStoreysAtMost;
            const Scope atMost = scope(FactsIn(Section::Placement), none);
            read.mStoreysAtMost = ReadCases<Calculation>(
                *entry.mNode, entry.mPath, atMost,
                [this](const toml::node& node, const std::string& path, const Scope& in) {
                    return ReadCalculationValue(node, path, in);
                });
        }
        if (districtKind.mRoof.has_value()) {
            // Not `building.roof`, which is what it picks.
            const Entry& entry = *districtKind.mRoof;
            const Scope roofScope = buildingScope({});
            read.mRoof = ReadCases<WordOrShares<RoofKind>>(
                *entry.mNode, entry.mPath, roofScope,
                [this](const toml::node& node, const std::string& path, const Scope& in) {
                    return ReadWordOrShares<RoofKind>(node, path, in, "roof", RoofNames());
                });
        }
        if (districtKind.mRoofPitch.has_value()) {
            // The roof is picked first, so the slope can ask about it.
            const Entry& entry = *districtKind.mRoofPitch;
            const Scope pitchScope = buildingScope({"building.roof"});
            read.mRoofPitch = ReadCases<Calculation>(
                *entry.mNode, entry.mPath, pitchScope,
                [this](const toml::node& node, const std::string& path, const Scope& in) {
                    return ReadNumberFrom(node, path, in, "roof_pitch", Lowest::AboveZero);
                });
        }
        // The heights may ask what the storeys may, and nothing that is only known afterwards.
        const auto readHeight = [this, &buildingScope](const std::optional<Entry>& height,
                                                       std::string_view key) {
            Cases<Calculation> cases;
            if (height.has_value()) {
                const Scope heightScope = buildingScope({});
                cases = ReadCases<Calculation>(
                    *height->mNode, height->mPath, heightScope,
                    [this, key](const toml::node& node, const std::string& path, const Scope& in) {
                        return ReadNumberFrom(node, path, in, key, Lowest::Zero);
                    });
            }
            return cases;
        };
        read.mBaseHeightM = readHeight(districtKind.mBaseHeight, "base_height");
        read.mGroundFloorHeightM =
            readHeight(districtKind.mGroundFloorHeight, "ground_floor_height");
        read.mStoreyHeightM = readHeight(districtKind.mStoreyHeight, "storey_height");
        read.mAtticHeightM = readHeight(districtKind.mAtticHeight, "attic_height");
        ReadLook(districtKind, scope(FactsOfAWholeBuilding(), all), read);
        Scope placement = scope(FactsIn(Section::Placement), all);
        placement.mSection = Section::Placement;
        placement.mRules = placementRules;
        read.mPlacementRules = ReadRules(districtKind.mPlacementRules, placement);
        Scope buildings = scope(FactsIn(Section::Buildings), all);
        buildings.mSection = Section::Buildings;
        buildings.mRules = buildingsRules;
        read.mBuildingsRules = ReadRules(districtKind.mBuildingsRules, buildings);
        const Scope amenities = scope(FactsEverywhere(), none);
        for (const Entry& entry : districtKind.mAmenities) {
            if (std::optional<AmenityDefinition> amenity = ReadAmenity(entry, amenities)) {
                read.mAmenities.push_back(std::move(*amenity));
            }
        }

        mFailedNames = failedBefore;
        return read;
    }

    // ---- How a building looks

    // Reads the keys of `buildings` that say how a building looks into `read`, with the names of
    // `in`.
    void ReadLook(const RawDistrictKind& districtKind, const Scope& in, DistrictKind& read) {
        const auto colour = [&](std::size_t key, std::vector<std::string_view> words) {
            Cases<WordOrShares<std::size_t>> cases;
            if (const std::optional<Entry>& entry = districtKind.mLook.at(key)) {
                cases = ReadCases<WordOrShares<std::size_t>>(
                    *entry->mNode, entry->mPath, in,
                    [&](const toml::node& node, const std::string& path, const Scope& scope) {
                        return ReadColour(node, path, scope, kBuildingsKeys.at(key), words);
                    });
            }
            return cases;
        };
        const auto size = [&](std::size_t key, Lowest lowest) {
            Cases<Calculation> cases;
            if (const std::optional<Entry>& entry = districtKind.mLook.at(key)) {
                cases = ReadCases<Calculation>(
                    *entry->mNode, entry->mPath, in,
                    [&](const toml::node& node, const std::string& path, const Scope& scope) {
                        return ReadNumberFrom(node, path, scope, kBuildingsKeys.at(key), lowest);
                    });
            }
            return cases;
        };
        const std::vector<std::string_view> walls = ColourNames(ColourUse::Walls);
        const std::vector<std::string_view> roofs = ColourNames(ColourUse::Roofs);
        const std::vector<std::string_view> frames(kFrameColours.begin(), kFrameColours.end());
        read.mWallColour = colour(LookKey("wall_colour"), walls);
        read.mGroundFloorColour = colour(LookKey("ground_floor_colour"), walls);
        read.mRoofColour = colour(LookKey("roof_colour"), roofs);
        read.mUpperRoofColour = colour(LookKey("upper_roof_colour"), roofs);
        read.mFrameColour = colour(LookKey("frame_colour"), frames);
        read.mEavesOverhangM = size(LookKey("eaves_overhang"), Lowest::Zero);
        read.mPlinthHeightM = size(LookKey("plinth_height"), Lowest::Zero);
        read.mWindowWidthM = size(LookKey("window_width"), Lowest::AboveZero);
        read.mWindowHeightM = size(LookKey("window_height"), Lowest::AboveZero);
        read.mWindowSillM = size(LookKey("window_sill"), Lowest::Zero);
        read.mSetBackFloorM = size(LookKey("set_back_floor"), Lowest::Zero);
    }

    // A colour out of `words`, names of Colours(), or shares of them, as an index in Colours().
    // `key` is what the messages call the value. A colour of the program that isn't one of
    // `words` gets a message that names them, without a suggestion.
    std::optional<Located<WordOrShares<std::size_t>>>
    ReadColour(const toml::node& node, const std::string& path, const Scope& scope,
               std::string_view key, std::span<const std::string_view> words) {
        std::optional<Located<WordOrShares<std::size_t>>> read =
            ReadWordOrShares<std::size_t>(node, path, scope, key, words, true);
        if (read.has_value()) {
            if (auto* word = std::get_if<std::size_t>(&read->mValue)) {
                *word = FindColour(words[*word]).value_or(0);
            }
        }
        return read;
    }

    // ---- Cases

    // Reads a value: a list of cases, or a plain value that becomes one case. `readDo` reads what
    // a case gives, `do`, from a node and its path.
    template <class T, class ReadDo>
    Cases<T> ReadCases(const toml::node& node, const std::string& path, const Scope& scope,
                       ReadDo readDo) {
        const toml::array* list = node.as_array();
        if (list == nullptr) {
            std::optional<Located<T>> value = readDo(node, path, scope);
            if (!value.has_value()) {
                return {};
            }
            return {Case<T>{.mDo = std::move(*value)}};
        }
        if (list->empty()) {
            Report(PositionOf(node), path, "a list of cases needs at least one case");
        }
        Cases<T> cases;
        for (std::size_t i = 0; i < list->size(); ++i) {
            const toml::node& element = *list->get(i);
            const std::string casePath = Indexed(path, i);
            const toml::table* table = element.as_table();
            if (table == nullptr) {
                Report(PositionOf(element), casePath,
                       "a case is a table, such as `{ when = \"street.main\", do = ... }`");
                continue;
            }
            CheckKeys(*table, casePath, kCaseKeys);
            Case<T> read;
            bool complete = true;
            if (const toml::node* when = table->get("when")) {
                read.mWhen = ReadConditionValue(*when, Join(casePath, "when"), scope);
                complete = complete && read.mWhen.has_value();
            }
            if (const toml::node* chance = table->get("chance")) {
                read.mChance = ReadChance(*chance, Join(casePath, "chance"), scope);
                complete = complete && read.mChance.has_value();
            }
            if (const toml::node* what = table->get("do")) {
                std::optional<Located<T>> value = readDo(*what, Join(casePath, "do"), scope);
                if (value.has_value()) {
                    read.mDo = std::move(*value);
                } else {
                    complete = false;
                }
            } else {
                Report(PositionOf(element), casePath, "a case needs `do`");
                complete = false;
            }
            if (complete) {
                cases.push_back(std::move(read));
            }
        }
        return cases;
    }

    std::optional<Located<Condition>>
    ReadConditionValue(const toml::node& node, const std::string& path, const Scope& scope) {
        const std::optional<Text> text = TextOf(node);
        if (!text.has_value()) {
            Report(PositionOf(node), path, "`when` must be a text with a condition");
            return std::nullopt;
        }
        return ReadText<Condition>(*text, path, [&scope](std::string_view condition) {
            return ReadCondition(condition, scope);
        });
    }

    std::optional<Located<Calculation>> ReadChance(const toml::node& node, const std::string& path,
                                                   const Scope& scope) {
        if (node.is_number()) {
            const std::optional<double> percent = ReadPercentage(node, path, "chance");
            if (!percent.has_value()) {
                return std::nullopt;
            }
            return Located<Calculation>{.mValue = Calculation{.mNumber = *percent},
                                        .mPosition = PositionOf(node)};
        }
        return ReadCalculationText(node, path, scope,
                                   "`chance` must be a percentage, or a text with a calculation");
    }

    // A calculation, or a number that becomes one.
    std::optional<Located<Calculation>>
    ReadCalculationValue(const toml::node& node, const std::string& path, const Scope& scope) {
        if (node.is_number()) {
            const std::optional<double> number = ReadNumber(node, path, "the value");
            if (!number.has_value()) {
                return std::nullopt;
            }
            return Located<Calculation>{.mValue = Calculation{.mNumber = *number},
                                        .mPosition = PositionOf(node)};
        }
        return ReadCalculationText(node, path, scope,
                                   "the value must be a number or a text with a calculation");
    }

    // A text with a calculation. `notText` is the message when the node is something else.
    std::optional<Located<Calculation>> ReadCalculationText(const toml::node& node,
                                                            const std::string& path,
                                                            const Scope& scope,
                                                            std::string_view notText) {
        const std::optional<Text> text = TextOf(node);
        if (!text.has_value()) {
            Report(PositionOf(node), path, std::string(notText));
            return std::nullopt;
        }
        return ReadText<Calculation>(*text, path, [&scope](std::string_view calculation) {
            return ReadCalculation(calculation, scope);
        });
    }

    // ---- The parts of a District Kind

    std::optional<ChoiceDefinition> ReadChoice(const Entry& entry, const std::vector<Choice>& all) {
        const std::size_t before = mMistakes.Count() + mHiddenCount;
        const toml::table* table = entry.mNode->as_table();
        if (table == nullptr) {
            Report(PositionOf(*entry.mNode), entry.mPath,
                   "a choice is a table with `per` and `from`");
            return std::nullopt;
        }
        CheckKeys(*table, entry.mPath, kChoiceKeys);
        ChoiceDefinition choice{.mName = entry.mName};
        const toml::node* per = table->get("per");
        const toml::node* from = table->get("from");
        for (const auto& [name, node] : {std::pair{"per", per}, std::pair{"from", from}}) {
            if (node == nullptr) {
                Report(PositionOf(*entry.mKey), entry.mPath,
                       std::format("the choice `{}` needs `{}`", entry.mName, name));
            }
        }
        if (from == nullptr) {
            return std::nullopt;
        }
        if (per != nullptr) {
            if (const std::optional<std::size_t> index =
                    ReadWordOf(*per, Join(entry.mPath, "per"), "per", kPers)) {
                choice.mPer = kPerValues.at(*index);
            }
        }
        // Without a valid `per`, `from` is still read, so that an earlier mistake in it is found.
        // ChoicePer::Building, the default, allows the most facts, so it adds no mistake of its
        // own.

        // A choice can't ask about another choice: all of them stay out.
        Scope scope{.mSliders = mSliders, .mChoices = all, .mFacts = FactsForChoice(choice.mPer)};
        bool mixed = false;
        choice.mFrom =
            ReadCases<Shares>(*from, Join(entry.mPath, "from"), scope,
                              [this, &choice, &mixed](const toml::node& node,
                                                      const std::string& path, const Scope& in) {
                                  std::optional<Located<Shares>> shares =
                                      ReadSharesValue(node, path, in);
                                  // Each case is checked as it is read, so a mix is found even when
                                  // a later case has a mistake of its own.
                                  if (shares.has_value() && !mixed) {
                                      mixed = !AddResults(choice, *shares, path);
                                  }
                                  return shares;
                              });
        // A choice with a hidden mistake lacks results, so the texts that name it would seem wrong.
        if (mMistakes.Count() + mHiddenCount != before) {
            return std::nullopt;
        }
        return choice;
    }

    // Adds the results of `shares` to those of `choice`. Reports and returns false at the first
    // result that is a number where the first result of the choice is a word, or the other way.
    bool AddResults(ChoiceDefinition& choice, const Located<Shares>& shares,
                    const std::string& path) {
        for (const Share& share : shares.mValue.mParts) {
            const bool word = std::holds_alternative<std::string>(share.mResult);
            if (!choice.mResults.empty() &&
                word != std::holds_alternative<std::string>(choice.mResults.front())) {
                Report(At(shares, share.mOffset), path,
                       std::format("the results of `{}` must be all numbers or all words, and "
                                   "`{}` is a {}",
                                   choice.mName, ResultText(share.mResult),
                                   word ? "word" : "number"));
                return false;
            }
            if (std::ranges::none_of(choice.mResults, [&share](const NumberOrWord& result) {
                    return SameResult(result, share.mResult);
                })) {
                choice.mResults.push_back(share.mResult);
            }
        }
        return true;
    }

    std::optional<Located<Shares>> ReadSharesValue(const toml::node& node, const std::string& path,
                                                   const Scope& scope) {
        const std::optional<Text> text = TextOf(node);
        if (!text.has_value()) {
            Report(PositionOf(node), path,
                   "a choice is picked from shares in a text, such as \"60%: brick | rest: "
                   "ochre\"");
            return std::nullopt;
        }
        return ReadText<Shares>(
            *text, path, [&scope](std::string_view shares) { return ReadShares(shares, scope); });
    }

    std::vector<BelongsCase> ReadBelongs(const Entry& entry, const Scope& scope) {
        std::vector<BelongsCase> cases;
        const toml::array* list = entry.mNode->as_array();
        if (list == nullptr) {
            Report(PositionOf(*entry.mNode), entry.mPath,
                   "`belongs` is a list of cases, such as `[{ when = \"rank is village\", share = "
                   "60 }]`");
            return cases;
        }
        for (std::size_t i = 0; i < list->size(); ++i) {
            const toml::node& element = *list->get(i);
            const std::string path = Indexed(entry.mPath, i);
            const toml::table* table = element.as_table();
            if (table == nullptr) {
                Report(PositionOf(element), path,
                       "a case of `belongs` is a table with `when` and `share`");
                continue;
            }
            CheckKeys(*table, path, kBelongsKeys);
            const toml::node* when = table->get("when");
            const toml::node* share = table->get("share");
            for (const auto& [name, node] : {std::pair{"when", when}, std::pair{"share", share}}) {
                if (node == nullptr) {
                    Report(PositionOf(element), path,
                           std::format("a case of `belongs` needs `{}`", name));
                }
            }
            if (when == nullptr || share == nullptr) {
                continue;
            }
            std::optional<Located<Condition>> condition =
                ReadConditionValue(*when, Join(path, "when"), scope);
            const std::optional<double> percent =
                ReadPercentage(*share, Join(path, "share"), "share");
            if (condition.has_value() && percent.has_value()) {
                cases.push_back(
                    BelongsCase{.mWhen = std::move(*condition),
                                .mShare = Located<double>{.mValue = *percent,
                                                          .mPosition = PositionOf(*share)}});
            }
        }
        return cases;
    }

    std::optional<Technique> ReadTechnique(const Entry& entry, const Scope& scope) {
        Technique technique;
        for (const auto& [key, node] : InFileOrder(*entry.mNode->as_table())) {
            const std::string path = Join(entry.mPath, key->str());
            TechniqueValue value{.mKey = std::string(key->str())};
            if (key->str() == "leftover") {
                value.mValue =
                    ReadCases<Value>(*node, path, scope,
                                     [this](const toml::node& what, const std::string& at,
                                            const Scope&) { return ReadLeftover(what, at); });
            } else {
                value.mValue = ReadCases<Value>(
                    *node, path, scope,
                    [this](const toml::node& what, const std::string& at, const Scope& in) {
                        return ReadTechniqueValue(what, at, in);
                    });
            }
            technique.mValues.push_back(std::move(value));
        }
        return technique;
    }

    // The place in `words` of the word that `node` holds, or none after a mistake, which says that
    // `key` is one of `words`.
    std::optional<std::size_t> ReadWordOf(const toml::node& node, const std::string& path,
                                          std::string_view key,
                                          std::span<const std::string_view> words) {
        const std::optional<std::string_view> word = node.value<std::string_view>();
        const auto found = word.has_value() ? std::ranges::find(words, *word) : words.end();
        if (found == words.end()) {
            Report(PositionOf(node), path,
                   WithSuggestion(std::format("`{}` is {}", key, OneOf(words)),
                                  word.has_value() ? SuggestName(*word, words) : std::nullopt));
            return std::nullopt;
        }
        return static_cast<std::size_t>(found - words.begin());
    }

    std::optional<Located<Value>> ReadLeftover(const toml::node& node, const std::string& path) {
        const std::optional<std::size_t> index = ReadWordOf(node, path, "leftover", kLeftovers);
        if (!index.has_value()) {
            return std::nullopt;
        }
        return Located<Value>{.mValue = WordValue(kLeftovers.at(*index)),
                              .mPosition = PositionOf(node)};
    }

    // A value of a technique: a number, a calculation, the bare name of a Slider or a choice, or a
    // plain word for the technique.
    std::optional<Located<Value>> ReadTechniqueValue(const toml::node& node,
                                                     const std::string& path, const Scope& scope) {
        if (node.is_number()) {
            const std::optional<double> number = ReadNumber(node, path, "the value");
            if (!number.has_value()) {
                return std::nullopt;
            }
            return Located<Value>{.mValue = NumberValue(*number), .mPosition = PositionOf(node)};
        }
        const std::optional<Text> text = TextOf(node);
        if (!text.has_value()) {
            Report(PositionOf(node), path, "a value is a number, a text or a list of cases");
            return std::nullopt;
        }
        const std::vector<Token> tokens = Tokenise(text->mText);
        if (tokens.size() == 2 && tokens[0].mKind == TokenKind::Keyword) {
            // A word of the notation, such as `around`, can't be a name, so alone it is a word for
            // the technique as well.
            return Located<Value>{.mValue = WordValue(tokens[0].mText),
                                  .mPosition = text->mPosition,
                                  .mExact = text->mExact};
        }
        if (tokens.size() == 2 && tokens[0].mKind == TokenKind::Name) {
            const std::string_view word = tokens[0].mText;
            Name name{.mText = std::string(word), .mOffset = tokens[0].mOffset};
            const auto slider = std::ranges::find(scope.mSliders, word, &Slider::mName);
            const auto choice = std::ranges::find(scope.mChoices, word, &Choice::mName);
            const auto located = [&text](Value value) {
                return Located<Value>{.mValue = std::move(value),
                                      .mPosition = text->mPosition,
                                      .mExact = text->mExact};
            };
            if (slider != scope.mSliders.end()) {
                name.mKind = NameKind::Slider;
                name.mIndex = static_cast<std::size_t>(slider - scope.mSliders.begin());
                return located(NameValue(std::move(name)));
            }
            if (choice != scope.mChoices.end() && choice->mAllowed) {
                name.mKind = NameKind::Choice;
                name.mIndex = static_cast<std::size_t>(choice - scope.mChoices.begin());
                return located(NameValue(std::move(name)));
            }
            // A word that is no known name is kept for the technique. A fact, or a choice that
            // can't be used here, is read as a calculation, which says what is wrong with it.
            if (choice == scope.mChoices.end() && FindFact(word) == nullptr &&
                word.find('.') == std::string_view::npos) {
                return located(WordValue(word));
            }
        }
        std::optional<Located<Calculation>> calculation =
            ReadText<Calculation>(*text, path, [&scope](std::string_view value) {
                return ReadCalculation(value, scope);
            });
        if (!calculation.has_value()) {
            return std::nullopt;
        }
        return Located<Value>{.mValue = CalculationValue(std::move(calculation->mValue)),
                              .mPosition = calculation->mPosition,
                              .mExact = calculation->mExact};
    }

    // The storeys: a calculation, or shares whose results are numbers.
    std::optional<Located<Storeys>> ReadStoreys(const toml::node& node, const std::string& path,
                                                const Scope& scope) {
        const std::optional<Text> text = TextOf(node);
        if (!text.has_value() || text->mText.find(':') == std::string_view::npos) {
            std::optional<Located<Calculation>> calculation =
                ReadCalculationValue(node, path, scope);
            if (!calculation.has_value()) {
                return std::nullopt;
            }
            return Located<Storeys>{.mValue = std::move(calculation->mValue),
                                    .mPosition = calculation->mPosition,
                                    .mExact = calculation->mExact};
        }
        std::optional<Located<Shares>> shares = ReadText<Shares>(
            *text, path, [&scope](std::string_view value) { return ReadShares(value, scope); });
        if (!shares.has_value()) {
            return std::nullopt;
        }
        for (const Share& share : shares->mValue.mParts) {
            if (const std::string* word = std::get_if<std::string>(&share.mResult)) {
                Report(At(*shares, share.mOffset), path,
                       std::format("the results of `storeys` must be numbers, and `{}` is a word",
                                   *word));
                return std::nullopt;
            }
        }
        return Located<Storeys>{.mValue = std::move(shares->mValue),
                                .mPosition = shares->mPosition,
                                .mExact = shares->mExact};
    }

    // A word out of `words`, or shares whose results are all such words. `key` is what the
    // messages call the value. The words of Word follow the order of `words`.
    template <class Word>
    std::optional<Located<WordOrShares<Word>>>
    ReadWordOrShares(const toml::node& node, const std::string& path, const Scope& scope,
                     std::string_view key, std::span<const std::string_view> words,
                     bool colours = false) {
        // A colour of the program that `words` lack is no typo, so it gets no suggestion.
        const auto otherColour = [&](std::string_view word) -> std::optional<std::string> {
            if (!colours || !FindColour(word).has_value()) {
                return std::nullopt;
            }
            return std::format("`{}` is no colour for `{}`, which is {}", word, key, OneOf(words));
        };
        const std::string expected =
            std::format("`{}` is {}, or shares of these words", key, OneOf(words));
        const std::optional<Text> text = TextOf(node);
        if (!text.has_value()) {
            Report(PositionOf(node), path, expected);
            return std::nullopt;
        }
        if (text->mText.find(':') == std::string_view::npos) {
            const auto found = std::ranges::find(words, text->mText);
            if (found == words.end()) {
                const std::optional<std::string> other = otherColour(text->mText);
                Report(PositionOf(node), path,
                       other.has_value()
                           ? *other
                           : WithSuggestion(expected, SuggestName(text->mText, words)));
                return std::nullopt;
            }
            return Located<WordOrShares<Word>>{.mValue = static_cast<Word>(found - words.begin()),
                                               .mPosition = text->mPosition,
                                               .mExact = text->mExact};
        }
        std::optional<Located<Shares>> shares = ReadText<Shares>(
            *text, path, [&scope](std::string_view value) { return ReadShares(value, scope); });
        if (!shares.has_value()) {
            return std::nullopt;
        }
        for (const Share& share : shares->mValue.mParts) {
            const std::string* word = std::get_if<std::string>(&share.mResult);
            if (word == nullptr) {
                Report(At(*shares, share.mOffset), path,
                       std::format("the results of `{}` must be words, and `{}` is a number", key,
                                   ResultText(share.mResult)));
                return std::nullopt;
            }
            if (std::ranges::find(words, *word) == words.end()) {
                if (const std::optional<std::string> other = otherColour(*word)) {
                    Report(At(*shares, share.mOffset), path, *other);
                    return std::nullopt;
                }
                Report(At(*shares, share.mOffset), path,
                       WithSuggestion(std::format("`{}` is no result for `{}`, which is {}", *word,
                                                  key, OneOf(words)),
                                      SuggestName(*word, words)));
                return std::nullopt;
            }
        }
        return Located<WordOrShares<Word>>{.mValue = std::move(shares->mValue),
                                           .mPosition = shares->mPosition,
                                           .mExact = shares->mExact};
    }

    // A calculation, or a plain number that may stand in a text and is not below `lowest`, such as
    // the slope of a roof or a height. `key` is what the message calls it.
    std::optional<Located<Calculation>> ReadNumberFrom(const toml::node& node,
                                                       const std::string& path, const Scope& scope,
                                                       std::string_view key, Lowest lowest) {
        std::optional<Located<Calculation>> read = ReadCalculationValue(node, path, scope);
        if (!read.has_value() || read->mValue.mKind != CalculationKind::Number) {
            return read;
        }
        const double number = read->mValue.mNumber;
        if (!IsAtLeast(number, lowest)) {
            Report(PositionOf(node), path,
                   std::format("`{}` must be {}, not {}", key,
                               lowest == Lowest::AboveZero ? "above 0" : "at least 0",
                               NumberText(number)));
            return std::nullopt;
        }
        return read;
    }

    std::vector<RuleDefinition> ReadRules(const std::vector<Entry>& entries, const Scope& scope) {
        std::vector<RuleDefinition> rules;
        for (const Entry& entry : entries) {
            RuleDefinition rule{
                .mName = entry.mName,
                .mCases = ReadCases<Rule>(
                    *entry.mNode, entry.mPath, scope,
                    [this](const toml::node& node, const std::string& path, const Scope& in) {
                        return ReadRuleValue(node, path, in);
                    })};
            // After a mistake, cases may be missing, but then the file isn't read at all.
            for (std::size_t i = 0; i < rule.mCases.size(); ++i) {
                rule.mCaseKeyPaths.push_back(
                    entry.mNode->is_array() ? Join(Indexed(entry.mPath, i), "do") : entry.mPath);
            }
            rules.push_back(std::move(rule));
        }
        return rules;
    }

    std::optional<Located<Rule>> ReadRuleValue(const toml::node& node, const std::string& path,
                                               const Scope& scope) {
        const std::optional<Text> text = TextOf(node);
        if (!text.has_value()) {
            Report(PositionOf(node), path,
                   node.is_number() ? "a rule is a text, such as \"Court\", not a number"
                                    : "a rule is a text, such as \"Court\", or a list of cases");
            return std::nullopt;
        }
        return ReadText<Rule>(*text, path,
                              [&scope](std::string_view rule) { return ReadRule(rule, scope); });
    }

    // How many Main Buildings fit: a plain number above 0, or none after a mistake.
    std::optional<MainBuildingsFit> ReadMainBuildingsFit(const Entry& entry) {
        const toml::node& node = *entry.mNode;
        if (node.is_array()) {
            Report(PositionOf(node), entry.mPath,
                   std::format("`{}` is one plain number, not a list of cases", entry.mName));
            return std::nullopt;
        }
        if (node.is_string()) {
            Report(PositionOf(node), entry.mPath,
                   std::format("`{}` is a plain number, not a text", entry.mName));
            return std::nullopt;
        }
        const std::optional<double> number = ReadNumber(node, entry.mPath, entry.mName);
        if (!number.has_value()) {
            return std::nullopt;
        }
        if (*number <= 0.0) {
            Report(PositionOf(node), entry.mPath,
                   std::format("`{}` must be above 0, not {}", entry.mName, NumberText(*number)));
            return std::nullopt;
        }
        return MainBuildingsFit{
            .mPer = entry.mName == kPer100M ? MainBuildingsPer::HundredMetresOfStreetFront
                                            : MainBuildingsPer::HectareOfBlocks,
            .mCount = Located<double>{.mValue = *number, .mPosition = PositionOf(node)}};
    }

    // A line of `amenities`, or none after a mistake in it.
    std::optional<AmenityDefinition> ReadAmenity(const Entry& entry, const Scope& scope) {
        const std::size_t before = mMistakes.Count() + mHiddenCount;
        AmenityDefinition amenity{.mName = entry.mName, .mPosition = PositionOf(*entry.mKey)};
        const std::span<const std::string_view> names = AmenityNames();
        const auto kind = std::ranges::find(names, entry.mName);
        if (kind == names.end()) {
            Report(amenity.mPosition, entry.mPath,
                   WithSuggestion(std::format("no Amenity called `{}`", entry.mName),
                                  SuggestName(entry.mName, names)));
        } else {
            amenity.mKind = static_cast<AmenityKind>(kind - names.begin());
        }
        const toml::table* table = entry.mNode->as_table();
        if (table == nullptr) {
            Report(PositionOf(*entry.mNode), entry.mPath,
                   "an Amenity is a table, such as `{ one_per = 300, where = \"side_street\" }`");
            return std::nullopt;
        }
        CheckKeys(*table, entry.mPath, kAmenityKeys);
        const bool church = kind != names.end() && amenity.mKind == AmenityKind::Church;
        if (kind != names.end() && !church) {
            for (const auto& [key, node] : InFileOrder(*table)) {
                if (std::ranges::find(kTowerKeys, key->str()) != kTowerKeys.end()) {
                    Report(PositionOf(*key), Join(entry.mPath, key->str()),
                           std::format("only `church` can have `{}`", key->str()));
                }
            }
        }
        if (const toml::node* onePer = table->get("one_per")) {
            const std::string path = Join(entry.mPath, "one_per");
            const std::optional<double> number = ReadNumber(*onePer, path, "one_per");
            if (number.has_value() && *number <= 0.0) {
                Report(PositionOf(*onePer), path,
                       std::format("`one_per` must be above 0, not {}", NumberText(*number)));
            } else if (number.has_value()) {
                amenity.mOnePer =
                    Located<double>{.mValue = *number, .mPosition = PositionOf(*onePer)};
            }
        }
        if (const toml::node* atMost = table->get("at_most")) {
            const toml::value<std::int64_t>* whole = atMost->as_integer();
            if (whole == nullptr || whole->get() <= 0) {
                Report(PositionOf(*atMost), Join(entry.mPath, "at_most"),
                       "`at_most` must be a whole number above 0");
            } else {
                amenity.mAtMost =
                    Located<std::int64_t>{.mValue = whole->get(), .mPosition = PositionOf(*atMost)};
            }
        }
        if (const toml::node* where = table->get("where")) {
            if (const std::optional<std::size_t> index =
                    ReadWordOf(*where, Join(entry.mPath, "where"), "where", kAmenityWhereWords)) {
                amenity.mWhere = Located<AmenityWhere>{.mValue = kAmenityWhereValues.at(*index),
                                                       .mPosition = PositionOf(*where)};
            }
        } else {
            Report(amenity.mPosition, entry.mPath,
                   std::format("the Amenity `{}` needs `where`", entry.mName));
        }
        if (const toml::node* when = table->get("when")) {
            amenity.mWhen = ReadConditionValue(*when, Join(entry.mPath, "when"), scope);
        }
        const auto readSize = [&](std::string_view name, Cases<Calculation>& target) {
            if (const toml::node* node = table->get(name)) {
                target = ReadCases<Calculation>(
                    *node, Join(entry.mPath, name), scope,
                    [this](const toml::node& value, const std::string& path, const Scope& in) {
                        return ReadCalculationValue(value, path, in);
                    });
            }
        };
        readSize("width", amenity.mWidthM);
        readSize("length", amenity.mLengthM);
        readSize("area", amenity.mAreaSquareM);
        if (church) {
            readSize("tower_height", amenity.mTowerHeightM);
            if (const toml::node* top = table->get("tower_top")) {
                amenity.mTowerTop = ReadCases<WordOrShares<TowerTop>>(
                    *top, Join(entry.mPath, "tower_top"), scope,
                    [this](const toml::node& node, const std::string& path, const Scope& in) {
                        return ReadWordOrShares<TowerTop>(node, path, in, "tower_top", kTowerTops);
                    });
            }
        }
        if (mMistakes.Count() + mHiddenCount != before) {
            return std::nullopt;
        }
        return amenity;
    }

    Lines mLines;
    const toml::table& mRoot;
    Mistakes mMistakes;
    // The Sliders as the notation sees them, in file order.
    std::vector<Slider> mSliders;
    // The Sliders, and while a District Kind is read its choices, that have mistakes of their own.
    std::vector<std::string> mFailedNames;
    // How many mistakes were not reported, because their text names one of mFailedNames.
    std::size_t mHiddenCount = 0;
};

} // namespace

std::span<const std::string_view> TowerTopNames() noexcept {
    return kTowerTops;
}

const Cases<Value>* CasesOf(const Technique& technique, std::string_view key) noexcept {
    const auto found = std::ranges::find(technique.mValues, key, &TechniqueValue::mKey);
    return found == technique.mValues.end() ? nullptr : &found->mValue;
}

const Cases<Value>* CasesOf(const std::optional<Technique>& technique,
                            std::string_view key) noexcept {
    return technique.has_value() ? CasesOf(*technique, key) : nullptr;
}

Result<RuleFile> ReadRuleFile(std::string_view text) noexcept {
    // toml++ sees nothing of a key with too many parts behind the ones it may have.
    const std::optional<LongKey> longKey = FindLongKey(text);
    const toml::parse_result parsed =
        toml::parse(longKey.has_value() ? text.substr(0, longKey->mCut) : text);
    std::optional<Error> mistake;
    if (!parsed) {
        const toml::parse_error& error = parsed.error();
        const FilePosition position = PositionOf(error.source().begin);
        mistake = Mistake({.mLine = std::max(position.mLine, std::int32_t{1}),
                           .mColumn = std::max(position.mColumn, std::int32_t{1})},
                          "", std::format("the file is not valid TOML: {}", error.description()));
    }
    if (longKey.has_value()) {
        // A mistake of TOML before the key comes first. One behind its start only says that the
        // file ends there.
        const FilePosition start = PositionAt(text, longKey->mStart);
        if (!mistake.has_value() || !Before({mistake->mLine, mistake->mColumn}, start)) {
            mistake = Mistake(start, "", std::format("a key has at most {} parts", kMostKeyParts));
        }
    }
    if (mistake.has_value()) {
        return Unexpected(std::move(*mistake));
    }
    return FileReader(text, parsed.table()).Read();
}

} // namespace CityGrammar::Detail
