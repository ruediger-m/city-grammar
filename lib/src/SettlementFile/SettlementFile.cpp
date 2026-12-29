#include "SettlementFile/SettlementFileText.hpp"
#include "SettlementFile/Version.hpp"

#include <CityGrammar/Result.hpp>
#include <CityGrammar/SettlementFile.hpp>

#include <string>
#include <string_view>

namespace CityGrammar {

namespace {

// This version of City Grammar. lib/CMakeLists.txt sets its numbers from the project's version.
constexpr Detail::Version kThisVersion = {.mMajor = CITY_GRAMMAR_VERSION_MAJOR,
                                          .mMinor = CITY_GRAMMAR_VERSION_MINOR,
                                          .mPatch = CITY_GRAMMAR_VERSION_PATCH};

} // namespace

Result<std::string> WriteSettlementFile(const SettlementFile& file) noexcept {
    return Detail::WriteSettlementFile(file, kThisVersion);
}

Result<SettlementFile> ReadSettlementFile(std::string_view text) noexcept {
    return Detail::ReadSettlementFile(text, kThisVersion);
}

} // namespace CityGrammar
