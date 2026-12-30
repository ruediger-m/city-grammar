#include "Rules/CompleteRuleFile.hpp"
#include "Rules/RuleFile.hpp"

#include <CityGrammar/Result.hpp>
#include <CityGrammar/RuleFiles.hpp>

#include <string_view>
#include <utility>

namespace CityGrammar {

Result<CheckedRuleFile> CheckRuleFile(std::string_view text) noexcept {
    Result<Detail::RuleFile> file = Detail::ReadRuleFile(text);
    if (!file) {
        return Unexpected(std::move(file).error());
    }
    if (Result<void> complete = Detail::CheckComplete(file.value()); !complete) {
        return Unexpected(std::move(complete).error());
    }
    CheckedRuleFile checked{.mEra = std::move(file->mEra)};
    checked.mDistrictKinds.reserve(file->mDistrictKinds.size());
    for (Detail::DistrictKind& kind : file->mDistrictKinds) {
        checked.mDistrictKinds.push_back(std::move(kind.mName));
    }
    return checked;
}

} // namespace CityGrammar
