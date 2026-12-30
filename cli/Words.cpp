#include "Words.hpp"

#include <cstddef>
#include <span>
#include <string>
#include <string_view>

namespace CityGrammar::Cli {

std::string SentenceList(std::span<const std::string> words) {
    std::string list;
    for (std::size_t i = 0; i < words.size(); ++i) {
        if (i > 0) {
            list += i + 1 == words.size() ? " and " : ", ";
        }
        list += words[i];
    }
    return list;
}

std::string InSmallLetters(std::string_view text) {
    std::string small(text);
    for (std::size_t i = 0; i < small.size(); ++i) {
        const auto byte = static_cast<unsigned char>(small[i]);
        if (byte >= 'A' && byte <= 'Z') {
            small[i] = static_cast<char>(byte - 'A' + 'a');
        } else if (byte == 0xC3U && i + 1 < small.size()) {
            const auto next = static_cast<unsigned char>(small[i + 1]);
            // Ä, Ö and Ü.
            if (next == 0x84U || next == 0x96U || next == 0x9CU) {
                small[i + 1] = static_cast<char>(next + 0x20U);
            }
            ++i;
        }
    }
    return small;
}

} // namespace CityGrammar::Cli
