#pragma once

#include <cstddef>
#include <format>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

// A small check that a text is well-formed XML, enough for the SVG that EncodeSvg writes: an
// optional declaration, one root element, elements that close in order, attributes in double
// quotes and each once per element, and every prefix of a name declared by an `xmlns:` attribute
// of its element or of one around it. It knows no comments, CDATA, entities or single quotes,
// which the SVG doesn't use, and rejects them.
namespace XmlChecks {

namespace Detail {

inline bool IsNameStart(char c) {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_' || c == ':';
}

inline bool IsNameChar(char c) {
    return IsNameStart(c) || (c >= '0' && c <= '9') || c == '-' || c == '.';
}

inline bool IsSpace(char c) {
    return c == ' ' || c == '\n' || c == '\t' || c == '\r';
}

// The prefix of a name, such as `inkscape` of `inkscape:label`; empty when it has none.
inline std::string_view PrefixOf(std::string_view name) {
    const std::size_t colon = name.find(':');
    return colon == std::string_view::npos ? std::string_view{} : name.substr(0, colon);
}

class Parser {
public:
    explicit Parser(std::string_view text) : mText(text) {}

    std::optional<std::string> Check() {
        if (mText.starts_with("<?xml")) {
            const std::size_t end = mText.find("?>");
            if (end == std::string_view::npos) {
                return "The declaration doesn't end";
            }
            mAt = end + 2;
        }
        SkipSpace();
        bool hadRoot = false;
        while (mAt < mText.size()) {
            if (mText[mAt] != '<') {
                if (mElements.empty()) {
                    return "Text stands outside the root element";
                }
                if (mText[mAt] == '>' || mText[mAt] == '&') {
                    return std::string("Text holds a bare ") + mText[mAt];
                }
                ++mAt;
                continue;
            }
            if (mElements.empty() && hadRoot) {
                return "A second element stands beside the root element";
            }
            if (std::optional<std::string> problem = Tag()) {
                return problem;
            }
            hadRoot = true;
            if (mElements.empty()) {
                SkipSpace();
            }
        }
        if (!hadRoot) {
            return "There is no root element";
        }
        if (!mElements.empty()) {
            return "The element " + mElements.back().first + " doesn't close";
        }
        return std::nullopt;
    }

private:
    void SkipSpace() {
        while (mAt < mText.size() && IsSpace(mText[mAt])) {
            ++mAt;
        }
    }

    std::string Name() {
        const std::size_t first = mAt;
        if (mAt < mText.size() && IsNameStart(mText[mAt])) {
            ++mAt;
            while (mAt < mText.size() && IsNameChar(mText[mAt])) {
                ++mAt;
            }
        }
        return std::string(mText.substr(first, mAt - first));
    }

    [[nodiscard]] bool Declared(std::string_view prefix, const std::set<std::string>& own) const {
        if (prefix.empty() || prefix == "xmlns" || own.contains(std::string(prefix))) {
            return true;
        }
        for (const auto& element : mElements) {
            if (element.second.contains(std::string(prefix))) {
                return true;
            }
        }
        return false;
    }

    // A tag from its `<`.
    std::optional<std::string> Tag() {
        ++mAt;
        if (mAt < mText.size() && mText[mAt] == '/') {
            ++mAt;
            const std::string name = Name();
            if (mAt >= mText.size() || mText[mAt] != '>') {
                return "The closing tag of " + name + " doesn't end with >";
            }
            ++mAt;
            if (mElements.empty() || mElements.back().first != name) {
                return "The closing tag " + name + " closes no open element";
            }
            mElements.pop_back();
            return std::nullopt;
        }
        const std::string name = Name();
        if (name.empty()) {
            return std::string("A tag has no name");
        }
        std::vector<std::string> attributes;
        std::set<std::string> prefixes;
        while (true) {
            const std::size_t before = mAt;
            SkipSpace();
            if (mAt >= mText.size()) {
                return "The tag of " + name + " doesn't end";
            }
            if (mText.substr(mAt).starts_with("/>") || mText[mAt] == '>') {
                break;
            }
            if (mAt == before) {
                return "An attribute of " + name + " follows without a space";
            }
            const std::string attribute = Name();
            if (attribute.empty() || mAt + 1 >= mText.size() || mText[mAt] != '=' ||
                mText[mAt + 1] != '"') {
                return "An attribute of " + name + " has no value in double quotes";
            }
            mAt += 2;
            const std::size_t end = mText.find('"', mAt);
            if (end == std::string_view::npos) {
                return "The value of " + attribute + " doesn't end";
            }
            const std::string_view value = mText.substr(mAt, end - mAt);
            if (value.find_first_of("<&") != std::string_view::npos) {
                return "The value of " + attribute + " holds < or &";
            }
            mAt = end + 1;
            for (const std::string& other : attributes) {
                if (other == attribute) {
                    return std::format("The attribute {} stands twice in {}", attribute, name);
                }
            }
            attributes.push_back(attribute);
            if (PrefixOf(attribute) == "xmlns") {
                prefixes.insert(attribute.substr(6));
            }
        }
        for (const std::string& attribute : attributes) {
            if (!Declared(PrefixOf(attribute), prefixes)) {
                return "The prefix of " + attribute + " isn't declared";
            }
        }
        if (!Declared(PrefixOf(name), prefixes)) {
            return "The prefix of " + name + " isn't declared";
        }
        if (mText[mAt] == '/') {
            mAt += 2;
            return std::nullopt;
        }
        ++mAt;
        mElements.emplace_back(name, std::move(prefixes));
        return std::nullopt;
    }

    std::string_view mText;
    std::size_t mAt = 0;
    // The open elements, each with the prefixes it declares.
    std::vector<std::pair<std::string, std::set<std::string>>> mElements;
};

} // namespace Detail

/// Why `text` isn't well-formed XML, as far as this check knows it, or std::nullopt when it is.
inline std::optional<std::string> XmlProblem(std::string_view text) {
    return Detail::Parser(text).Check();
}

} // namespace XmlChecks
