#include "Layout/WhatIsHere.hpp"

#include "Geometry/Grid.hpp"
#include "Layout/Layout.hpp"
#include "Rules/Facts.hpp"
#include "Rules/RuleFile.hpp"
#include "Settlement/SettlementAccess.hpp"

#include <CityGrammar/Plan.hpp>
#include <CityGrammar/Result.hpp>
#include <CityGrammar/Settlement.hpp>
#include <CityGrammar/WhatIsHere.hpp>

#include <cstddef>
#include <cstdint>
#include <format>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

// The public face of Layout/WhatIsHere.hpp: the same answers about a Settlement, in metres and in
// the words of a Rule File, from the texts of the Rule Files rather than Rule Files read.

namespace CityGrammar {

namespace {

// Reads the texts, or returns the first mistake, with the text's place in `texts` in its message,
// as MakeSettlement does.
Result<std::vector<Detail::RuleFile>> ReadTexts(std::span<const std::string_view> texts) {
    std::vector<Detail::RuleFile> files;
    files.reserve(texts.size());
    for (std::size_t i = 0; i < texts.size(); ++i) {
        Result<Detail::RuleFile> file = Detail::ReadRuleFile(texts[i]);
        if (!file.has_value()) {
            Error error = std::move(file).error();
            error.mMessage = std::format("Rule File {}: {}", i, error.mMessage);
            return Unexpected(std::move(error));
        }
        files.push_back(std::move(file).value());
    }
    return files;
}

Error NoSuch(std::string_view what, std::uint32_t number, std::size_t count) {
    return Error{.mCode = ErrorCode::OutOfRange,
                 .mMessage =
                     std::format("the Settlement has no {} {}: it has {}", what, number, count)};
}

std::optional<RulePlace> PublicPlace(const std::optional<Detail::RulePlace>& place) noexcept {
    if (!place.has_value()) {
        return std::nullopt;
    }
    return RulePlace{.mRuleFile = place->mRuleFile,
                     .mLine = place->mPosition.mLine,
                     .mColumn = place->mPosition.mColumn};
}

std::vector<Point> InMetres(const Detail::Ring& ring) {
    std::vector<Point> points;
    points.reserve(ring.size());
    for (const Detail::GridPoint& point : ring) {
        points.push_back(
            {.mEast = Detail::GuToMetres(point.mEast), .mNorth = Detail::GuToMetres(point.mNorth)});
    }
    return points;
}

// The word of `building.part` for `part`.
std::string_view PartWord(Detail::BuildingPart part) noexcept {
    switch (part) {
    case Detail::BuildingPart::MainBuilding:
        return "main_building";
    case Detail::BuildingPart::SideWing:
        return "side_wing";
    case Detail::BuildingPart::RearBuilding:
        return "rear_building";
    case Detail::BuildingPart::Garage:
        return "garage";
    case Detail::BuildingPart::Shed:
        return "shed";
    case Detail::BuildingPart::Bay:
        break;
    }
    return "bay";
}

// The name of the roof `roof` in a Rule File.
std::string_view RoofWord(Detail::RoofType roof) noexcept {
    switch (roof) {
    case Detail::RoofType::Flat:
        return Detail::RoofName(Detail::RoofKind::Flat);
    case Detail::RoofType::Gabled:
        return Detail::RoofName(Detail::RoofKind::Gabled);
    case Detail::RoofType::Hipped:
        return Detail::RoofName(Detail::RoofKind::Hipped);
    case Detail::RoofType::Mansard:
        return Detail::RoofName(Detail::RoofKind::Mansard);
    case Detail::RoofType::SteepToStreet:
        break;
    }
    return Detail::RoofName(Detail::RoofKind::SteepToStreet);
}

} // namespace

WhatIsHere FindWhatIsHere(const Settlement& settlement, Point point) noexcept {
    if (!Detail::MetresFitGrid(point.mEast) || !Detail::MetresFitGrid(point.mNorth)) {
        return {};
    }
    const Detail::WhatIsHere here = Detail::FindWhatIsHere(
        Detail::SettlementAccess::LayoutOf(settlement),
        {.mEast = Detail::MetresToGu(point.mEast), .mNorth = Detail::MetresToGu(point.mNorth)});
    return {.mBuilding = here.mBuilding,
            .mMainBuilding = here.mMainBuilding,
            .mLot = here.mLot,
            .mBlock = here.mBlock,
            .mDistrict = here.mDistrict,
            .mOpenLand = here.mOpenLand,
            .mStreet = here.mStreet};
}

Result<AboutBuilding> DescribeBuilding(const Settlement& settlement, std::uint32_t building,
                                       std::span<const std::string_view> ruleFiles) noexcept {
    const Detail::Layout& layout = Detail::SettlementAccess::LayoutOf(settlement);
    if (building >= layout.mFootprints.size()) {
        return Unexpected(NoSuch("building", building, layout.mFootprints.size()));
    }
    Result<std::vector<Detail::RuleFile>> files = ReadTexts(ruleFiles);
    if (!files.has_value()) {
        return Unexpected(std::move(files).error());
    }
    const Detail::AboutBuilding about = Detail::DescribeBuilding(layout, building, *files);
    std::optional<std::string> amenity;
    if (about.mAmenity.has_value()) {
        amenity = std::string(Detail::AmenityNames()[static_cast<std::size_t>(*about.mAmenity)]);
    }
    return AboutBuilding{.mStoreys = about.mStoreys,
                         .mPart = std::string(PartWord(about.mPart)),
                         .mRoof = std::string(RoofWord(about.mRoof)),
                         .mDistrictKind = about.mDistrictKind,
                         .mEra = about.mEra,
                         .mPhase = about.mPhase,
                         .mAmenity = std::move(amenity),
                         .mOutline = InMetres(layout.mFootprints[building].mOutline),
                         .mPlacedBy = PublicPlace(about.mPlacedBy),
                         .mStoreysFrom = PublicPlace(about.mStoreysFrom)};
}

Result<AboutDistrict> DescribeDistrict(const Settlement& settlement, std::uint32_t district,
                                       std::span<const std::string_view> ruleFiles) noexcept {
    const Detail::Layout& layout = Detail::SettlementAccess::LayoutOf(settlement);
    if (district >= layout.mDistricts.size()) {
        return Unexpected(NoSuch("District", district, layout.mDistricts.size()));
    }
    Result<std::vector<Detail::RuleFile>> files = ReadTexts(ruleFiles);
    if (!files.has_value()) {
        return Unexpected(std::move(files).error());
    }
    const Detail::AboutDistrict about = Detail::DescribeDistrict(layout, district, *files);
    AboutDistrict described{.mDistrictKind = about.mDistrictKind,
                            .mEra = about.mEra,
                            .mPhase = about.mPhase,
                            .mStreets = PublicPlace(about.mStreets),
                            .mLots = PublicPlace(about.mLots)};
    for (const Detail::Ring& ring : layout.mDistricts[district].mOutline) {
        described.mOutline.push_back(InMetres(ring));
    }
    return described;
}

} // namespace CityGrammar
