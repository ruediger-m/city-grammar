#pragma once

#include <charconv>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

// A small JSON reader and writer for the tests, so they read a GLB file's JSON without the code
// that wrote it and without a library (RFC 8259). It keeps the members of an object in their order,
// duplicates included, and a number's text, so a test can tell 2 from 2.0.
namespace Json {

struct Member;

struct Value {
    enum class Kind : std::uint8_t { Null, Bool, Number, Text, List, Object };

    Kind mKind = Kind::Null;
    bool mBool = false;
    double mNumber = 0.0;
    /// A text's characters, or a number's text as the file has it.
    std::string mText = {};
    std::vector<Value> mItems = {};
    // Without an initialiser, since Member isn't complete here.
    std::vector<Member> mMembers;

    /// The member called `key`, or null when there is none or this isn't an object.
    [[nodiscard]] const Value* Find(std::string_view key) const;
    /// The member called `key`, or null.
    [[nodiscard]] Value* Find(std::string_view key);
    /// Whether this is a number written without a point or an exponent.
    [[nodiscard]] bool IsWhole() const {
        return mKind == Kind::Number && mText.find_first_of(".eE") == std::string::npos;
    }
};

struct Member {
    std::string mKey = {};
    Value mValue = {};
};

inline const Value* Value::Find(std::string_view key) const {
    for (const Member& member : mMembers) {
        if (member.mKey == key) {
            return &member.mValue;
        }
    }
    return nullptr;
}

inline Value* Value::Find(std::string_view key) {
    for (Member& member : mMembers) {
        if (member.mKey == key) {
            return &member.mValue;
        }
    }
    return nullptr;
}

/// A number with the text that to_chars gives it.
inline Value Number(double number) {
    Value value;
    value.mKind = Value::Kind::Number;
    value.mNumber = number;
    char buffer[32];
    const std::to_chars_result result = std::to_chars(buffer, buffer + sizeof buffer, number);
    value.mText.assign(buffer, result.ptr);
    return value;
}

/// A text.
inline Value Text(std::string text) {
    Value value;
    value.mKind = Value::Kind::Text;
    value.mText = std::move(text);
    return value;
}

/// Appends a code point as UTF-8.
inline void AppendUtf8(std::string& out, std::uint32_t codePoint) {
    if (codePoint < 0x80U) {
        out += static_cast<char>(codePoint);
    } else if (codePoint < 0x800U) {
        out += static_cast<char>(0xC0U | (codePoint >> 6U));
        out += static_cast<char>(0x80U | (codePoint & 0x3FU));
    } else if (codePoint < 0x10000U) {
        out += static_cast<char>(0xE0U | (codePoint >> 12U));
        out += static_cast<char>(0x80U | ((codePoint >> 6U) & 0x3FU));
        out += static_cast<char>(0x80U | (codePoint & 0x3FU));
    } else {
        out += static_cast<char>(0xF0U | (codePoint >> 18U));
        out += static_cast<char>(0x80U | ((codePoint >> 12U) & 0x3FU));
        out += static_cast<char>(0x80U | ((codePoint >> 6U) & 0x3FU));
        out += static_cast<char>(0x80U | (codePoint & 0x3FU));
    }
}

class Parser {
public:
    explicit Parser(std::string_view text) : mText(text) {}

    /// The value at the start of the text, or nothing and a sentence in Error().
    std::optional<Value> ParseValue() {
        SkipSpace();
        Value value;
        if (!ReadValue(value, 0)) {
            return std::nullopt;
        }
        mValueEnd = mAt;
        SkipSpace();
        return value;
    }

    /// Where the parsed value ends, before the white space after it.
    [[nodiscard]] std::size_t ValueEnd() const { return mValueEnd; }
    /// Where the white space after the parsed value ends.
    [[nodiscard]] std::size_t At() const { return mAt; }
    [[nodiscard]] const std::string& Error() const { return mError; }

private:
    static constexpr int kDeepest = 64;

    bool Fail(std::string_view what) {
        mError = std::string(what) + " at byte " + std::to_string(mAt);
        return false;
    }

    void SkipSpace() {
        while (mAt < mText.size() && (mText[mAt] == ' ' || mText[mAt] == '\n' ||
                                      mText[mAt] == '\r' || mText[mAt] == '\t')) {
            ++mAt;
        }
    }

    bool Literal(std::string_view word) {
        if (mText.substr(mAt, word.size()) != word) {
            return Fail("an unknown word");
        }
        mAt += word.size();
        return true;
    }

    bool ReadValue(Value& value, int depth) {
        if (depth > kDeepest) {
            return Fail("too deep");
        }
        if (mAt >= mText.size()) {
            return Fail("the end of the text");
        }
        switch (mText[mAt]) {
        case '{':
            return ReadObject(value, depth);
        case '[':
            return ReadList(value, depth);
        case '"':
            value.mKind = Value::Kind::Text;
            return ReadText(value.mText);
        case 't':
            value.mKind = Value::Kind::Bool;
            value.mBool = true;
            return Literal("true");
        case 'f':
            value.mKind = Value::Kind::Bool;
            return Literal("false");
        case 'n':
            return Literal("null");
        default:
            return ReadNumber(value);
        }
    }

    bool ReadObject(Value& value, int depth) {
        value.mKind = Value::Kind::Object;
        ++mAt;
        SkipSpace();
        if (mAt < mText.size() && mText[mAt] == '}') {
            ++mAt;
            return true;
        }
        while (true) {
            SkipSpace();
            Member member;
            if (mAt >= mText.size() || mText[mAt] != '"' || !ReadText(member.mKey)) {
                return mError.empty() ? Fail("a key that isn't a text") : false;
            }
            SkipSpace();
            if (mAt >= mText.size() || mText[mAt] != ':') {
                return Fail("a missing colon");
            }
            ++mAt;
            SkipSpace();
            if (!ReadValue(member.mValue, depth + 1)) {
                return false;
            }
            value.mMembers.push_back(std::move(member));
            SkipSpace();
            if (mAt < mText.size() && mText[mAt] == ',') {
                ++mAt;
                continue;
            }
            if (mAt < mText.size() && mText[mAt] == '}') {
                ++mAt;
                return true;
            }
            return Fail("an object that doesn't end");
        }
    }

    bool ReadList(Value& value, int depth) {
        value.mKind = Value::Kind::List;
        ++mAt;
        SkipSpace();
        if (mAt < mText.size() && mText[mAt] == ']') {
            ++mAt;
            return true;
        }
        while (true) {
            SkipSpace();
            Value item;
            if (!ReadValue(item, depth + 1)) {
                return false;
            }
            value.mItems.push_back(std::move(item));
            SkipSpace();
            if (mAt < mText.size() && mText[mAt] == ',') {
                ++mAt;
                continue;
            }
            if (mAt < mText.size() && mText[mAt] == ']') {
                ++mAt;
                return true;
            }
            return Fail("a list that doesn't end");
        }
    }

    bool ReadHex4(std::uint32_t& value) {
        if (mAt + 4 > mText.size()) {
            return Fail("a short \\u");
        }
        value = 0;
        for (int i = 0; i < 4; ++i) {
            const char c = mText[mAt++];
            std::uint32_t digit = 0;
            if (c >= '0' && c <= '9') {
                digit = static_cast<std::uint32_t>(c - '0');
            } else if (c >= 'a' && c <= 'f') {
                digit = static_cast<std::uint32_t>(c - 'a' + 10);
            } else if (c >= 'A' && c <= 'F') {
                digit = static_cast<std::uint32_t>(c - 'A' + 10);
            } else {
                return Fail("a bad \\u");
            }
            value = (value << 4U) | digit;
        }
        return true;
    }

    bool ReadText(std::string& out) {
        ++mAt;
        while (true) {
            if (mAt >= mText.size()) {
                return Fail("a text that doesn't end");
            }
            const char c = mText[mAt++];
            if (c == '"') {
                return true;
            }
            if (static_cast<unsigned char>(c) < 0x20U) {
                return Fail("a control character in a text");
            }
            if (c != '\\') {
                out += c;
                continue;
            }
            if (mAt >= mText.size()) {
                return Fail("a text that doesn't end");
            }
            switch (mText[mAt++]) {
            case '"':
                out += '"';
                break;
            case '\\':
                out += '\\';
                break;
            case '/':
                out += '/';
                break;
            case 'b':
                out += '\b';
                break;
            case 'f':
                out += '\f';
                break;
            case 'n':
                out += '\n';
                break;
            case 'r':
                out += '\r';
                break;
            case 't':
                out += '\t';
                break;
            case 'u': {
                std::uint32_t code = 0;
                if (!ReadHex4(code)) {
                    return false;
                }
                if (code >= 0xD800U && code < 0xDC00U) {
                    std::uint32_t low = 0;
                    if (mText.substr(mAt, 2) != "\\u") {
                        return Fail("a lone surrogate");
                    }
                    mAt += 2;
                    if (!ReadHex4(low) || low < 0xDC00U || low >= 0xE000U) {
                        return Fail("a lone surrogate");
                    }
                    code = 0x10000U + ((code - 0xD800U) << 10U) + (low - 0xDC00U);
                } else if (code >= 0xDC00U && code < 0xE000U) {
                    return Fail("a lone surrogate");
                }
                AppendUtf8(out, code);
                break;
            }
            default:
                return Fail("an unknown escape");
            }
        }
    }

    bool Digits() {
        const std::size_t start = mAt;
        while (mAt < mText.size() && mText[mAt] >= '0' && mText[mAt] <= '9') {
            ++mAt;
        }
        return mAt > start;
    }

    bool ReadNumber(Value& value) {
        const std::size_t start = mAt;
        if (mAt < mText.size() && mText[mAt] == '-') {
            ++mAt;
        }
        if (mAt < mText.size() && mText[mAt] == '0') {
            ++mAt;
        } else if (!Digits()) {
            return Fail("something that isn't a value");
        }
        if (mAt < mText.size() && mText[mAt] == '.') {
            ++mAt;
            if (!Digits()) {
                return Fail("a number without digits after its point");
            }
        }
        if (mAt < mText.size() && (mText[mAt] == 'e' || mText[mAt] == 'E')) {
            ++mAt;
            if (mAt < mText.size() && (mText[mAt] == '+' || mText[mAt] == '-')) {
                ++mAt;
            }
            if (!Digits()) {
                return Fail("a number without digits in its exponent");
            }
        }
        value.mKind = Value::Kind::Number;
        value.mText = std::string(mText.substr(start, mAt - start));
        const std::from_chars_result result = std::from_chars(
            value.mText.data(), value.mText.data() + value.mText.size(), value.mNumber);
        if (result.ec != std::errc{}) {
            return Fail("a number out of range");
        }
        return true;
    }

    std::string_view mText;
    std::size_t mAt = 0;
    std::size_t mValueEnd = 0;
    std::string mError;
};

inline void AppendText(std::string& out, std::string_view text) {
    out += '"';
    for (const char c : text) {
        if (c == '"' || c == '\\') {
            out += '\\';
            out += c;
        } else if (static_cast<unsigned char>(c) < 0x20U) {
            constexpr std::string_view kHex = "0123456789abcdef";
            out += "\\u00";
            const auto byte = static_cast<std::size_t>(static_cast<unsigned char>(c));
            out += kHex[byte >> 4U];
            out += kHex[byte & 0xFU];
        } else {
            out += c;
        }
    }
    out += '"';
}

/// The value as JSON without spaces. Numbers keep their text.
inline void Write(std::string& out, const Value& value) {
    switch (value.mKind) {
    case Value::Kind::Null:
        out += "null";
        break;
    case Value::Kind::Bool:
        out += value.mBool ? "true" : "false";
        break;
    case Value::Kind::Number:
        out += value.mText;
        break;
    case Value::Kind::Text:
        AppendText(out, value.mText);
        break;
    case Value::Kind::List:
        out += '[';
        for (std::size_t i = 0; i < value.mItems.size(); ++i) {
            if (i > 0) {
                out += ',';
            }
            Write(out, value.mItems[i]);
        }
        out += ']';
        break;
    case Value::Kind::Object:
        out += '{';
        for (std::size_t i = 0; i < value.mMembers.size(); ++i) {
            if (i > 0) {
                out += ',';
            }
            AppendText(out, value.mMembers[i].mKey);
            out += ':';
            Write(out, value.mMembers[i].mValue);
        }
        out += '}';
        break;
    }
}

inline std::string Write(const Value& value) {
    std::string out;
    Write(out, value);
    return out;
}

} // namespace Json
