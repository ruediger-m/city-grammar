#pragma once

#include "Rules/Facts.hpp"
#include "Rules/Notation.hpp"
#include "Rules/TomlInput.hpp"

#include <CityGrammar/Result.hpp>

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

// Reads the whole text of a Rule File, a TOML file (ADR 0006), into data that the generation steps
// can use, with every text of the notation read into its tree. Nothing here carries a rule out.
//
// A mistake comes back as an Error with ErrorCode::RuleFileInvalid, a sentence in mMessage, the key
// path in mKeyPath, dotted and with indexes from 0, such as "tenements.placement.Yard[0].chance",
// and mLine and mColumn counted from 1, the column in characters. A mistake in the TOML itself wins
// over all others, then a mistake in `format`, and then the first mistake in the file, by line and
// then column. Two mistakes hide others, which may only follow from them: a wrong `based_on` hides
// the others of its District Kind, and a Slider or choice with a mistake hides those of the texts
// that name it, even when these stand before it.
//
// The trees refer to names by index, as Notation.hpp says: a Slider to RuleFile::mSliders, a choice
// to DistrictKind::mChoices, and a rule to the rules of its section in the same DistrictKind.

namespace CityGrammar::Detail {

/// A value of the file, read into T, with where it stands.
template <class T>
struct Located {
    /// The value.
    T mValue = {};
    /// For a text, its first character after the opening quote when mExact holds, and its opening
    /// quote otherwise. For a number, the number.
    FilePosition mPosition = {};
    /// Whether the text stands on one line as it is, without escapes and not in triple quotes, so
    /// that the code point at offset n in its tree stands at mPosition.mColumn + n. Always false
    /// for a number.
    bool mExact = false;
};

/// One case of a value: `do`, maybe with `when` and `chance`. The first case that applies wins.
template <class T>
struct Case {
    /// The condition under which the case applies, if any.
    std::optional<Located<Condition>> mWhen = std::nullopt;
    /// The chance in percent, from 0 to 100, that the case applies, if any. A number in the file
    /// becomes a calculation of that number.
    std::optional<Located<Calculation>> mChance = std::nullopt;
    /// What the case gives.
    Located<T> mDo = {};
};

/// A value: its cases in file order. A plain value in the file becomes one case with neither
/// `when` nor `chance`.
template <class T>
using Cases = std::vector<Case<T>>;

/// The unit of a Slider, the limits and the label it shows, and the value it has.
struct SliderDefinition {
    /// Its name, such as "rear_share".
    std::string mName = {};
    /// Its value, in its unit.
    double mValue = 0.0;
    /// The smallest value it can take, in its unit: at least 0.
    double mMin = 0.0;
    /// The largest value it can take, in its unit: at least mMin, and at most 100 for percent.
    double mMax = 0.0;
    /// How far one step of dragging moves it, in its unit: above 0.
    double mStep = 0.0;
    /// Its unit.
    SliderUnit mUnit = SliderUnit::Metres;
    /// What it is called where it can be dragged.
    std::string mLabel = {};
    /// Where its name stands.
    FilePosition mPosition = {};
    /// Where the number of its `value` stands, so that MoveSlider can write another one there.
    FilePosition mValuePosition = {};
};

/// What a value of `streets` or `lots` is.
enum class ValueKind : std::uint8_t {
    /// A number: Value::mNumber.
    Number,
    /// A calculation: Value::mCalculation.
    Calculation,
    /// The bare name of a Slider or a choice, whatever its results: Value::mName.
    Name,
    /// A single word that is no known name, kept for the technique: Value::mWord.
    Word,
};

/// A value of `streets` or `lots`, such as `depth = 60` or `width = "lot_width"`.
struct Value {
    /// What it is.
    ValueKind mKind = ValueKind::Number;
    /// The number, for ValueKind::Number.
    double mNumber = 0.0;
    /// The calculation, for ValueKind::Calculation.
    Calculation mCalculation = {};
    /// The Slider or choice, for ValueKind::Name.
    Name mName = {};
    /// The word, for ValueKind::Word.
    std::string mWord = {};
};

/// One value of a technique, such as `width` of `lots`.
struct TechniqueValue {
    /// Its key, such as "width", or "technique" for the technique's name.
    std::string mKey = {};
    /// Where its key stands.
    FilePosition mPosition = {};
    /// Its value.
    Cases<Value> mValue = {};
};

/// The `streets` or the `lots` of a District Kind: a technique and its values. Neither the names
/// of techniques nor those of their values are checked yet. `leftover`, where it stands, is the
/// word `green`, `join` or `cut`.
struct Technique {
    /// The values in file order, `technique` among them.
    std::vector<TechniqueValue> mValues = {};
};

/// One case of `belongs`.
struct BelongsCase {
    /// When the District Kind belongs, by the facts for everywhere and the Sliders.
    Located<Condition> mWhen = {};
    /// The share of the Main Buildings of a Phase it then takes, not of its land, in percent from 0
    /// to 100.
    Located<double> mShare = {};
};

/// What a choice is picked once for. The number is a word of every Choice's roll, so the list is
/// append-only: a new value goes at the end, and none is reused or renumbered, because that changes
/// every Settlement.
enum class ChoicePer : std::uint8_t {
    /// Each building.
    Building = 0,
    /// Each Lot.
    Lot = 1,
    /// Each two paired Lots together.
    Pair = 2,
    /// Each Block.
    Block = 3,
    /// Each District.
    District = 4,
};

/// A choice of a District Kind, such as `colour`.
struct ChoiceDefinition {
    /// Its name.
    std::string mName = {};
    /// What it is picked once for.
    ChoicePer mPer = ChoicePer::Building;
    /// The shares it is picked from.
    Cases<Shares> mFrom = {};
    /// All results of all its shares, each once, in file order: all numbers or all words.
    std::vector<NumberOrWord> mResults = {};
};

/// A rule of a section, with its name.
struct RuleDefinition {
    /// Its name, such as "Yard".
    std::string mName = {};
    /// Its cases, each with a rule.
    Cases<Rule> mCases = {};
    /// For each case, the key path of its rule, such as "tenements.placement.Yard[2].do", or
    /// "tenements.placement.Lot" for a plain value, so that a mistake found while carrying it out
    /// can say where it is.
    std::vector<std::string> mCaseKeyPaths = {};
};

/// Where an Amenity goes.
enum class AmenityWhere : std::uint8_t {
    /// `centre`: at the Centre.
    Centre,
    /// `main_street`: on a Main Street.
    MainStreet,
    /// `side_street`: on a street that is no Main Street.
    SideStreet,
    /// `corner`: on a corner.
    Corner,
    /// `square`: on a square.
    Square,
    /// `park`: by a park.
    Park,
    /// `outer_edge`: at the outer edge of the Settlement.
    OuterEdge,
    /// `field_side`: on the side towards the fields.
    FieldSide,
};

/// What stands on top of a church tower's walls.
enum class TowerTop : std::uint8_t {
    /// `saddle_roof`: a roof that slopes on two sides.
    SaddleRoof,
    /// `pyramid`
    Pyramid,
    /// `onion`
    Onion,
    /// `spire`
    Spire,
};

/// The names of the tops of church towers in a Rule File, such as "spire", in the order of
/// TowerTop.
[[nodiscard]] std::span<const std::string_view> TowerTopNames() noexcept;

/// A word of the file, read into `Word`, or shares whose results are all such words, still as
/// they stand in the file.
template <class Word>
using WordOrShares = std::variant<Word, Shares>;

/// A line of `amenities`: how many of one Amenity a District Kind gets, where, and how big.
/// Without `one_per` and `at_most`, each Phase gets one. With both, `at_most` limits what `one_per`
/// asks for.
struct AmenityDefinition {
    /// Which Amenity it is.
    AmenityKind mKind = AmenityKind::Green;
    /// Its name, such as "market_hall".
    std::string mName = {};
    /// Where its name stands.
    FilePosition mPosition = {};
    /// One is due for this many Main Buildings, above 0. The whole Settlement counts: each Phase
    /// adds its part, and what older Phases already have is taken off.
    std::optional<Located<double>> mOnePer = std::nullopt;
    /// How many the whole Settlement has at most, older Phases included: above 0.
    std::optional<Located<std::int64_t>> mAtMost = std::nullopt;
    /// Where it goes.
    Located<AmenityWhere> mWhere = {};
    /// When the District Kind has it at all, by the facts for everywhere and the Sliders.
    std::optional<Located<Condition>> mWhen = std::nullopt;
    /// Its width in metres, empty when the file says nothing.
    Cases<Calculation> mWidthM = {};
    /// Its length in metres, empty when the file says nothing.
    Cases<Calculation> mLengthM = {};
    /// Its area in square metres, empty when the file says nothing.
    Cases<Calculation> mAreaSquareM = {};
    /// For a church, the height of the tower's walls in metres, without its top. Empty when the
    /// file says nothing, and always for other Amenities.
    Cases<Calculation> mTowerHeightM = {};
    /// For a church, what stands on top of its tower. Empty when the file says nothing, and always
    /// for other Amenities.
    Cases<WordOrShares<TowerTop>> mTowerTop = {};
};

/// What a count of Main Buildings that fit is counted on.
enum class MainBuildingsPer : std::uint8_t {
    /// `main_buildings_per_100_m`: 100 m of street front. A Block has a front on each of its sides
    /// that lies on a street.
    HundredMetresOfStreetFront,
    /// `main_buildings_per_hectare`: a hectare of Blocks, without the streets.
    HectareOfBlocks,
};

/// How many Main Buildings of a District Kind fit, so that Growth can tell how much land a Phase
/// takes before any Lot exists.
struct MainBuildingsFit {
    /// What they are counted on.
    MainBuildingsPer mPer = MainBuildingsPer::HundredMetresOfStreetFront;
    /// How many fit on it: a plain number above 0.
    Located<double> mCount = {};
};

/// The lowest number that a key allows, in the file and as what a calculation gives.
enum class Lowest : std::uint8_t {
    /// Any number above 0, such as a slope or the width of a window.
    AboveZero,
    /// 0 and any number above, such as a height.
    Zero,
};

/// Whether `number` is not below `lowest`.
[[nodiscard]] constexpr bool IsAtLeast(double number, Lowest lowest) noexcept {
    return lowest == Lowest::AboveZero ? number > 0.0 : number >= 0.0;
}

/// The number of storeys: a calculation, or shares whose results are all numbers.
using Storeys = std::variant<Calculation, Shares>;

/// A District Kind with everything it takes over from its `based_on`.
///
/// A new value that may name a Slider, a choice or a fact also goes into WalkAlwaysCounted in
/// Rules/Sliders.cpp, or DistrictKindsUsing and AsksAboutRegion miss it.
struct DistrictKind {
    /// Its name, such as "tenements".
    std::string mName = {};
    /// Where its name first stands, as a key of the file.
    FilePosition mPosition = {};
    /// The name of the District Kind it is based on, or empty.
    std::string mBasedOn = {};
    /// Where it belongs, empty when the file says nothing.
    std::vector<BelongsCase> mBelongs = {};
    /// How its streets are laid out, if the file says.
    std::optional<Technique> mStreets = std::nullopt;
    /// How its Blocks are cut into Lots, if the file says.
    std::optional<Technique> mLots = std::nullopt;
    /// Its choices: those it takes over in their order, then its own.
    std::vector<ChoiceDefinition> mChoices = {};
    /// How many Main Buildings fit, if the file says. A District Kind with `based_on` takes it over
    /// unless it has one of the two keys itself.
    std::optional<MainBuildingsFit> mMainBuildingsFit = std::nullopt;
    /// How many storeys its buildings have, empty when the file says nothing. It, mRoof,
    /// mRoofPitch and the four heights below may ask about the Sliders, the facts of Placement,
    /// `building.part`, and the choices but those per building, so that all buildings of a Lot can
    /// agree.
    Cases<Storeys> mStoreys = {};
    /// How many storeys its buildings have at most, empty when the file says nothing.
    Cases<Calculation> mStoreysAtMost = {};
    /// Which roof its buildings get, empty when the file says nothing. It is picked before
    /// mRoofPitch.
    Cases<WordOrShares<RoofKind>> mRoof = {};
    /// The slope of its roofs as a rise over a run, 1 for 45 degrees, empty when the file says
    /// nothing. A plain number in the file, also one in a text, is above 0. It counts only for
    /// gabled and hipped roofs.
    Cases<Calculation> mRoofPitch = {};
    /// How far the ground floor of its buildings lies above the street, in metres, empty when the
    /// file says nothing. A plain number in the file, also one in a text, is at least 0. So are
    /// those of the three heights below.
    Cases<Calculation> mBaseHeightM = {};
    /// The height of the ground floor of its buildings in metres, empty when the file says nothing.
    Cases<Calculation> mGroundFloorHeightM = {};
    /// The height of each storey of its buildings in metres, empty when the file says nothing.
    Cases<Calculation> mStoreyHeightM = {};
    /// The height of the wall between the top storey and the eaves of its buildings in metres,
    /// empty when the file says nothing.
    Cases<Calculation> mAtticHeightM = {};
    /// The colour of the walls of its buildings, empty when the file says nothing. Its words, and
    /// those of the four colours below, are indices in Colours(): a colour for walls here and in
    /// mGroundFloorColour, one for roofs in mRoofColour and mUpperRoofColour, and `white_frame` or
    /// `dark_frame` in mFrameColour. The keys of `[kind.buildings]` that say how a building looks,
    /// these and the six sizes below, may ask about the Sliders, all choices and the facts of
    /// Buildings but `storey.number`, `storey.top` and `wall.faces`.
    Cases<WordOrShares<std::size_t>> mWallColour = {};
    /// The colour of the walls of the ground floor, empty when the file says nothing.
    Cases<WordOrShares<std::size_t>> mGroundFloorColour = {};
    /// The colour of the roofs, empty when the file says nothing.
    Cases<WordOrShares<std::size_t>> mRoofColour = {};
    /// The colour of the flatter upper part of a mansard roof, and of the yard side and upper part
    /// of `steep_to_street`, empty when the file says nothing.
    Cases<WordOrShares<std::size_t>> mUpperRoofColour = {};
    /// The colour of the window frames, empty when the file says nothing.
    Cases<WordOrShares<std::size_t>> mFrameColour = {};
    /// How far the eaves stick out in metres, empty when the file says nothing. A plain number in
    /// the file, also one in a text, is at least 0, and so are those of mPlinthHeightM,
    /// mWindowSillM and mSetBackFloorM. Those of mWindowWidthM and mWindowHeightM are above 0.
    Cases<Calculation> mEavesOverhangM = {};
    /// The height of the stone base along the foot of the walls in metres, empty when the file
    /// says nothing.
    Cases<Calculation> mPlinthHeightM = {};
    /// The width of a window in metres, empty when the file says nothing.
    Cases<Calculation> mWindowWidthM = {};
    /// The height of a window in metres, empty when the file says nothing.
    Cases<Calculation> mWindowHeightM = {};
    /// How far the sill of a window lies above its floor in metres, empty when the file says
    /// nothing.
    Cases<Calculation> mWindowSillM = {};
    /// How far an extra floor on a flat roof is set back in metres, 0 for none, empty when the
    /// file says nothing.
    Cases<Calculation> mSetBackFloorM = {};
    /// The rules of Placement: those it takes over in their order, then its own.
    std::vector<RuleDefinition> mPlacementRules = {};
    /// The rules of Buildings: those it takes over in their order, then its own.
    std::vector<RuleDefinition> mBuildingsRules = {};
    /// Its Amenities: those it takes over in their order, then its own.
    std::vector<AmenityDefinition> mAmenities = {};
};

/// A Rule File, read.
struct RuleFile {
    /// The Era it builds.
    std::string mEra = {};
    /// Its Sliders in file order.
    std::vector<SliderDefinition> mSliders = {};
    /// Its District Kinds in file order: each where its table, or anything in it, first stands.
    std::vector<DistrictKind> mDistrictKinds = {};
};

/// A list of the keys or words that a Rule File can use in one place, such as the keys of a Slider.
struct KeysOrWords {
    /// Where they stand, as a sentence ends after "a name of": "the top of a Rule File".
    std::string_view mWhere;
    /// The keys or words, in the order the reader lists them in its messages.
    std::span<const std::string_view> mNames;
};

/// Every list of keys and words that ReadRuleFile knows besides the names of Facts.hpp, Colours()
/// and TowerTopNames(): the keys of each table and case, and the words of `per`, `leftover` and
/// `where`. The keys of `streets` and `lots` aren't among them, because the reader doesn't check
/// them.
[[nodiscard]] std::span<const KeysOrWords> KeysAndWords() noexcept;

/// The cases of the value `key` of `technique`, or null when it has none.
[[nodiscard]] const Cases<Value>* CasesOf(const Technique& technique,
                                          std::string_view key) noexcept;

/// The cases of the value `key` of `technique`, or null when it has none or there is no
/// `technique`, as the `streets` or the `lots` that a District Kind may lack.
[[nodiscard]] const Cases<Value>* CasesOf(const std::optional<Technique>& technique,
                                          std::string_view key) noexcept;

/// Whether the short sides of the Blocks of `kind` get no Lots: it has `lots` whose
/// `short_side_depth` gives the number 0 in every case.
[[nodiscard]] bool ShortSidesGetNoLots(const DistrictKind& kind) noexcept;

/// Whether the Blocks of `kind` stay whole as one Lot each: it has `whole_block` as the technique
/// of its `lots`, a plain word.
[[nodiscard]] bool CutsWholeBlocks(const DistrictKind& kind) noexcept;

/// Whether the `lots` of `kind` cut the sides of its Blocks by draws, as the village edge does:
/// `strips` with `semi_detached` (AddLots in Lots/Lots.hpp).
[[nodiscard]] bool CutByDraws(const DistrictKind& kind) noexcept;

/// The District Kind of `file` whose name is `name`, or null when `file` has none of that name.
/// DistrictKindIndex gives its index.
[[nodiscard]] const DistrictKind* DistrictKindNamed(const RuleFile& file,
                                                    std::string_view name) noexcept;

/// The index in RuleFile::mDistrictKinds of `kind`, which must be one of `file`'s District Kinds,
/// such as one that DistrictKindNamed found.
[[nodiscard]] std::size_t DistrictKindIndex(const RuleFile& file,
                                            const DistrictKind& kind) noexcept;

/// The word of the value whose cases are `cases` when it is one plain word: a single case with no
/// `when` and no `chance` whose value is a word. None when it is anything else or `cases` is null.
[[nodiscard]] std::optional<std::string_view> PlainWord(const Cases<Value>* cases) noexcept;

/// Reads the text of a Rule File, which the host has read from its file. Returns
/// ErrorCode::RuleFileInvalid for the first mistake, as the top of this file says.
[[nodiscard]] Result<RuleFile> ReadRuleFile(std::string_view text) noexcept;

/// Reads the texts of the Rule Files that a host passed in, in their order. Returns the mistake of
/// the first text that has one, as ReadRuleFile does, with the text's place in `texts` as
/// Error::mRuleFile.
[[nodiscard]] Result<std::vector<RuleFile>>
ReadRuleFiles(std::span<const std::string_view> texts) noexcept;

} // namespace CityGrammar::Detail
