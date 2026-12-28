#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

// Reads a text that is well-formed XML into a tree of elements, enough for the HTML of a Map: an
// optional declaration, an optional `<!DOCTYPE html>`, one root element, elements that close in
// order, attributes in double quotes and each once per element, and in text and attributes the
// five entities of XML and character references. It knows no comments, CDATA, processing
// instructions, other entities or single quotes, and rejects them, as it rejects a bare `<` or `&`.
// Unlike XmlChecks, it doesn't check prefixes.
namespace XmlTree {

/// An element, with its attributes and children, its text decoded.
struct Element {
    std::string mName;
    std::vector<std::pair<std::string, std::string>> mAttributes;
    std::vector<Element> mChildren;
    /// The text of the element itself, not of its children, decoded.
    std::string mText;

    /// The value of an attribute, or std::nullopt when the element has none of that name.
    [[nodiscard]] std::optional<std::string> Attribute(std::string_view name) const {
        for (const auto& [key, value] : mAttributes) {
            if (key == name) {
                return value;
            }
        }
        return std::nullopt;
    }

    /// Every element below this one, depth first, in the order of the text.
    void Visit(const std::function<void(const Element&)>& visit) const {
        for (const Element& child : mChildren) {
            visit(child);
            child.Visit(visit);
        }
    }

    /// The elements of a name below this one, in the order of the text.
    [[nodiscard]] std::vector<const Element*> All(std::string_view name) const {
        std::vector<const Element*> found;
        Visit([&](const Element& element) {
            if (element.mName == name) {
                found.push_back(&element);
            }
        });
        return found;
    }
};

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

// Appends a code point as UTF-8.
inline void AppendUtf8(std::string& text, std::uint32_t code) {
    if (code < 0x80) {
        text += static_cast<char>(code);
    } else if (code < 0x800) {
        text += static_cast<char>(0xC0 | (code >> 6));
        text += static_cast<char>(0x80 | (code & 0x3F));
    } else if (code < 0x10000) {
        text += static_cast<char>(0xE0 | (code >> 12));
        text += static_cast<char>(0x80 | ((code >> 6) & 0x3F));
        text += static_cast<char>(0x80 | (code & 0x3F));
    } else {
        text += static_cast<char>(0xF0 | (code >> 18));
        text += static_cast<char>(0x80 | ((code >> 12) & 0x3F));
        text += static_cast<char>(0x80 | ((code >> 6) & 0x3F));
        text += static_cast<char>(0x80 | (code & 0x3F));
    }
}

// The text with its entities and character references decoded, or std::nullopt when it holds a
// bare `<`, a bare `&` or an entity it doesn't know.
inline std::optional<std::string> Decode(std::string_view raw) {
    std::string text;
    std::size_t at = 0;
    while (at < raw.size()) {
        const char c = raw[at];
        if (c == '<') {
            return std::nullopt;
        }
        if (c != '&') {
            text += c;
            ++at;
            continue;
        }
        const std::size_t end = raw.find(';', at);
        if (end == std::string_view::npos) {
            return std::nullopt;
        }
        const std::string_view entity = raw.substr(at + 1, end - at - 1);
        if (entity == "lt") {
            text += '<';
        } else if (entity == "gt") {
            text += '>';
        } else if (entity == "amp") {
            text += '&';
        } else if (entity == "quot") {
            text += '"';
        } else if (entity == "apos") {
            text += '\'';
        } else if (entity.size() > 1 && entity[0] == '#') {
            const bool hex = entity[1] == 'x';
            const std::string_view digits = entity.substr(hex ? 2 : 1);
            if (digits.empty()) {
                return std::nullopt;
            }
            std::uint32_t code = 0;
            for (const char digit : digits) {
                std::uint32_t value = 0;
                if (digit >= '0' && digit <= '9') {
                    value = static_cast<std::uint32_t>(digit - '0');
                } else if (hex && digit >= 'a' && digit <= 'f') {
                    value = static_cast<std::uint32_t>(digit - 'a' + 10);
                } else if (hex && digit >= 'A' && digit <= 'F') {
                    value = static_cast<std::uint32_t>(digit - 'A' + 10);
                } else {
                    return std::nullopt;
                }
                code = (code * (hex ? 16U : 10U)) + value;
                if (code > 0x10FFFF) {
                    return std::nullopt;
                }
            }
            AppendUtf8(text, code);
        } else {
            return std::nullopt;
        }
        at = end + 1;
    }
    return text;
}

class Parser {
public:
    explicit Parser(std::string_view text) : mText(text) {}

    std::variant<Element, std::string> Parse() {
        if (mText.starts_with("<?xml")) {
            const std::size_t end = mText.find("?>");
            if (end == std::string_view::npos) {
                return std::string("The declaration doesn't end");
            }
            mAt = end + 2;
        }
        SkipSpace();
        if (mText.substr(mAt).starts_with("<!")) {
            if (!mText.substr(mAt).starts_with("<!DOCTYPE html>")) {
                return std::string("Only <!DOCTYPE html> may start with <!");
            }
            mAt += std::string_view("<!DOCTYPE html>").size();
            SkipSpace();
        }
        if (mAt >= mText.size() || mText[mAt] != '<') {
            return std::string("There is no root element");
        }
        Element root;
        if (std::optional<std::string> problem = ParseElement(root)) {
            return *problem;
        }
        SkipSpace();
        if (mAt != mText.size()) {
            return std::string("Something stands after the root element");
        }
        return root;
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

    // An element from its `<`, with everything inside it.
    std::optional<std::string> ParseElement(Element& element) {
        ++mAt;
        element.mName = Name();
        if (element.mName.empty()) {
            return std::string("A tag has no name");
        }
        while (true) {
            const std::size_t before = mAt;
            SkipSpace();
            if (mAt >= mText.size()) {
                return "The tag of " + element.mName + " doesn't end";
            }
            if (mText.substr(mAt).starts_with("/>")) {
                mAt += 2;
                return std::nullopt;
            }
            if (mText[mAt] == '>') {
                ++mAt;
                break;
            }
            if (mAt == before) {
                return "An attribute of " + element.mName + " follows without a space";
            }
            std::string attribute = Name();
            if (attribute.empty() || mAt + 1 >= mText.size() || mText[mAt] != '=' ||
                mText[mAt + 1] != '"') {
                return "An attribute of " + element.mName + " has no value in double quotes";
            }
            mAt += 2;
            const std::size_t end = mText.find('"', mAt);
            if (end == std::string_view::npos) {
                return "The value of " + attribute + " doesn't end";
            }
            std::optional<std::string> value = Decode(mText.substr(mAt, end - mAt));
            if (!value) {
                return "The value of " + attribute + " holds a bare < or &, or an unknown entity";
            }
            mAt = end + 1;
            if (element.Attribute(attribute)) {
                return "The attribute " + attribute + " stands twice in " + element.mName;
            }
            element.mAttributes.emplace_back(std::move(attribute), std::move(*value));
        }
        // The content, up to the closing tag.
        while (true) {
            const std::size_t open = mText.find('<', mAt);
            if (open == std::string_view::npos) {
                return "The element " + element.mName + " doesn't close";
            }
            std::optional<std::string> text = Decode(mText.substr(mAt, open - mAt));
            if (!text) {
                return "The text of " + element.mName + " holds a bare &, or an unknown entity";
            }
            element.mText += *text;
            mAt = open;
            if (mText.substr(mAt).starts_with("</")) {
                mAt += 2;
                const std::string name = Name();
                if (mAt >= mText.size() || mText[mAt] != '>') {
                    return "The closing tag of " + name + " doesn't end with >";
                }
                ++mAt;
                if (name != element.mName) {
                    return "The closing tag " + name + " doesn't close " + element.mName;
                }
                return std::nullopt;
            }
            if (mText.substr(mAt).starts_with("<!") || mText.substr(mAt).starts_with("<?")) {
                return std::string("Comments, CDATA and processing instructions aren't known");
            }
            Element child;
            if (std::optional<std::string> problem = ParseElement(child)) {
                return problem;
            }
            element.mChildren.push_back(std::move(child));
        }
    }

    std::string_view mText;
    std::size_t mAt = 0;
};

} // namespace Detail

/// The tree of `text`, or why it isn't well-formed XML, as far as this reader knows it.
inline std::variant<Element, std::string> Read(std::string_view text) {
    return Detail::Parser(text).Parse();
}

} // namespace XmlTree
