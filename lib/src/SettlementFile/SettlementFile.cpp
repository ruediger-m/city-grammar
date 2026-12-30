#include "SettlementFile/SettlementFileText.hpp"
#include "SettlementFile/Version.hpp"

#include <CityGrammar/Result.hpp>
#include <CityGrammar/SettlementFile.hpp>

#include <string>
#include <string_view>

namespace CityGrammar {

Result<std::string> WriteSettlementFile(const SettlementFile& file) noexcept {
    return Detail::WriteSettlementFile(file, Detail::ThisVersion());
}

Result<SettlementFile> ReadSettlementFile(std::string_view text) noexcept {
    return Detail::ReadSettlementFile(text, Detail::ThisVersion());
}

} // namespace CityGrammar
