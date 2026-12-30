#include "Rules/Tokens.hpp"

#include "Rules/Utf8.hpp"

#include <algorithm>
#include <array>
#include <charconv>
#include <cstddef>
#include <format>
#include <optional>
#include <span>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

namespace CityGrammar::Detail {

namespace {

struct KeywordName {
    std::string_view mText;
    Keyword mKeyword;
};

constexpr std::array kKeywords = {
    KeywordName{.mText = "is", .mKeyword = Keyword::Is},
    KeywordName{.mText = "and", .mKeyword = Keyword::And},
    KeywordName{.mText = "or", .mKeyword = Keyword::Or},
    KeywordName{.mText = "not", .mKeyword = Keyword::Not},
    KeywordName{.mText = "min", .mKeyword = Keyword::Min},
    KeywordName{.mText = "max", .mKeyword = Keyword::Max},
    KeywordName{.mText = "rest", .mKeyword = Keyword::Rest},
    KeywordName{.mText = "repeat", .mKeyword = Keyword::Repeat},
    KeywordName{.mText = "at", .mKeyword = Keyword::At},
    KeywordName{.mText = "least", .mKeyword = Keyword::Least},
    KeywordName{.mText = "x", .mKeyword = Keyword::X},
    KeywordName{.mText = "from", .mKeyword = Keyword::From},
    KeywordName{.mText = "back", .mKeyword = Keyword::Back},
    KeywordName{.mText = "across", .mKeyword = Keyword::Across},
    KeywordName{.mText = "up", .mKeyword = Keyword::Up},
    KeywordName{.mText = "around", .mKeyword = Keyword::Around},
};

// The texts of kKeywords, in its order.
constexpr std::array<std::string_view, kKeywords.size()> kKeywordNames = [] {
    std::array<std::string_view, kKeywords.size()> names{};
    for (std::size_t i = 0; i < kKeywords.size(); ++i) {
        names.at(i) = kKeywords.at(i).mText;
    }
    return names;
}();

bool IsLetter(char32_t c) {
    // Any character above U+007F counts as a letter, so names can be in any language.
    constexpr char32_t kLastAscii = 0x7F;
    return (c >= U'a' && c <= U'z') || (c >= U'A' && c <= U'Z') || c > kLastAscii;
}

bool IsDigit(char32_t c) {
    return c >= U'0' && c <= U'9';
}

bool IsNamePart(char32_t c) {
    return IsLetter(c) || IsDigit(c) || c == U'_';
}

bool IsSpace(char32_t c) {
    return c == U' ' || c == U'\t' || c == U'\n' || c == U'\r';
}

std::optional<Symbol> SymbolOf(char32_t c, char32_t next) {
    switch (c) {
    case U'+':
        return Symbol::Plus;
    case U'-':
        return Symbol::Minus;
    case U'*':
        return Symbol::Times;
    case U'/':
        return Symbol::Divide;
    case U'(':
        return Symbol::Open;
    case U')':
        return Symbol::Close;
    case U',':
        return Symbol::Comma;
    case U':':
        return Symbol::Colon;
    case U'|':
        return Symbol::Bar;
    case U'{':
        return Symbol::OpenBrace;
    case U'}':
        return Symbol::CloseBrace;
    case U'%':
        return Symbol::Percent;
    case U'<':
        return next == U'=' ? Symbol::LessOrEqual : Symbol::Less;
    case U'>':
        return next == U'=' ? Symbol::GreaterOrEqual : Symbol::Greater;
    default:
        return std::nullopt;
    }
}

} // namespace

std::span<const std::string_view> KeywordNames() noexcept {
    return kKeywordNames;
}

std::vector<Token> Tokenise(std::string_view text) {
    const CodePoints decoded = DecodeUtf8(text);
    const std::vector<char32_t>& cps = decoded.mCodePoints;
    const std::size_t count = cps.size();
    const auto slice = [&](std::size_t from, std::size_t to) {
        return text.substr(decoded.mByteOffsets[from],
                           decoded.mByteOffsets[to] - decoded.mByteOffsets[from]);
    };
    const auto at = [&](std::size_t i) {
        return i < count ? cps[i] : U'\0';
    };

    std::vector<Token> tokens;
    std::size_t i = 0;
    while (true) {
        while (i < count && IsSpace(cps[i])) {
            ++i;
        }
        Token token{.mOffset = i};
        if (i == count) {
            if (!decoded.mValid) {
                token.mKind = TokenKind::Invalid;
                token.mProblem = "the text is not valid UTF-8 here";
                tokens.push_back(token);
            }
            token.mKind = TokenKind::End;
            token.mProblem.clear();
            tokens.push_back(std::move(token));
            return tokens;
        }
        const char32_t c = cps[i];
        std::size_t end = i + 1;
        if (IsDigit(c)) {
            while (IsDigit(at(end))) {
                ++end;
            }
            if (at(end) == U'.' && IsDigit(at(end + 1))) {
                end += 2;
                while (IsDigit(at(end))) {
                    ++end;
                }
            }
            token.mKind = TokenKind::Number;
            token.mText = slice(i, end);
            const char* first = token.mText.data();
            const auto [rest, problem] = std::from_chars(first, first + token.mText.size(),
                                                         token.mNumber, std::chars_format::fixed);
            if (problem != std::errc{}) {
                token.mKind = TokenKind::Invalid;
                token.mProblem = std::format("`{}` is too large a number", token.mText);
            }
        } else if (IsLetter(c)) {
            while (IsNamePart(at(end))) {
                ++end;
            }
            // A fact holds one dot, as in street.width.
            const bool dotted = at(end) == U'.' && IsLetter(at(end + 1));
            if (dotted) {
                end += 2;
                while (IsNamePart(at(end))) {
                    ++end;
                }
            }
            token.mKind = TokenKind::Name;
            token.mText = slice(i, end);
            const auto keyword = std::ranges::find(kKeywords, token.mText, &KeywordName::mText);
            if (!dotted && keyword != kKeywords.end()) {
                token.mKind = TokenKind::Keyword;
                token.mKeyword = keyword->mKeyword;
            }
        } else if (const std::optional<Symbol> symbol = SymbolOf(c, at(i + 1))) {
            if (*symbol == Symbol::LessOrEqual || *symbol == Symbol::GreaterOrEqual) {
                ++end;
            }
            token.mKind = TokenKind::Symbol;
            token.mSymbol = *symbol;
            token.mText = slice(i, end);
        } else {
            token.mKind = TokenKind::Invalid;
            token.mProblem = std::format("`{}` is not part of the notation", slice(i, end));
        }
        const bool invalid = token.mKind == TokenKind::Invalid;
        tokens.push_back(std::move(token));
        if (invalid) {
            tokens.push_back(Token{.mKind = TokenKind::End, .mOffset = i});
            return tokens;
        }
        i = end;
    }
}

} // namespace CityGrammar::Detail
