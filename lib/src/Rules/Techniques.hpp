#pragma once

#include <cstdint>
#include <span>
#include <string_view>

// The techniques that the `streets` and the `lots` of a District Kind can name, and the values each
// of them takes. It is a table in the code, as Facts() and Shapes() are, because each new technique
// adds to it. Where a technique is built, in Growth/Growth.cpp or Lots/Lots.cpp, the table says
// what that code asks for, and tests keep the two in step. Whether a technique is built isn't the
// table's business: making a Settlement says that.

namespace CityGrammar::Detail {

/// The table of a District Kind in a Rule File that names a technique. The glossary's Section has
/// no streets, so this isn't called one.
enum class TechniqueTable : std::uint8_t {
    /// `streets`: how its streets are laid out.
    Streets,
    /// `lots`: how its Blocks are cut into Lots.
    Lots,
};

/// What a value of a technique is.
enum class TechniqueValueKind : std::uint8_t {
    /// A number, a length in metres where it is one. A Slider in any unit is one.
    Number,
    /// A percentage, from 0 to 100. A Slider has to be one in percent.
    Percentage,
    /// One of the words of TechniqueKey::mWords.
    Word,
};

/// A value that a technique takes, such as `width` of `strips`.
struct TechniqueKey {
    /// Its key, such as "width".
    std::string_view mKey;
    /// What it is.
    TechniqueValueKind mKind;
    /// Whether the technique needs it.
    bool mNeeded;
    /// The lowest plain number it takes, for TechniqueValueKind::Number and Percentage.
    double mLowest = 0.0;
    /// Whether a plain number has to lie above mLowest, rather than at least at it.
    bool mAboveLowest = false;
    /// Whether a plain number has to be whole, such as a count.
    bool mWhole = false;
    /// The words it can be, for TechniqueValueKind::Word, and empty otherwise.
    std::span<const std::string_view> mWords = {};
    /// The key that has to stand beside it, or empty.
    std::string_view mWith = {};
    /// The key that can't stand beside it, or empty. Only one of the two names the other.
    std::string_view mNotWith = {};
    /// Whether it has to be one plain word, for TechniqueValueKind::Word, because the code that
    /// reads it takes no choice and no list of cases.
    bool mPlainWord = false;
};

/// A technique of `streets` or `lots`, such as `strips`.
struct TechniqueDefinition {
    /// Its name, the word of `technique`, such as "strips".
    std::string_view mName;
    /// The table that names it.
    TechniqueTable mTable;
    /// The values it takes besides `technique`, in the order a Rule File usually writes them.
    std::span<const TechniqueKey> mKeys;
    /// Whether its District Kind needs `main_buildings_per_100_m` rather than
    /// `main_buildings_per_hectare`, because Growth lays it out by the street front.
    bool mNeedsPer100M;
};

/// Every technique, each once: those of `streets`, then those of `lots`.
[[nodiscard]] std::span<const TechniqueDefinition> Techniques() noexcept;

/// The technique called `name`, in any table, or null when there is none.
[[nodiscard]] const TechniqueDefinition* FindTechnique(std::string_view name) noexcept;

/// The value `key` of `technique`, or null when it takes none called so.
[[nodiscard]] const TechniqueKey* FindTechniqueKey(const TechniqueDefinition& technique,
                                                   std::string_view key) noexcept;

/// The name of `table` in a Rule File: "streets" or "lots".
[[nodiscard]] std::string_view TableName(TechniqueTable table) noexcept;

/// What `table` says, for a message: "how its streets are laid out" or "how its Blocks are cut
/// into Lots".
[[nodiscard]] std::string_view TablePurpose(TechniqueTable table) noexcept;

} // namespace CityGrammar::Detail
