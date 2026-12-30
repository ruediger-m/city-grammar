#pragma once

#include "Layout/LayoutCheck.hpp"

#include <charconv>
#include <cstddef>
#include <cstdint>
#include <fstream>
#include <optional>
#include <string>
#include <string_view>
#include <system_error>

// The storeys table in tests/tables/storeys.toml, which CheckStoreys checks Layouts against, read
// for the tests and for the programs beside them, so it needs neither GoogleTest nor a library for
// TOML.
namespace StoreysTableFile {

/// The whole number that `text` is, or none when it is none.
[[nodiscard]] inline std::optional<std::int32_t> WholeNumber(std::string_view text) {
    std::int32_t number = 0;
    const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), number);
    if (error != std::errc{} || end != text.data() + text.size()) {
        return std::nullopt;
    }
    return number;
}

/// The table in the text of `in`. It reads only what tests/tables/storeys.toml uses: comments,
/// tables named by a District Kind, and lines of the form `rank = [lowest, highest]`. At any other
/// line it returns none and sets `error` to a sentence that quotes the line.
[[nodiscard]] inline std::optional<CityGrammar::Detail::StoreysTable> Read(std::istream& in,
                                                                           std::string& error) {
    CityGrammar::Detail::StoreysTable table;
    std::string districtKind;
    std::string line;
    while (std::getline(in, line)) {
        if (!line.empty() && line.back() == '\r') {
            line.pop_back();
        }
        if (line.empty() || line.front() == '#') {
            continue;
        }
        if (line.front() == '[' && line.back() == ']') {
            districtKind = line.substr(1, line.size() - 2);
            table[districtKind];
            continue;
        }
        const std::size_t equals = line.find(" = [");
        const std::size_t comma = line.find(", ", equals);
        const std::string_view text = line;
        std::optional<std::int32_t> lowest;
        std::optional<std::int32_t> highest;
        if (!districtKind.empty() && equals != std::string::npos && comma != std::string::npos &&
            line.back() == ']') {
            const std::size_t lowestAt = equals + 4;
            const std::size_t highestAt = comma + 2;
            lowest = WholeNumber(text.substr(lowestAt, comma - lowestAt));
            highest = WholeNumber(text.substr(highestAt, line.size() - 1 - highestAt));
        }
        if (!lowest.has_value() || !highest.has_value()) {
            error = "a line of the storeys table that can't be read: " + line;
            return std::nullopt;
        }
        table[districtKind][line.substr(0, equals)] = {.mLowest = *lowest, .mHighest = *highest};
    }
    return table;
}

/// The table in tests/tables/storeys.toml, or none with `error` set when it can't be read.
[[nodiscard]] inline std::optional<CityGrammar::Detail::StoreysTable>
ReadTestTable(std::string& error) {
    std::ifstream file(CITY_GRAMMAR_TEST_TABLES "/storeys.toml", std::ios::binary);
    if (!file.good()) {
        error = "can't open " CITY_GRAMMAR_TEST_TABLES "/storeys.toml";
        return std::nullopt;
    }
    return Read(file, error);
}

} // namespace StoreysTableFile
