#pragma once

#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

// Splits a text of a Rule File's notation into its words, numbers and symbols.

namespace CityGrammar::Detail {

/// A word of the notation, which can't be a name.
enum class Keyword : std::uint8_t {
    /// `is`
    Is,
    /// `and`
    And,
    /// `or`
    Or,
    /// `not`
    Not,
    /// `min`
    Min,
    /// `max`
    Max,
    /// `rest`
    Rest,
    /// `repeat`
    Repeat,
    /// `at`, the first word of `at least`
    At,
    /// `least`, the second word of `at least`
    Least,
    /// `x`
    X,
    /// `from`
    From,
    /// `back`
    Back,
    /// `across`
    Across,
    /// `up`
    Up,
    /// `around`
    Around,
};

/// An operator, a bracket or another sign of the notation.
enum class Symbol : std::uint8_t {
    /// `+`
    Plus,
    /// `-`
    Minus,
    /// `*`
    Times,
    /// `/`
    Divide,
    /// `(`
    Open,
    /// `)`
    Close,
    /// `,`
    Comma,
    /// `:`
    Colon,
    /// `|`
    Bar,
    /// `{`
    OpenBrace,
    /// `}`
    CloseBrace,
    /// `%`
    Percent,
    /// `<`
    Less,
    /// `<=`
    LessOrEqual,
    /// `>`
    Greater,
    /// `>=`
    GreaterOrEqual,
};

/// What a token is.
enum class TokenKind : std::uint8_t {
    /// Digits, maybe with a dot and more digits: Token::mNumber.
    Number,
    /// A name, such as `street.width` or `Front`, that is not a keyword.
    Name,
    /// A word of the notation: Token::mKeyword.
    Keyword,
    /// An operator or a bracket: Token::mSymbol.
    Symbol,
    /// The end of the text.
    End,
    /// Something that is not part of the notation: Token::mProblem says what.
    Invalid,
};

/// A word, number or symbol of the text.
struct Token {
    /// What the token is.
    TokenKind mKind = TokenKind::End;
    /// Where it starts, in code points from the start of the text.
    std::size_t mOffset = 0;
    /// The token as it stands in the text.
    std::string_view mText = {};
    /// The keyword, for TokenKind::Keyword.
    Keyword mKeyword = Keyword::Is;
    /// The symbol, for TokenKind::Symbol.
    Symbol mSymbol = Symbol::Plus;
    /// The number, for TokenKind::Number.
    double mNumber = 0.0;
    /// What is wrong, for TokenKind::Invalid.
    std::string mProblem = {};
};

/// The words of the notation, such as "is" and "around", in the order of Keyword. `at` and `least`
/// are two of them, which only stand together.
[[nodiscard]] std::span<const std::string_view> KeywordNames() noexcept;

/// Splits `text` into tokens, which end with one of kind End. A character that is not part of the
/// notation, or a byte that is not UTF-8, becomes a token of kind Invalid, and nothing after it is
/// read. The tokens' mText views `text`, which must outlive them.
[[nodiscard]] std::vector<Token> Tokenise(std::string_view text);

} // namespace CityGrammar::Detail
