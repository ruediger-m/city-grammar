#include "Export/SettlementGlb.hpp"

#include "Export/Glb.hpp"
#include "Geometry/Grid.hpp"
#include "Layout/Layout.hpp"
#include "Objects/GroundObjects.hpp"
#include "Plan/OriginValues.hpp"
#include "Rules/Colours.hpp"
#include "Rules/Facts.hpp"
#include "Settlement/SettlementAccess.hpp"
#include "fakes/FakeExecutors.hpp"
#include "unit/Export/GlbChecks.hpp"
#include "unit/Export/Json.hpp"
#include "unit/Growth/LinesVillages.hpp"
#include "unit/Objects/CornerLandLayouts.hpp"
#include "unit/Objects/GroundLayouts.hpp"
#include "unit/Objects/LinesLayouts.hpp"

#include <CityGrammar/Executor.hpp>
#include <CityGrammar/Export.hpp>
#include <CityGrammar/Plan.hpp>
#include <CityGrammar/Result.hpp>
#include <CityGrammar/RuleFiles.hpp>
#include <CityGrammar/Settlement.hpp>
#include <CityGrammar/SettlementSettings.hpp>

#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <format>
#include <limits>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace {

using CityGrammar::ErrorCode;
using CityGrammar::GlbDetail;
using CityGrammar::MakeGlb;
using CityGrammar::OriginValue;
using CityGrammar::Progress;
using CityGrammar::Result;
using CityGrammar::Settlement;
using CityGrammar::Step;
using CityGrammar::ThreadPool;
using CityGrammar::Detail::Footprint;
using CityGrammar::Detail::Layout;
using CityGrammar::Detail::NamePart;
using CityGrammar::Testing::StoppingExecutor;
using Bytes = std::vector<std::uint8_t>;
using Clock = std::chrono::steady_clock;

constexpr std::string_view kEra = "Pre-industrial";

// How soon a stopped export comes back after the flag is set: 0.1 s, as its ticket (#263) says.
constexpr std::chrono::milliseconds kStopWithin{100};
// How often a test measures that time before it counts as too long: a busy computer may hold up any
// one run, but a stop that is really slow is slow every time.
constexpr int kStopTries = 3;

// How far a building's zero point may lie from the middle of its Main Building, in metres.
constexpr double kStandsWithinM = 0.001;

constexpr std::array<GlbDetail, 3> kDetails = {GlbDetail::Simpler, GlbDetail::WallsAndRoofs,
                                               GlbDetail::Full};
constexpr std::array<std::uint64_t, 3> kSeeds = {1, 2, 3};

// A Settlement of the tests: its District Kind and the Main Buildings it asks for.
struct Case {
    std::string_view mKind;
    std::int64_t mMainBuildings = 0;
};

constexpr std::array<Case, 2> kCases = {Case{.mKind = "village", .mMainBuildings = 60},
                                        Case{.mKind = "grown_town", .mMainBuildings = 130}};

// The Godot endings of a node's name that make it something else than a plain object, from its
// importer of scenes. Godot first cuts off digits, spaces and dots at the end of the name, then
// looks for `-` or `_` and one of these at the end, or for `$` and one of these anywhere.
constexpr std::array<std::string_view, 14> kGodotEndings = {
    "noimp",   "col",   "convcol", "colonly", "convcolonly", "occ",   "occonly",
    "navmesh", "rigid", "vehicle", "wheel",   "loop",        "cycle", "anim"};

// Whether Godot 4.7 takes the name of a node for something special.
bool IsSpecialToGodot(std::string_view name) {
    std::string what(name);
    while (!what.empty() && ((what.back() >= '0' && what.back() <= '9') ||
                             static_cast<unsigned char>(what.back()) <= 32 || what.back() == '.')) {
        what.pop_back();
    }
    std::string lower;
    for (const char character : what) {
        lower += (character >= 'A' && character <= 'Z') ? static_cast<char>(character - 'A' + 'a')
                                                        : character;
    }
    return std::ranges::any_of(kGodotEndings, [&lower](std::string_view ending) {
        return lower.find("$" + std::string(ending)) != std::string::npos ||
               lower.ends_with("-" + std::string(ending)) ||
               lower.ends_with("_" + std::string(ending));
    });
}

std::string ShippedText(std::string_view era) {
    for (const CityGrammar::BuiltInRuleFile& file : CityGrammar::BuiltInRuleFiles()) {
        if (file.mEra == era) {
            return std::string(file.mText);
        }
    }
    return {};
}

// The Settlement of `kind` with `mainBuildings` and `seed`, from the Rule File `text` of the
// Pre-industrial Era and the others that ship.
Result<Settlement> MakeOne(std::string_view kind, std::int64_t mainBuildings, std::uint64_t seed,
                           const std::string& text, CityGrammar::Executor* executor) {
    std::vector<std::string_view> texts;
    for (const CityGrammar::BuiltInRuleFile& file : CityGrammar::BuiltInRuleFiles()) {
        texts.push_back(file.mEra == kEra ? std::string_view(text) : file.mText);
    }
    const CityGrammar::SettlementSettings settings{
        .mSeed = seed,
        .mBorough = false,
        .mRegion = CityGrammar::Region::CentreAndSouth,
        .mPhases = {CityGrammar::PhaseSettings{.mEra = std::string(kEra),
                                               .mMainBuildings = mainBuildings,
                                               .mDistrictKind = std::string(kind)}}};
    return CityGrammar::MakeSettlement(settings, texts, executor, nullptr);
}

ThreadPool& Pool() {
    static ThreadPool sPool(8);
    return sPool;
}

// The Settlement of `theCase` and `seed` with the Rule Files that ship, made once for all tests.
const Settlement& SettlementOf(const Case& theCase, std::uint64_t seed) {
    static std::map<std::pair<std::string_view, std::uint64_t>, Settlement> sMade;
    const auto key = std::pair(theCase.mKind, seed);
    auto found = sMade.find(key);
    if (found == sMade.end()) {
        Result<Settlement> settlement =
            MakeOne(theCase.mKind, theCase.mMainBuildings, seed, ShippedText(kEra), &Pool());
        EXPECT_TRUE(settlement.has_value());
        found = sMade.emplace(key, std::move(settlement).value()).first;
    }
    return found->second;
}

// The index in Layout::mFootprints of the Main Building of each building of the file, in the order
// of their numbers: each Footprint that is a Main Building, or belongs to none.
std::vector<std::uint32_t> MainsOf(const Layout& layout) {
    std::vector<std::uint32_t> mains;
    for (std::uint32_t i = 0; i < layout.mFootprints.size(); ++i) {
        const Footprint& footprint = layout.mFootprints[i];
        const std::optional<std::uint32_t> main = footprint.mMainBuilding;
        if (footprint.mPart == CityGrammar::Detail::BuildingPart::MainBuilding ||
            !main.has_value() ||
            layout.mFootprints[*main].mPart != CityGrammar::Detail::BuildingPart::MainBuilding) {
            mains.push_back(i);
        }
    }
    return mains;
}

// The JSON of the file, after GlbChecks has found nothing wrong with it.
Json::Value JsonOf(const Bytes& bytes) {
    std::vector<std::string> problems = GlbChecks::Problems(bytes);
    for (const std::string& problem : problems) {
        ADD_FAILURE() << problem;
    }
    std::optional<GlbChecks::GlbFile> file = GlbChecks::Split(bytes, problems);
    if (!file.has_value()) {
        ADD_FAILURE() << "the file can't be read";
        return {};
    }
    return std::move(file->mJson);
}

std::string TextOf(const Json::Value* value) {
    return value != nullptr && value->mKind == Json::Value::Kind::Text ? value->mText : "";
}

// The value of the extra value `name` of `object`, or nothing.
const Json::Value* ExtraOf(const Json::Value& object, std::string_view name) {
    const Json::Value* extras = object.Find("extras");
    return extras != nullptr ? extras->Find(name) : nullptr;
}

// Whether `name` is `word` and a number of `digits` digits after an `_`.
bool IsWordAndNumber(std::string_view name, std::string_view word, std::size_t digits) {
    if (!name.starts_with(word) || name.size() != word.size() + 1 + digits ||
        name[word.size()] != '_') {
        return false;
    }
    return std::ranges::all_of(name.substr(word.size() + 1),
                               [](char c) { return c >= '0' && c <= '9'; });
}

// The number at the end of a name, after its last `_`.
std::size_t NumberOf(std::string_view name) {
    std::size_t number = 0;
    for (const char c : name.substr(name.rfind('_') + 1)) {
        number = (number * 10) + static_cast<std::size_t>(c - '0');
    }
    return number;
}

// The nodes of the file, by their names.
std::map<std::string, const Json::Value*> NodesByName(const Json::Value& json) {
    std::map<std::string, const Json::Value*> nodes;
    for (const Json::Value& node : GlbChecks::ListOf(json, "nodes")) {
        nodes.emplace(TextOf(node.Find("name")), &node);
    }
    return nodes;
}

// Whether the node is a building, by its name: `building` or the word of an Amenity, then a number
// of 5 digits.
bool IsBuildingName(std::string_view name) {
    if (IsWordAndNumber(name, "building", 5)) {
        return true;
    }
    return std::ranges::any_of(CityGrammar::Detail::AmenityNames(), [name](std::string_view word) {
        return IsWordAndNumber(name, word, 5);
    });
}

// Checks the file of `layout` as the ticket asks: the names, the materials, one object for each
// building and each tree, and at most two meshes for the trees.
void CheckFile(const Json::Value& json, const Layout& layout) {
    const std::vector<Json::Value>& nodes = GlbChecks::ListOf(json, "nodes");
    std::size_t buildings = 0;
    std::size_t trees = 0;
    std::size_t districts = 0;
    std::set<std::size_t> treeMeshes;
    std::set<std::size_t> buildingNumbers;
    for (const Json::Value& node : nodes) {
        const std::string name = TextOf(node.Find("name"));
        SCOPED_TRACE(name);
        EXPECT_FALSE(IsSpecialToGodot(name));
        EXPECT_TRUE(std::ranges::all_of(name, [](char c) {
            return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') ||
                   c == '_';
        }));
        if (IsBuildingName(name)) {
            ++buildings;
            buildingNumbers.insert(NumberOf(name));
        } else if (IsWordAndNumber(name, "tree", 5)) {
            ++trees;
            if (const std::optional<std::uint64_t> mesh = GlbChecks::WholeOf(node.Find("mesh"))) {
                treeMeshes.insert(*mesh);
            }
        } else if (name.size() > 12 && IsWordAndNumber(name, name.substr(0, name.size() - 3), 2) &&
                   name.substr(0, name.size() - 3).ends_with("_district")) {
            ++districts;
        } else {
            EXPECT_TRUE(name == "settlement_01" || name == "ground_01" || name == "walls_01" ||
                        name == "trees_01");
        }
    }
    const std::size_t mains = MainsOf(layout).size();
    EXPECT_GT(mains, 0U);
    EXPECT_EQ(buildings, mains);
    // Numbered from 1 in the order of the Layout, so each number says which building it is.
    EXPECT_EQ(buildingNumbers.size(), mains);
    EXPECT_EQ(buildingNumbers.empty() ? 0 : *buildingNumbers.rbegin(), mains);
    EXPECT_EQ(trees, layout.mTrees.size());
    EXPECT_LE(treeMeshes.size(), 2U);
    EXPECT_EQ(districts, layout.mDistricts.size());
    EXPECT_EQ(nodes.size(), 4 + buildings + trees + districts);

    std::set<std::uint64_t> usedMaterials;
    for (const Json::Value& mesh : GlbChecks::ListOf(json, "meshes")) {
        for (const Json::Value& primitive : GlbChecks::ListOf(mesh, "primitives")) {
            if (const std::optional<std::uint64_t> material =
                    GlbChecks::WholeOf(primitive.Find("material"))) {
                usedMaterials.insert(*material);
            }
        }
    }
    const std::vector<Json::Value>& materials = GlbChecks::ListOf(json, "materials");
    EXPECT_EQ(usedMaterials.size(), materials.size());
    for (const Json::Value& material : materials) {
        const std::string name = TextOf(material.Find("name"));
        EXPECT_TRUE(name.ends_with("_colour")) << name;
        EXPECT_TRUE(CityGrammar::Detail::FindColour(name.substr(0, name.size() - 7)).has_value())
            << name;
    }
}

Bytes Exported(const Settlement& settlement, GlbDetail detail, CityGrammar::Executor* executor) {
    Result<Bytes> bytes = MakeGlb(settlement, {.mDetail = detail}, executor, nullptr);
    EXPECT_TRUE(bytes.has_value()) << (bytes.has_value() ? "" : bytes.error().mMessage);
    return bytes.has_value() ? std::move(bytes).value() : Bytes{};
}

// The translation of a node, in metres: x to the east, y up and z to the south.
std::array<double, 3> TranslationOf(const Json::Value& node) {
    std::array<double, 3> translation{};
    if (const Json::Value* list = node.Find("translation"); list != nullptr) {
        for (std::size_t i = 0; i < 3 && i < list->mItems.size(); ++i) {
            translation.at(i) = list->mItems[i].mNumber;
        }
    }
    return translation;
}

// The middle of the rectangle round the outline of a Footprint, in metres from `centre`.
std::array<double, 2> MiddleM(const Footprint& footprint,
                              const CityGrammar::Detail::GridPoint& centre) {
    const auto [west, east] =
        std::ranges::minmax(footprint.mOutline, {}, &CityGrammar::Detail::GridPoint::mEast);
    const auto [south, north] =
        std::ranges::minmax(footprint.mOutline, {}, &CityGrammar::Detail::GridPoint::mNorth);
    return {(CityGrammar::Detail::GuToMetres(west.mEast - centre.mEast) +
             CityGrammar::Detail::GuToMetres(east.mEast - centre.mEast)) /
                2.0,
            (CityGrammar::Detail::GuToMetres(south.mNorth - centre.mNorth) +
             CityGrammar::Detail::GuToMetres(north.mNorth - centre.mNorth)) /
                2.0};
}

std::string ValueOf(const std::vector<OriginValue>& values, std::string_view name) {
    const auto found = std::ranges::find(values, name, &OriginValue::mName);
    return found == values.end() ? "(none)" : found->mValue;
}

bool HasValue(const std::vector<OriginValue>& values, std::string_view name) {
    return std::ranges::find(values, name, &OriginValue::mName) != values.end();
}

TEST(NamePart, TurnsEveryCharacterButLettersDigitsAndUnderscoresIntoAnUnderscore) {
    EXPECT_EQ(NamePart("grown_town"), "grown_town");
    EXPECT_EQ(NamePart("cottage-col"), "cottage_col");
    EXPECT_EQ(NamePart("Old Town 2"), "Old_Town_2");
    EXPECT_EQ(NamePart("a$col.b"), "a_col_b");
    EXPECT_EQ(NamePart(""), "");
}

TEST(NamePart, TurnsACharacterOfSeveralBytesIntoOneUnderscore) {
    EXPECT_EQ(NamePart("Gr\xC3\xBCnderzeit"), "Gr_nderzeit");
    EXPECT_EQ(NamePart("\xE2\x82\xAC\xF0\x9F\x8F\xA0x"), "__x");
}

TEST(MaterialName, EndsInOurOwnWord) {
    const std::optional<std::size_t> ochre = CityGrammar::Detail::FindColour("ochre");
    ASSERT_TRUE(ochre.has_value());
    EXPECT_EQ(CityGrammar::Detail::MaterialName(*ochre), "ochre_colour");
}

TEST(IsSpecialToGodot, KnowsTheEndingsOfGodot) {
    EXPECT_TRUE(IsSpecialToGodot("cottage-col"));
    EXPECT_TRUE(IsSpecialToGodot("cottage_col"));
    EXPECT_TRUE(IsSpecialToGodot("house_colonly.001"));
    EXPECT_TRUE(IsSpecialToGodot("wall$navmesh_part"));
    EXPECT_FALSE(IsSpecialToGodot("cottage_col_district_01"));
    EXPECT_FALSE(IsSpecialToGodot("building_00147"));
}

TEST(Settlement, KeepsWhatItWasMadeFrom) {
    const Settlement& settlement = SettlementOf(kCases[0], 1);
    const CityGrammar::Detail::SettlementOrigin& origin =
        CityGrammar::Detail::SettlementAccess::OriginOf(settlement);
    EXPECT_EQ(origin.mSettings.mSeed, 1U);
    ASSERT_EQ(origin.mSettings.mPhases.size(), 1U);
    EXPECT_EQ(origin.mSettings.mPhases[0].mDistrictKind, "village");
    EXPECT_EQ(origin.mRuleFiles.size(), CityGrammar::BuiltInRuleFiles().size());
    EXPECT_EQ(origin.mBuiltInRuleFile, std::vector<bool>{true});
}

TEST(OriginValuesOf, SaysHowTheSettlementWasMade) {
    const Settlement& settlement = SettlementOf(kCases[1], 2);
    const std::vector<OriginValue> values = CityGrammar::OriginValuesOf(settlement);
    std::vector<std::string> names;
    for (const OriginValue& value : values) {
        names.push_back(value.mName);
    }
    EXPECT_EQ(names, (std::vector<std::string>{"City Grammar", "Seed", "Borough", "Region",
                                               "Phase 1 Era", "Phase 1 District Kinds",
                                               "Phase 1 Rank", "Phase 1 Main Buildings",
                                               "Phase 1 Main Buildings asked for"}));
    EXPECT_EQ(ValueOf(values, "Seed"), "2");
    EXPECT_EQ(ValueOf(values, "Borough"), "no");
    EXPECT_EQ(ValueOf(values, "Region"), "centre_and_south");
    EXPECT_EQ(ValueOf(values, "Phase 1 Era"), "Pre-industrial");
    EXPECT_EQ(ValueOf(values, "Phase 1 District Kinds"), "grown_town");
    EXPECT_EQ(ValueOf(values, "Phase 1 Rank"), "small_town");
    EXPECT_EQ(ValueOf(values, "Phase 1 Main Buildings"),
              std::to_string(settlement.Phases()[0].mMainBuildingsMade));
    EXPECT_EQ(ValueOf(values, "Phase 1 Main Buildings asked for"), "130");
    const std::string version = ValueOf(values, "City Grammar");
    EXPECT_EQ(std::ranges::count(version, '.'), 2) << version;
    // They can stand in a PNG and an SVG too.
    EXPECT_EQ(CityGrammar::Detail::OriginValuesProblem(values), std::nullopt);
}

// The names of `values`, in their order.
std::vector<std::string> NamesOf(const std::vector<OriginValue>& values) {
    std::vector<std::string> names;
    for (const OriginValue& value : values) {
        names.push_back(value.mName);
    }
    return names;
}

// A Settlement put together by hand, without Phases, made from `settings`.
Settlement SettlementWith(const CityGrammar::SettlementSettings& settings) {
    return CityGrammar::Detail::SettlementAccess::Make(Layout{}, {.mSettings = settings});
}

TEST(OriginValuesOf, SaysEveryValueOfTheRiverAndTheRailway) {
    CityGrammar::SettlementSettings settings{.mSeed = 7, .mBorough = true};
    settings.mRiver = CityGrammar::RiverSettings{
        .mSide = CityGrammar::CompassSide::West, .mDistanceM = 280.0, .mWidthM = 45.5};
    settings.mRailway = CityGrammar::RailwaySettings{.mSide = CityGrammar::CompassSide::North,
                                                     .mDistanceM = 430.25};
    const std::vector<OriginValue> values = CityGrammar::OriginValuesOf(SettlementWith(settings));
    EXPECT_EQ(NamesOf(values),
              (std::vector<std::string>{"City Grammar", "Seed", "Borough", "River", "River side",
                                        "River distance", "River width", "Railway", "Railway side",
                                        "Railway distance", "Region"}));
    EXPECT_EQ(ValueOf(values, "Borough"), "yes");
    EXPECT_EQ(ValueOf(values, "River"), "yes");
    EXPECT_EQ(ValueOf(values, "River side"), "west");
    EXPECT_EQ(ValueOf(values, "River distance"), "280 m");
    EXPECT_EQ(ValueOf(values, "River width"), "45.5 m");
    EXPECT_EQ(ValueOf(values, "Railway"), "yes");
    EXPECT_EQ(ValueOf(values, "Railway side"), "north");
    EXPECT_EQ(ValueOf(values, "Railway distance"), "430.25 m");
    EXPECT_EQ(ValueOf(values, "Region"), "centre_and_south");
    EXPECT_EQ(CityGrammar::Detail::OriginValuesProblem(values), std::nullopt);
}

TEST(OriginValuesOf, SaysOnlyThatTheRiverAndTheRailwayAreThereWhenNoValueIsSet) {
    CityGrammar::SettlementSettings settings{.mSeed = 7};
    settings.mRiver = CityGrammar::RiverSettings{};
    settings.mRailway = CityGrammar::RailwaySettings{};
    const std::vector<OriginValue> values = CityGrammar::OriginValuesOf(SettlementWith(settings));
    EXPECT_EQ(NamesOf(values), (std::vector<std::string>{"City Grammar", "Seed", "Borough", "River",
                                                         "Railway", "Region"}));
    EXPECT_EQ(ValueOf(values, "River"), "yes");
    EXPECT_EQ(ValueOf(values, "Railway"), "yes");
    // Without them, the values are those of before.
    settings.mRiver = std::nullopt;
    settings.mRailway = std::nullopt;
    EXPECT_EQ(NamesOf(CityGrammar::OriginValuesOf(SettlementWith(settings))),
              (std::vector<std::string>{"City Grammar", "Seed", "Borough", "Region"}));
}

TEST(MakeGlb, WritesAValidFileOfEachSettlementInEachDetail) {
    std::size_t checked = 0;
    for (const Case& theCase : kCases) {
        for (const std::uint64_t seed : kSeeds) {
            const Settlement& settlement = SettlementOf(theCase, seed);
            const Layout& layout = CityGrammar::Detail::LayoutOf(settlement);
            for (const GlbDetail detail : kDetails) {
                SCOPED_TRACE(std::format("{} of seed {}, detail {}", theCase.mKind, seed,
                                         static_cast<int>(detail)));
                const Bytes bytes = Exported(settlement, detail, &Pool());
                ASSERT_FALSE(bytes.empty());
                CheckFile(JsonOf(bytes), layout);
                ++checked;
            }
        }
    }
    EXPECT_EQ(checked, 18U);
}

TEST(MakeGlb, ShowsLessInALowerDetail) {
    const Settlement& settlement = SettlementOf(kCases[1], 1);
    const std::size_t full = Exported(settlement, GlbDetail::Full, &Pool()).size();
    const std::size_t simpler = Exported(settlement, GlbDetail::Simpler, &Pool()).size();
    const std::size_t wallsAndRoofs =
        Exported(settlement, GlbDetail::WallsAndRoofs, &Pool()).size();
    EXPECT_GT(full, simpler);
    EXPECT_GT(simpler, wallsAndRoofs);
}

TEST(MakeGlb, GivesTheSameBytesOnOneAndOnEightThreads) {
    ThreadPool one(1);
    for (const Case& theCase : kCases) {
        const Settlement& settlement = SettlementOf(theCase, 3);
        for (const GlbDetail detail : kDetails) {
            SCOPED_TRACE(std::format("{}, detail {}", theCase.mKind, static_cast<int>(detail)));
            const Bytes onOne = Exported(settlement, detail, &one);
            ASSERT_FALSE(onOne.empty());
            EXPECT_EQ(onOne, Exported(settlement, detail, &Pool()));
            EXPECT_EQ(onOne, Exported(settlement, detail, nullptr));
        }
    }
}

TEST(MakeGlb, PutsEveryBuildingWhereItsFootprintIs) {
    std::size_t checked = 0;
    for (const Case& theCase : kCases) {
        const Settlement& settlement = SettlementOf(theCase, 1);
        const Layout& layout = CityGrammar::Detail::LayoutOf(settlement);
        const std::vector<std::uint32_t> mains = MainsOf(layout);
        const Json::Value json = JsonOf(Exported(settlement, GlbDetail::Simpler, &Pool()));
        for (const Json::Value& node : GlbChecks::ListOf(json, "nodes")) {
            const std::string name = TextOf(node.Find("name"));
            if (!IsBuildingName(name)) {
                continue;
            }
            SCOPED_TRACE(name);
            const std::size_t number = NumberOf(name);
            ASSERT_GE(number, 1U);
            ASSERT_LE(number, mains.size());
            const std::array<double, 2> middle =
                MiddleM(layout.mFootprints[mains[number - 1]], layout.mCentre);
            const std::array<double, 3> at = TranslationOf(node);
            EXPECT_NEAR(at[0], middle[0], kStandsWithinM);
            EXPECT_EQ(at[1], 0.0);
            EXPECT_NEAR(-at[2], middle[1], kStandsWithinM);
            ++checked;
        }
    }
    EXPECT_GT(checked, 150U);
}

// Checks the extra values of the building `node` against Footprint `main` of `layout`.
void CheckBuildingValues(const Json::Value& node, const Layout& layout, std::uint32_t main) {
    const Footprint& footprint = layout.mFootprints[main];
    const CityGrammar::Detail::Lot& lot = layout.mLots[footprint.mLot];
    const CityGrammar::Detail::District& district =
        layout.mDistricts[layout.mBlocks[lot.mBlock].mDistrict];
    EXPECT_EQ(TextOf(ExtraOf(node, "Era")), district.mEra);
    EXPECT_EQ(TextOf(ExtraOf(node, "District Kind")), district.mDistrictKind);
    const Json::Value* storeys = ExtraOf(node, "Storeys");
    ASSERT_NE(storeys, nullptr);
    EXPECT_TRUE(storeys->IsWhole());
    EXPECT_EQ(storeys->mNumber, footprint.mStoreys);
    const std::optional<CityGrammar::Detail::AmenityKind> amenity =
        CityGrammar::Detail::AmenityOfBuilding(layout, main);
    if (amenity.has_value()) {
        EXPECT_EQ(TextOf(ExtraOf(node, "Amenity")),
                  CityGrammar::Detail::AmenityNames()[static_cast<std::size_t>(*amenity)]);
    } else {
        EXPECT_EQ(ExtraOf(node, "Amenity"), nullptr);
    }
}

TEST(MakeGlb, GivesTheChurchAndOtherBuildingsTheValuesOfTheLayout) {
    const Settlement& settlement = SettlementOf(kCases[1], 1);
    const Layout& layout = CityGrammar::Detail::LayoutOf(settlement);
    const std::vector<std::uint32_t> mains = MainsOf(layout);
    const Json::Value json = JsonOf(Exported(settlement, GlbDetail::Simpler, &Pool()));
    const std::map<std::string, const Json::Value*> nodes = NodesByName(json);

    std::optional<std::size_t> church;
    for (std::size_t i = 0; i < mains.size(); ++i) {
        if (CityGrammar::Detail::AmenityOfBuilding(layout, mains[i]) ==
            CityGrammar::Detail::AmenityKind::Church) {
            church = i;
        }
    }
    ASSERT_TRUE(church.has_value());
    const auto churchNode = nodes.find(std::format("church_{:05}", *church + 1));
    ASSERT_NE(churchNode, nodes.end());
    EXPECT_EQ(TextOf(ExtraOf(*churchNode->second, "Amenity")), "church");
    CheckBuildingValues(*churchNode->second, layout, mains[*church]);

    std::size_t others = 0;
    for (std::size_t i = 0; i < mains.size() && others < 10; i += mains.size() / 10) {
        if (i == *church) {
            continue;
        }
        SCOPED_TRACE(std::format("building {}", i + 1));
        const auto node = std::ranges::find_if(nodes, [i](const auto& entry) {
            return IsBuildingName(entry.first) && NumberOf(entry.first) == i + 1;
        });
        ASSERT_NE(node, nodes.end());
        CheckBuildingValues(*node->second, layout, mains[i]);
        ++others;
    }
    EXPECT_EQ(others, 10U);
}

TEST(MakeGlb, PutsTheDistrictsBuildingsGroundWallsAndTreesInATree) {
    const Settlement& settlement = SettlementOf(kCases[0], 1);
    const Json::Value json = JsonOf(Exported(settlement, GlbDetail::Simpler, &Pool()));
    const std::vector<Json::Value>& nodes = GlbChecks::ListOf(json, "nodes");
    ASSERT_FALSE(nodes.empty());
    const Json::Value& top = nodes[0];
    EXPECT_EQ(TextOf(top.Find("name")), "settlement_01");
    const std::vector<Json::Value>& roots =
        GlbChecks::ListOf(GlbChecks::ListOf(json, "scenes").at(0), "nodes");
    ASSERT_EQ(roots.size(), 1U);
    EXPECT_EQ(roots[0].mNumber, 0.0);
    std::vector<std::string> below;
    for (const Json::Value& child : GlbChecks::ListOf(top, "children")) {
        below.push_back(TextOf(nodes.at(static_cast<std::size_t>(child.mNumber)).Find("name")));
    }
    EXPECT_EQ(below, (std::vector<std::string>{"village_district_01", "ground_01", "walls_01",
                                               "trees_01"}));
    const std::map<std::string, const Json::Value*> byName = NodesByName(json);
    for (const auto& [name, children] :
         {std::pair<std::string, std::string_view>{"village_district_01", "building"},
          {"trees_01", "tree"}}) {
        const std::vector<Json::Value>& list = GlbChecks::ListOf(*byName.at(name), "children");
        EXPECT_GT(list.size(), 10U) << name;
        for (const Json::Value& child : list) {
            const std::string childName =
                TextOf(nodes.at(static_cast<std::size_t>(child.mNumber)).Find("name"));
            EXPECT_TRUE(children == "tree" ? IsWordAndNumber(childName, "tree", 5)
                                           : IsBuildingName(childName))
                << childName;
        }
    }
    // The file's values stand with it.
    const Json::Value* asset = json.Find("asset");
    ASSERT_NE(asset, nullptr);
    EXPECT_EQ(TextOf(ExtraOf(*asset, "Seed")), "1");
    EXPECT_EQ(TextOf(ExtraOf(*asset, "Phase 1 District Kinds")), "village");
}

TEST(SettlementScene, GivesADistrictWithoutBuildingsItsObject) {
    const Layout& layout = CityGrammar::Detail::LayoutOf(SettlementOf(kCases[0], 1));
    ASSERT_FALSE(layout.mDistricts.empty());
    const CityGrammar::Detail::GlbScene scene =
        CityGrammar::Detail::SettlementScene(layout, {}, CityGrammar::Detail::GroundObjects{}, {});
    std::vector<std::string> districts;
    for (const CityGrammar::Detail::GlbObject& object : scene.mObjects) {
        EXPECT_FALSE(IsBuildingName(object.mName)) << object.mName;
        if (object.mName.find("_district_") != std::string::npos) {
            EXPECT_EQ(object.mParent, std::optional<std::size_t>(0)) << object.mName;
            districts.push_back(object.mName);
        }
    }
    std::vector<std::string> expected;
    for (std::size_t i = 0; i < layout.mDistricts.size(); ++i) {
        expected.push_back(
            std::format("{}_district_{:02}", NamePart(layout.mDistricts[i].mDistrictKind), i + 1));
    }
    EXPECT_EQ(districts, expected);
}

// The GLB file of `layout` without its buildings, or no bytes when it can't be made.
Bytes FileWithoutBuildings(const Layout& layout) {
    const CityGrammar::Detail::GroundObjects ground =
        CityGrammar::Detail::MakeGroundObjects(layout, &Pool(), nullptr).value();
    Result<Bytes> bytes = CityGrammar::Detail::EncodeGlb(
        CityGrammar::Detail::SettlementScene(layout, {}, ground, {}));
    EXPECT_TRUE(bytes.has_value()) << (bytes.has_value() ? "" : bytes.error().mMessage);
    return bytes.has_value() ? std::move(bytes).value() : Bytes{};
}

// The names of the materials that the object called `name` uses, or nothing when it isn't in the
// file or has no mesh.
std::optional<std::set<std::string>> MaterialsOf(const Json::Value& json, const std::string& name) {
    const std::map<std::string, const Json::Value*> nodes = NodesByName(json);
    const auto node = nodes.find(name);
    if (node == nodes.end()) {
        return std::nullopt;
    }
    const std::vector<Json::Value>& meshes = GlbChecks::ListOf(json, "meshes");
    const std::vector<Json::Value>& materials = GlbChecks::ListOf(json, "materials");
    const std::optional<std::uint64_t> mesh = GlbChecks::WholeOf(node->second->Find("mesh"));
    if (!mesh.has_value() || *mesh >= meshes.size()) {
        return std::nullopt;
    }
    EXPECT_EQ(TextOf(meshes[*mesh].Find("name")), name);
    std::set<std::string> names;
    for (const Json::Value& primitive : GlbChecks::ListOf(meshes[*mesh], "primitives")) {
        const std::optional<std::uint64_t> material =
            GlbChecks::WholeOf(primitive.Find("material"));
        if (material.has_value() && *material < materials.size()) {
            names.insert(TextOf(materials[*material].Find("name")));
        }
    }
    return names;
}

TEST(SettlementScene, GivesTheRiverAndTheRailwayAnObjectEach) {
    using Names = std::set<std::string>;
    for (const std::string_view rank : {LinesLayouts::kVillage, LinesLayouts::kBigCity}) {
        SCOPED_TRACE(rank);
        const std::optional<Layout> layout = LinesVillages::VillageWithLines(rank);
        ASSERT_TRUE(layout.has_value());
        // JsonOf runs the library's own check on the file.
        const Json::Value json = JsonOf(FileWithoutBuildings(*layout));
        EXPECT_EQ(MaterialsOf(json, "river_01"),
                  (Names{"water_colour", "park_colour", "concrete_colour", "street_colour"}));
        EXPECT_EQ(MaterialsOf(json, "railway_01"),
                  rank == LinesLayouts::kVillage ? (Names{"gravel_colour", "dark_frame_colour"})
                                                 : (Names{"park_colour", "gravel_colour",
                                                          "dark_frame_colour", "concrete_colour"}));
        // Beside the ground, below the Settlement.
        std::vector<std::string> below;
        for (const Json::Value& child :
             GlbChecks::ListOf(*NodesByName(json).at("settlement_01"), "children")) {
            const std::optional<std::uint64_t> index = GlbChecks::WholeOf(&child);
            ASSERT_TRUE(index.has_value());
            below.push_back(TextOf(GlbChecks::ListOf(json, "nodes").at(*index).Find("name")));
        }
        for (const std::string_view name : {"ground_01", "river_01", "railway_01"}) {
            EXPECT_EQ(std::ranges::count(below, name), 1) << name;
            EXPECT_FALSE(IsSpecialToGodot(name)) << name;
        }
    }
}

TEST(SettlementScene, GivesTheGroundTheSmallSquareOfTheCornerLand) {
    // The Block has no Amenity, so only its small square is in `square` (#327).
    const Layout layout = CornerLandLayouts::Pointed();
    ASSERT_FALSE(layout.mCornerLand.empty());
    // JsonOf runs the library's own check on the file.
    const Json::Value json = JsonOf(FileWithoutBuildings(layout));
    EXPECT_EQ(
        MaterialsOf(json, "ground_01"),
        (std::set<std::string>{"field_colour", "land_colour", "street_colour", "square_colour"}));
}

TEST(SettlementScene, HasTheObjectOfALineOnlyWhenTheLayoutHasTheLine) {
    for (const bool river : {false, true}) {
        for (const bool railway : {false, true}) {
            Layout layout = LinesLayouts::RailwayOverRiver(LinesLayouts::kVillage, 40.0);
            if (!river) {
                layout.mRiver = std::nullopt;
            }
            if (!railway) {
                layout.mRailway = std::nullopt;
            }
            const Json::Value json = JsonOf(FileWithoutBuildings(layout));
            EXPECT_EQ(MaterialsOf(json, "river_01").has_value(), river);
            EXPECT_EQ(MaterialsOf(json, "railway_01").has_value(), railway);
            EXPECT_EQ(NodesByName(json).contains("river_01"), river);
            EXPECT_EQ(NodesByName(json).contains("railway_01"), railway);
        }
    }
}

TEST(MakeGlb, GivesASettlementWithARiverItsRiver) {
    const auto made = GroundLayouts::MakeOne(GroundLayouts::kSettlements.front(), 1, &Pool(),
                                             CityGrammar::RiverSettings{});
    ASSERT_TRUE(made.has_value()) << made.error().mMessage;
    const Result<Bytes> bytes = CityGrammar::MakeGlb(*made, {}, &Pool(), nullptr);
    ASSERT_TRUE(bytes.has_value()) << bytes.error().mMessage;
    const Json::Value json = JsonOf(*bytes);
    // No street crosses the river yet, so it has no bridge.
    const std::optional<std::set<std::string>> materials = MaterialsOf(json, "river_01");
    ASSERT_TRUE(materials.has_value());
    EXPECT_TRUE(materials->contains("water_colour"));
    EXPECT_TRUE(materials->contains("park_colour"));
    EXPECT_FALSE(NodesByName(json).contains("railway_01"));
}

TEST(MakeGlb, SaysWhenTheRuleFileIsNotTheOneThatShips) {
    const std::string shipped = ShippedText(kEra);
    // One other number, whatever the one that ships is tuned to.
    const std::string_view key = "main_buildings_per_100_m = ";
    const std::size_t found = shipped.find(key);
    ASSERT_NE(found, std::string::npos);
    const std::size_t number = found + key.size();
    const std::size_t end = shipped.find_first_not_of("0123456789.", number);
    ASSERT_NE(end, std::string::npos);
    std::string changed = shipped;
    changed.replace(number, end - number, "3.21");
    ASSERT_NE(changed, shipped);

    for (const bool isChanged : {false, true}) {
        SCOPED_TRACE(isChanged ? "changed" : "shipped");
        const Result<Settlement> settlement =
            MakeOne("village", 60, 1, isChanged ? changed : shipped, &Pool());
        ASSERT_TRUE(settlement.has_value());
        const std::vector<OriginValue> values = CityGrammar::OriginValuesOf(*settlement);
        EXPECT_EQ(HasValue(values, "Phase 1 Rule File"), isChanged);
        if (isChanged) {
            EXPECT_EQ(ValueOf(values, "Phase 1 Rule File"), "changed");
        }
        const Bytes bytes = Exported(*settlement, GlbDetail::WallsAndRoofs, &Pool());
        std::vector<std::string> problems;
        const std::optional<GlbChecks::GlbFile> file = GlbChecks::Split(bytes, problems);
        ASSERT_TRUE(file.has_value());
        const Json::Value* asset = file->mJson.Find("asset");
        ASSERT_NE(asset, nullptr);
        EXPECT_EQ(ExtraOf(*asset, "Phase 1 Rule File") != nullptr, isChanged);
        // No path: neither kind of slash, nor the name of a Rule File.
        EXPECT_EQ(file->mJsonChunk.find('/'), std::string::npos);
        EXPECT_EQ(file->mJsonChunk.find('\\'), std::string::npos);
        EXPECT_EQ(file->mJsonChunk.find(".toml"), std::string::npos);
    }
}

TEST(MakeGlb, GivesANameFromARuleFileNoEndingThatGodotReads) {
    std::string text = ShippedText(kEra);
    std::size_t replaced = 0;
    for (std::size_t at = text.find("grown_town"); at != std::string::npos;
         at = text.find("grown_town", at)) {
        text.replace(at, 10, "cottage-col");
        ++replaced;
    }
    ASSERT_GT(replaced, 5U);
    const Result<Settlement> settlement = MakeOne("cottage-col", 130, 1, text, &Pool());
    ASSERT_TRUE(settlement.has_value()) << settlement.error().mMessage;
    const Json::Value json = JsonOf(Exported(*settlement, GlbDetail::WallsAndRoofs, &Pool()));
    const std::map<std::string, const Json::Value*> nodes = NodesByName(json);
    ASSERT_TRUE(nodes.contains("cottage_col_district_01"));
    std::size_t buildings = 0;
    for (const auto& [name, node] : nodes) {
        EXPECT_FALSE(IsSpecialToGodot(name)) << name;
        if (IsBuildingName(name)) {
            // The extra values keep the words of the Rule File.
            EXPECT_EQ(TextOf(ExtraOf(*node, "District Kind")), "cottage-col");
            ++buildings;
        }
    }
    EXPECT_GT(buildings, 50U);
    CheckFile(json, CityGrammar::Detail::LayoutOf(*settlement));
}

TEST(MakeGlb, TellsTheProgressOfItsOwnStepsOnTheCallingThread) {
    const Settlement& settlement = SettlementOf(kCases[0], 2);
    std::vector<Progress> heard;
    const auto hear = [&heard](const Progress& progress) {
        heard.push_back(progress);
    };
    const Result<Bytes> bytes =
        MakeGlb(settlement, {.mDetail = GlbDetail::Simpler}, &Pool(), nullptr, hear);
    ASSERT_TRUE(bytes.has_value());
    EXPECT_EQ(heard, (std::vector<Progress>{{.mStep = Step::Buildings, .mShare = 0.0},
                                            {.mStep = Step::Buildings, .mShare = 1.0},
                                            {.mStep = Step::Ground, .mShare = 0.0},
                                            {.mStep = Step::Ground, .mShare = 1.0},
                                            {.mStep = Step::Encoding, .mShare = 0.0},
                                            {.mStep = Step::Encoding, .mShare = 1.0}}));
    EXPECT_EQ(CityGrammar::ToString(Step::Buildings), "Buildings");
    EXPECT_EQ(CityGrammar::ToString(Step::Ground), "Ground");
    EXPECT_EQ(CityGrammar::ToString(Step::Encoding), "Encoding");
}

TEST(MakeGlb, RejectsADetailThatIsNoneOfItsValues) {
    const Settlement& settlement = SettlementOf(kCases[0], 1);
    const Result<Bytes> bytes =
        MakeGlb(settlement, {.mDetail = static_cast<GlbDetail>(7)}, nullptr, nullptr);
    ASSERT_FALSE(bytes.has_value());
    EXPECT_EQ(bytes.error().mCode, ErrorCode::OutOfRange);
    EXPECT_EQ(bytes.error().mKeyPath, "detail");
}

TEST(MakeGlb, MakesNothingWhenStoppedBeforeItStarts) {
    const Settlement& settlement = SettlementOf(kCases[0], 1);
    const std::atomic<bool> stop = true;
    std::size_t calls = 0;
    const auto count = [&calls](const Progress&) {
        ++calls;
    };
    const Result<Bytes> bytes = MakeGlb(settlement, {}, &Pool(), nullptr, count, &stop);
    ASSERT_FALSE(bytes.has_value());
    EXPECT_EQ(bytes.error().mCode, ErrorCode::Stopped);
    EXPECT_EQ(calls, 0U);
}

TEST(MakeGlb, StopsWhenTheHostHearsOfEachStep) {
    const Settlement& settlement = SettlementOf(kCases[0], 1);
    for (std::size_t stopAt = 0; stopAt < 6; ++stopAt) {
        SCOPED_TRACE(std::format("stopped at progress {}", stopAt));
        std::atomic<bool> stop = false;
        std::size_t calls = 0;
        const auto stopper = [&](const Progress&) {
            if (calls++ == stopAt) {
                stop.store(true);
            }
        };
        const Result<Bytes> bytes =
            MakeGlb(settlement, {.mDetail = GlbDetail::Simpler}, &Pool(), nullptr, stopper, &stop);
        ASSERT_FALSE(bytes.has_value());
        EXPECT_EQ(bytes.error().mCode, ErrorCode::Stopped);
        EXPECT_EQ(calls, stopAt + 1);
    }
}

TEST(MakeGlb, StopsSoonWhenATaskSetsTheFlag) {
    const Settlement& settlement = SettlementOf(kCases[1], 1);
    std::atomic<bool> never = false;
    StoppingExecutor counting(never, static_cast<std::size_t>(-1));
    ASSERT_TRUE(MakeGlb(settlement, {.mDetail = GlbDetail::Full}, &counting, nullptr).has_value());
    const std::size_t tasks = counting.Tasks();
    ASSERT_GT(tasks, 100U);
    std::size_t checked = 0;
    // From the first task of the buildings to the last of the ground.
    for (std::size_t stopAt = 0; stopAt < tasks; stopAt += tasks / 9) {
        SCOPED_TRACE(std::format("stopped at task {} of {}", stopAt, tasks));
        Clock::duration shortest = Clock::duration::max();
        for (int tries = 0; tries < kStopTries && shortest >= kStopWithin; ++tries) {
            std::atomic<bool> stop = false;
            StoppingExecutor executor(stop, stopAt);
            const Result<Bytes> bytes =
                MakeGlb(settlement, {.mDetail = GlbDetail::Full}, &executor, nullptr, {}, &stop);
            const Clock::time_point returned = Clock::now();
            ASSERT_FALSE(bytes.has_value());
            EXPECT_EQ(bytes.error().mCode, ErrorCode::Stopped);
            const std::optional<Clock::time_point> stoppedAt = executor.StoppedAt();
            ASSERT_TRUE(stoppedAt.has_value());
            shortest = std::min(shortest, returned - *stoppedAt);
        }
        EXPECT_LT(shortest, kStopWithin);
        ++checked;
    }
    // And at the last task of all.
    std::atomic<bool> stop = false;
    StoppingExecutor executor(stop, tasks - 1);
    const Result<Bytes> bytes =
        MakeGlb(settlement, {.mDetail = GlbDetail::Full}, &executor, nullptr, {}, &stop);
    ASSERT_FALSE(bytes.has_value());
    EXPECT_EQ(bytes.error().mCode, ErrorCode::Stopped);
    EXPECT_GE(checked, 9U);
}

} // namespace
