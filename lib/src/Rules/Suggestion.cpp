#include "Rules/Suggestion.hpp"

#include "Rules/Utf8.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <format>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace CityGrammar::Detail {

namespace {

// The longest distance a suggestion may have.
constexpr std::size_t kSuggestionDistance = 2;

// The code points of `text`. Bytes that aren't valid UTF-8 follow one by one, as values in the
// surrogate range, which no valid code point takes.
std::vector<char32_t> Letters(std::string_view text) {
    CodePoints decoded = DecodeUtf8(text);
    for (std::size_t at = decoded.mByteOffsets.back(); at < text.size(); ++at) {
        constexpr char32_t kRawByte = 0xDC00;
        decoded.mCodePoints.push_back(kRawByte + static_cast<unsigned char>(text[at]));
    }
    return std::move(decoded.mCodePoints);
}

} // namespace

std::size_t EditDistance(std::string_view first, std::string_view second,
                         std::size_t limit) noexcept {
    const std::vector<char32_t> a = Letters(first);
    const std::vector<char32_t> b = Letters(second);
    const std::size_t tooFar = limit + 1;
    const std::size_t n = a.size();
    const std::size_t m = b.size();
    if (std::max(n, m) - std::min(n, m) > limit) {
        return tooFar;
    }
    // Only the cells at most `limit` off the diagonal can stay within the limit, so only those are
    // computed: a band, which keeps two long texts fast. Three rows are enough, for the swap.
    std::array<std::vector<std::size_t>, 3> rows;
    for (std::vector<std::size_t>& row : rows) {
        row.assign(m + 1, tooFar);
    }
    const auto cell = [&](std::size_t i, std::size_t j) {
        if (std::max(i, j) - std::min(i, j) > limit) {
            return tooFar;
        }
        return rows.at(i % 3).at(j);
    };
    for (std::size_t j = 0; j <= std::min(m, limit); ++j) {
        rows[0][j] = j;
    }
    for (std::size_t i = 1; i <= n; ++i) {
        std::vector<std::size_t>& row = rows.at(i % 3);
        const std::size_t low = i > limit ? i - limit : 0;
        const std::size_t high = std::min(m, i + limit);
        bool inReach = false;
        for (std::size_t j = low; j <= high; ++j) {
            std::size_t distance = i;
            if (j > 0) {
                const std::size_t replace = a[i - 1] == b[j - 1] ? 0 : 1;
                distance = std::min(
                    {cell(i - 1, j) + 1, cell(i, j - 1) + 1, cell(i - 1, j - 1) + replace});
                if (i > 1 && j > 1 && a[i - 1] == b[j - 2] && a[i - 2] == b[j - 1]) {
                    distance = std::min(distance, cell(i - 2, j - 2) + 1);
                }
            }
            row[j] = std::min(distance, tooFar);
            inReach = inReach || row[j] <= limit;
        }
        if (!inReach) {
            return tooFar;
        }
    }
    return cell(n, m);
}

std::optional<std::string_view> SuggestName(std::string_view name,
                                            std::span<const std::string_view> candidates) noexcept {
    const std::size_t length = Letters(name).size();
    std::optional<std::string_view> best;
    std::size_t bestDistance = kSuggestionDistance + 1;
    for (const std::string_view candidate : candidates) {
        const std::size_t distance = EditDistance(name, candidate, kSuggestionDistance);
        if (distance > kSuggestionDistance || distance >= length) {
            continue;
        }
        if (distance < bestDistance ||
            (distance == bestDistance && best.has_value() && candidate < *best)) {
            best = candidate;
            bestDistance = distance;
        }
    }
    return best;
}

std::string WithSuggestion(std::string message,
                           std::optional<std::string_view> suggestion) noexcept {
    if (suggestion.has_value()) {
        message += std::format(". Did you mean `{}`?", *suggestion);
    }
    return message;
}

} // namespace CityGrammar::Detail
