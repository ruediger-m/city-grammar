#include "Rules/Notation.hpp"

#include "Basics/Assert.hpp"
#include "Rules/Facts.hpp"
#include "Rules/Suggestion.hpp"
#include "Rules/Utf8.hpp"

#include <CityGrammar/Result.hpp>

#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <format>
#include <iterator>
#include <limits>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <variant>
#include <vector>

namespace CityGrammar::Detail {

namespace {

// ---- Tokens ------------------------------------------------------------------------------------

enum class Keyword : std::uint8_t {
    Is,
    And,
    Or,
    Not,
    Min,
    Max,
    Rest,
    Repeat,
    At,
    Least,
    X,
    From,
    Back,
    Across,
    Up,
    Around,
};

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

enum class Symbol : std::uint8_t {
    Plus,
    Minus,
    Times,
    Divide,
    Open,
    Close,
    Comma,
    Colon,
    Bar,
    OpenBrace,
    CloseBrace,
    Percent,
    Less,
    LessOrEqual,
    Greater,
    GreaterOrEqual,
};

enum class TokenKind : std::uint8_t { Number, Name, Keyword, Symbol, End, Invalid };

struct Token {
    TokenKind mKind = TokenKind::End;
    // In code points from the start of the text.
    std::size_t mOffset = 0;
    // The token as it stands in the text.
    std::string_view mText = {};
    Keyword mKeyword = Keyword::Is;
    Symbol mSymbol = Symbol::Plus;
    double mNumber = 0.0;
    // For TokenKind::Invalid: what is wrong.
    std::string mProblem = {};
};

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

// Splits the text into tokens, which end with one of kind End. A character that is not part of the
// notation, or a byte that is not UTF-8, becomes a token of kind Invalid, and nothing after it is
// read.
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

// ---- Exact sums of percentages -----------------------------------------------------------------

// A sum of decimal numbers such as "12.5", kept exactly, so that 33.3 + 33.3 + 33.4 is 100.
class DecimalSum {
public:
    // Adds a number of digits, maybe with a dot and more digits.
    void Add(std::string_view number) {
        const std::size_t dot = number.find('.');
        const std::string_view whole = number.substr(0, dot);
        const std::string_view fraction =
            dot == std::string_view::npos ? std::string_view{} : number.substr(dot + 1);
        if (fraction.size() > mFraction.size()) {
            mFraction.resize(fraction.size(), 0);
        }
        unsigned carry = 0;
        for (std::size_t i = mFraction.size(); i-- > 0;) {
            const unsigned digit =
                i < fraction.size() ? static_cast<unsigned>(fraction[i] - '0') : 0;
            const unsigned sum = mFraction[i] + digit + carry;
            constexpr unsigned kBase = 10;
            mFraction[i] = static_cast<std::uint8_t>(sum % kBase);
            carry = sum / kBase;
        }
        AddWhole(carry);
        std::uint64_t value = 0;
        for (const char digit : whole) {
            constexpr std::uint64_t kBase = 10;
            const auto next = static_cast<std::uint64_t>(digit - '0');
            value = value > kCap / kBase ? kCap : std::min(kCap, value * kBase + next);
        }
        AddWhole(value);
    }

    // Below 0, 0 or above 0 when the sum is less than, equal to or more than `whole`.
    [[nodiscard]] int CompareWith(std::uint64_t whole) const {
        if (mWhole != whole) {
            return mWhole < whole ? -1 : 1;
        }
        return std::ranges::any_of(mFraction, [](std::uint8_t digit) { return digit != 0; }) ? 1
                                                                                             : 0;
    }

    // The sum as decimal digits, without zeros at the end of its fraction.
    [[nodiscard]] std::string Text() const {
        std::string text = std::format("{}", mWhole);
        std::size_t length = mFraction.size();
        while (length > 0 && mFraction[length - 1] == 0) {
            --length;
        }
        if (length > 0) {
            text += '.';
            for (std::size_t i = 0; i < length; ++i) {
                text += static_cast<char>('0' + mFraction[i]);
            }
        }
        return text;
    }

private:
    // Sums stop growing here, far above any sum that could be right.
    static constexpr std::uint64_t kCap = 1'000'000'000'000'000'000;

    void AddWhole(std::uint64_t value) { mWhole = std::min(kCap, mWhole + std::min(kCap, value)); }

    std::uint64_t mWhole = 0;
    std::vector<std::uint8_t> mFraction;
};

// ---- The reader -------------------------------------------------------------------------------

// What a piece of a calculation or a condition gives, before the reader knows which of the two it
// is part of.
enum class OperandType : std::uint8_t {
    // A number: Operand::mCalculation.
    Number,
    // Yes or no: Operand::mCondition.
    YesNo,
    // A name with words as values: Operand::mName.
    Words,
    // A name that is none of the names of the Scope: a word, or a mistake.
    Word,
    // Something with a mistake already reported.
    Invalid,
};

struct Operand {
    OperandType mType = OperandType::Invalid;
    std::size_t mOffset = 0;
    // The name, when the operand is one name alone, for messages.
    std::string_view mText = {};
    std::unique_ptr<Calculation> mCalculation = nullptr;
    std::unique_ptr<Condition> mCondition = nullptr;
    std::unique_ptr<Name> mName = nullptr;
};

Operand Invalid(std::size_t offset) {
    return Operand{.mType = OperandType::Invalid, .mOffset = offset};
}

Operand FromCalculation(Calculation calculation) {
    const std::size_t offset = calculation.mOffset;
    return Operand{.mType = OperandType::Number,
                   .mOffset = offset,
                   .mCalculation = std::make_unique<Calculation>(std::move(calculation))};
}

Operand FromCondition(Condition condition) {
    const std::size_t offset = condition.mOffset;
    return Operand{.mType = OperandType::YesNo,
                   .mOffset = offset,
                   .mCondition = std::make_unique<Condition>(std::move(condition))};
}

std::optional<Comparison> ComparisonOf(const Token& token) {
    if (token.mKind == TokenKind::Keyword && token.mKeyword == Keyword::Is) {
        return Comparison::Is;
    }
    if (token.mKind != TokenKind::Symbol) {
        return std::nullopt;
    }
    switch (token.mSymbol) {
    case Symbol::Less:
        return Comparison::Less;
    case Symbol::LessOrEqual:
        return Comparison::LessOrEqual;
    case Symbol::Greater:
        return Comparison::Greater;
    case Symbol::GreaterOrEqual:
        return Comparison::GreaterOrEqual;
    default:
        return std::nullopt;
    }
}

std::string WithSuggestion(std::string message, std::optional<std::string_view> suggestion) {
    if (suggestion.has_value()) {
        message += std::format(". Did you mean `{}`?", *suggestion);
    }
    return message;
}

bool IsWordResult(const NumberOrWord& result) {
    return std::holds_alternative<std::string>(result);
}

class Reader {
public:
    Reader(std::string_view text, const Scope& scope) : mScope(scope), mTokens(Tokenise(text)) {}

    Result<Calculation> WholeCalculation() {
        Operand operand = ReadOr();
        if (!mStopped && RequireNumber(operand)) {
            ExpectEnd("an operator or the end of the text");
        }
        if (mMistake.has_value()) {
            return Failure();
        }
        return std::move(*operand.mCalculation);
    }

    Result<Condition> WholeCondition() {
        Operand operand = ReadOr();
        if (!mStopped && RequireCondition(operand)) {
            ExpectEnd("`and`, `or` or the end of the text");
        }
        if (mMistake.has_value()) {
            return Failure();
        }
        return std::move(*operand.mCondition);
    }

    Result<Shares> WholeShares() {
        Shares shares;
        SharesSum sum;
        do {
            std::optional<Share> share = ReadShare(sum);
            if (!share.has_value()) {
                return Failure();
            }
            shares.mParts.push_back(std::move(*share));
        } while (TakeSymbol(Symbol::Bar));
        if (!ExpectEnd("`|` or the end of the text")) {
            return Failure();
        }
        if (!mMistake.has_value()) {
            CheckSum(sum);
        }
        if (mMistake.has_value()) {
            return Failure();
        }
        return shares;
    }

    Result<Rule> WholeRule() {
        const Token& first = Peek();
        Rule rule{.mOffset = first.mOffset};
        if (first.mKind == TokenKind::Name) {
            Take();
            rule.mKind = RuleKind::Shape;
            rule.mShape = ResolveShape(first);
        } else if (const std::optional<CutDirection> direction = DirectionOf(first)) {
            Take();
            rule.mKind = RuleKind::Cut;
            rule.mDirection = *direction;
            ReadCut(rule, first);
        } else {
            Expected("`back`, `across`, `up`, `around` or the name of a shape");
        }
        if (!mStopped) {
            ExpectEnd("the end of the text");
        }
        if (mMistake.has_value()) {
            return Failure();
        }
        return rule;
    }

private:
    struct Mistake {
        std::size_t mOffset;
        std::string mMessage;
    };

    // What the shares add up to, as far as they are read.
    struct SharesSum {
        DecimalSum mPercent;
        // The percentages and every Slider at its max, added as decimals like the percentages, so
        // that rounding can't push them above 100.
        DecimalSum mAtSliderMax;
        std::optional<std::size_t> mFirstSlider;
        bool mRest = false;
    };

    // ---- Tokens and mistakes

    [[nodiscard]] const Token& Peek() const { return mTokens[mNext]; }

    const Token& Take() {
        const Token& token = mTokens[mNext];
        if (token.mKind != TokenKind::End) {
            ++mNext;
        }
        return token;
    }

    [[nodiscard]] bool IsKeyword(Keyword keyword) const {
        return Peek().mKind == TokenKind::Keyword && Peek().mKeyword == keyword;
    }

    [[nodiscard]] bool IsSymbol(Symbol symbol) const {
        return Peek().mKind == TokenKind::Symbol && Peek().mSymbol == symbol;
    }

    bool TakeSymbol(Symbol symbol) {
        if (!IsSymbol(symbol)) {
            return false;
        }
        Take();
        return true;
    }

    // Notes a mistake. Of several, the one that starts first wins, and of two at the same place the
    // first one found.
    void Report(std::size_t offset, std::string message) {
        if (!mMistake.has_value() || offset < mMistake->mOffset) {
            mMistake = Mistake{.mOffset = offset, .mMessage = std::move(message)};
        }
    }

    // Notes a mistake of syntax, after which nothing further is read.
    void Stop(std::size_t offset, std::string message) {
        Report(offset, std::move(message));
        mStopped = true;
    }

    // Stops at the next token, which is not `what` was expected.
    void Expected(std::string_view what) {
        const Token& token = Peek();
        if (token.mKind == TokenKind::Invalid) {
            Stop(token.mOffset, token.mProblem);
        } else if (token.mKind == TokenKind::End) {
            Stop(token.mOffset, std::format("expected {}, but the text ends", what));
        } else {
            Stop(token.mOffset, std::format("expected {}, but found `{}`", what, token.mText));
        }
    }

    bool Expect(Symbol symbol, std::string_view what) {
        if (TakeSymbol(symbol)) {
            return true;
        }
        Expected(what);
        return false;
    }

    bool ExpectEnd(std::string_view what) {
        if (Peek().mKind == TokenKind::End) {
            return true;
        }
        Expected(what);
        return false;
    }

    [[nodiscard]] Unexpected Failure() const {
        // Columns count from 1. A text of more than 2^31 code points is cut short in the count.
        const std::size_t offset = mMistake.has_value() ? mMistake->mOffset : 0;
        constexpr auto kLargest =
            static_cast<std::size_t>(std::numeric_limits<std::int32_t>::max());
        return Unexpected(Error{
            .mCode = ErrorCode::RuleFileInvalid,
            .mMessage = mMistake.has_value() ? mMistake->mMessage : std::string{},
            .mColumn = static_cast<std::int32_t>(std::min(offset + 1, kLargest)),
        });
    }

    // ---- Names

    // The Slider called `name`, or null when there is none.
    [[nodiscard]] const Slider* FindSlider(std::string_view name) const {
        const auto slider = std::ranges::find(mScope.mSliders, name, &Slider::mName);
        return slider == mScope.mSliders.end() ? nullptr : &*slider;
    }

    // The choice called `name`, allowed here or not, or null when there is none.
    [[nodiscard]] const Choice* FindChoice(std::string_view name) const {
        const auto choice = std::ranges::find(mScope.mChoices, name, &Choice::mName);
        return choice == mScope.mChoices.end() ? nullptr : &*choice;
    }

    [[nodiscard]] bool FactAllowed(std::string_view name) const {
        return std::ranges::find(mScope.mFacts, name) != mScope.mFacts.end();
    }

    [[nodiscard]] std::vector<std::string_view> AllowedFacts() const {
        std::vector<std::string_view> names;
        for (const std::string& fact : mScope.mFacts) {
            if (FindFact(fact) != nullptr) {
                names.emplace_back(fact);
            }
        }
        return names;
    }

    [[nodiscard]] std::vector<std::string_view> AllowedChoices() const {
        std::vector<std::string_view> names;
        for (const Choice& choice : mScope.mChoices) {
            if (choice.mAllowed) {
                names.emplace_back(choice.mName);
            }
        }
        return names;
    }

    // The names that give values here: Sliders, choices and facts.
    [[nodiscard]] std::vector<std::string_view> ValueNames() const {
        std::vector<std::string_view> names;
        for (const Slider& slider : mScope.mSliders) {
            names.emplace_back(slider.mName);
        }
        std::ranges::copy(AllowedChoices(), std::back_inserter(names));
        std::ranges::copy(AllowedFacts(), std::back_inserter(names));
        return names;
    }

    // The words that a name of OperandType::Words can be.
    [[nodiscard]] std::vector<std::string_view> WordsOf(const Name& name) const {
        std::vector<std::string_view> words;
        if (name.mKind == NameKind::Fact) {
            std::ranges::copy(Facts()[name.mIndex].mWords, std::back_inserter(words));
        } else if (name.mKind == NameKind::Choice) {
            for (const NumberOrWord& result : mScope.mChoices[name.mIndex].mResults) {
                if (const auto* word = std::get_if<std::string>(&result)) {
                    words.emplace_back(*word);
                }
            }
        }
        return words;
    }

    void ReportUnknownName(std::size_t offset, std::string_view text) {
        // A fact holds a dot, and only facts do.
        if (text.find('.') != std::string_view::npos) {
            Report(offset, WithSuggestion(std::format("no fact called `{}`", text),
                                          SuggestName(text, AllowedFacts())));
        } else {
            Report(offset,
                   WithSuggestion(std::format("no Slider, choice or fact called `{}`", text),
                                  SuggestName(text, ValueNames())));
        }
    }

    void ReportNotAllowed(std::size_t offset, std::string_view text) {
        Report(offset, std::format("`{}` can't be used here", text));
    }

    // A name in a calculation or a condition.
    Operand ReadName(const Token& token) {
        Operand operand{.mOffset = token.mOffset, .mText = token.mText};
        Name name{.mText = std::string(token.mText), .mOffset = token.mOffset};
        if (const Fact* fact = FindFact(token.mText)) {
            if (!FactAllowed(token.mText)) {
                ReportNotAllowed(token.mOffset, token.mText);
                return Invalid(token.mOffset);
            }
            name.mKind = NameKind::Fact;
            name.mIndex = static_cast<std::size_t>(fact - Facts().data());
            switch (fact->mKind) {
            case FactKind::Number:
                operand.mType = OperandType::Number;
                operand.mCalculation =
                    std::make_unique<Calculation>(Calculation{.mKind = CalculationKind::Name,
                                                              .mOffset = token.mOffset,
                                                              .mName = std::move(name)});
                return operand;
            case FactKind::YesNo:
                operand.mType = OperandType::YesNo;
                operand.mCondition =
                    std::make_unique<Condition>(Condition{.mKind = ConditionKind::Fact,
                                                          .mOffset = token.mOffset,
                                                          .mName = std::move(name)});
                return operand;
            case FactKind::Words:
                operand.mType = OperandType::Words;
                operand.mName = std::make_unique<Name>(std::move(name));
                return operand;
            }
        }
        if (const Slider* slider = FindSlider(token.mText)) {
            name.mKind = NameKind::Slider;
            name.mIndex = static_cast<std::size_t>(slider - mScope.mSliders.data());
        } else if (const Choice* choice = FindChoice(token.mText)) {
            if (!choice->mAllowed) {
                ReportNotAllowed(token.mOffset, token.mText);
                return Invalid(token.mOffset);
            }
            name.mKind = NameKind::Choice;
            name.mIndex = static_cast<std::size_t>(choice - mScope.mChoices.data());
            if (std::ranges::any_of(choice->mResults, IsWordResult)) {
                operand.mType = OperandType::Words;
                operand.mName = std::make_unique<Name>(std::move(name));
                return operand;
            }
        } else {
            operand.mType = OperandType::Word;
            return operand;
        }
        operand.mType = OperandType::Number;
        operand.mCalculation = std::make_unique<Calculation>(Calculation{
            .mKind = CalculationKind::Name, .mOffset = token.mOffset, .mName = std::move(name)});
        return operand;
    }

    // Reports a mistake unless `operand` is a number, and then makes it Invalid.
    bool RequireNumber(Operand& operand) {
        switch (operand.mType) {
        case OperandType::Number:
            return true;
        case OperandType::Invalid:
            return false;
        case OperandType::YesNo:
            Report(operand.mOffset,
                   operand.mText.empty()
                       ? std::string("a condition can't be used in a calculation")
                       : std::format("`{}` is yes or no and can't be used in a calculation",
                                     operand.mText));
            break;
        case OperandType::Words:
            Report(operand.mOffset,
                   std::format("`{}` has words as values and can't be used in a calculation",
                               operand.mText));
            break;
        case OperandType::Word:
            ReportUnknownName(operand.mOffset, operand.mText);
            break;
        }
        operand.mType = OperandType::Invalid;
        return false;
    }

    // Reports a mistake unless `operand` is yes or no, and then makes it Invalid.
    bool RequireCondition(Operand& operand) {
        switch (operand.mType) {
        case OperandType::YesNo:
            return true;
        case OperandType::Invalid:
            return false;
        case OperandType::Number:
            Report(operand.mOffset,
                   operand.mText.empty()
                       ? std::string("a calculation is a number, not yes or no: compare it with "
                                     "`is`, `<`, `<=`, `>` or `>=`")
                       : std::format("`{}` is a number, not yes or no", operand.mText));
            break;
        case OperandType::Words: {
            const std::vector<std::string_view> words = WordsOf(*operand.mName);
            Report(operand.mOffset,
                   std::format("`{}` has words as values: compare it with one of them, as in "
                               "`{} is {}`",
                               operand.mText, operand.mText, words.empty() ? "..." : words[0]));
            break;
        }
        case OperandType::Word:
            ReportUnknownName(operand.mOffset, operand.mText);
            break;
        }
        operand.mType = OperandType::Invalid;
        return false;
    }

    // ---- Calculations and conditions, from the loosest level to the tightest
    //
    // Brackets nest by recursion through all these functions, so they keep only operands on the
    // stack and leave building the nodes, and the messages, to functions of their own. That keeps
    // kMostBrackets levels well within the stack of a debug build.

    Operand ReadOr() { return ReadChain(Keyword::Or, ConditionKind::Or, &Reader::ReadAnd); }

    Operand ReadAnd() { return ReadChain(Keyword::And, ConditionKind::And, &Reader::ReadNot); }

    // Parts joined by `and` or by `or`, kept as one flat list.
    Operand ReadChain(Keyword joiner, ConditionKind kind, Operand (Reader::*readPart)()) {
        Operand first = (this->*readPart)();
        if (mStopped || !IsKeyword(joiner)) {
            return first;
        }
        std::vector<Operand> parts;
        parts.push_back(std::move(first));
        bool valid = RequireCondition(parts.back());
        while (IsKeyword(joiner)) {
            Take();
            parts.push_back((this->*readPart)());
            if (mStopped) {
                return Invalid(parts.front().mOffset);
            }
            valid = RequireCondition(parts.back()) && valid;
        }
        return valid ? JoinConditions(kind, parts) : Invalid(parts.front().mOffset);
    }

    static Operand JoinConditions(ConditionKind kind, std::vector<Operand>& parts) {
        Condition chain{.mKind = kind, .mOffset = parts.front().mOffset};
        for (Operand& part : parts) {
            chain.mParts.push_back(std::move(*part.mCondition));
        }
        return FromCondition(std::move(chain));
    }

    Operand ReadNot() {
        if (!IsKeyword(Keyword::Not)) {
            return ReadComparison();
        }
        // Many `not` in a row are one node, which keeps the tree flat.
        const std::size_t offset = Peek().mOffset;
        std::size_t nots = 0;
        while (IsKeyword(Keyword::Not)) {
            Take();
            ++nots;
        }
        Operand part = ReadComparison();
        if (mStopped || !RequireCondition(part)) {
            return Invalid(offset);
        }
        return Negate(offset, nots, part);
    }

    static Operand Negate(std::size_t offset, std::size_t nots, Operand& part) {
        Condition negation{.mKind = ConditionKind::Not, .mOffset = offset, .mNots = nots};
        negation.mParts.push_back(std::move(*part.mCondition));
        return FromCondition(std::move(negation));
    }

    Operand ReadComparison() {
        Operand left = ReadSum();
        if (mStopped) {
            return left;
        }
        const std::optional<Comparison> comparison = ComparisonOf(Peek());
        if (!comparison.has_value()) {
            return left;
        }
        Take();
        if (*comparison == Comparison::Is && left.mType == OperandType::Words) {
            return ReadIsWord(std::move(left));
        }
        // The left side is checked before the right one is read, since its mistake starts first.
        const bool leftValid = RequireLeftNumber(left);
        Operand right = ReadSum();
        if (mStopped) {
            return Invalid(left.mOffset);
        }
        if (ComparisonOf(Peek()).has_value()) {
            StopChainedComparison();
            return Invalid(left.mOffset);
        }
        if (!leftValid || !RequireRightNumber(*comparison, left, right)) {
            return Invalid(left.mOffset);
        }
        return Compare(*comparison, left, right);
    }

    static Operand Compare(Comparison comparison, Operand& left, Operand& right) {
        Condition node{
            .mKind = ConditionKind::Compare, .mOffset = left.mOffset, .mComparison = comparison};
        node.mSides.push_back(std::move(*left.mCalculation));
        node.mSides.push_back(std::move(*right.mCalculation));
        return FromCondition(std::move(node));
    }

    void StopChainedComparison() {
        Stop(Peek().mOffset, "comparisons don't chain: join two of them with `and`");
    }

    // The left side of a comparison other than `rank is big_city`.
    bool RequireLeftNumber(Operand& left) {
        if (left.mType == OperandType::Words) {
            Report(
                left.mOffset,
                std::format("`{}` has words as values, so only `is` can compare it", left.mText));
        } else if (left.mType == OperandType::YesNo) {
            Report(
                left.mOffset,
                left.mText.empty()
                    ? std::string("a condition can't be compared")
                    : std::format("`{}` is yes or no, and stands alone without `is`", left.mText));
        } else {
            return RequireNumber(left);
        }
        left.mType = OperandType::Invalid;
        return false;
    }

    // The right side of `comparison`, whose left side is a number.
    bool RequireRightNumber(Comparison comparison, const Operand& left, Operand& right) {
        const std::string what =
            left.mText.empty() ? std::string("a calculation") : std::format("`{}`", left.mText);
        if (right.mType == OperandType::Word) {
            // A misspelt name gets its suggestion. Otherwise, after `is`, the word may well be
            // meant as a word, but only `is` takes words, so after any other comparison it is no
            // name.
            const std::optional<std::string_view> suggestion =
                SuggestName(right.mText, ValueNames());
            if (suggestion.has_value() || comparison != Comparison::Is) {
                ReportUnknownName(right.mOffset, right.mText);
            } else {
                Report(right.mOffset,
                       std::format("{} is a number and can't be compared with the word `{}`", what,
                                   right.mText));
            }
            return false;
        }
        if (right.mType == OperandType::Words) {
            Report(right.mOffset,
                   std::format("{} is a number and can't be compared with `{}`, which has words "
                               "as values",
                               what, right.mText));
            return false;
        }
        return RequireNumber(right);
    }

    // `rank is big_city`, after the `is`.
    Operand ReadIsWord(Operand left) {
        const std::size_t offset = left.mOffset;
        const Token& word = Peek();
        if (word.mKind == TokenKind::Number) {
            Take();
            Report(word.mOffset,
                   std::format("`{}` has words as values and can't be compared with a number",
                               left.mText));
            return Invalid(offset);
        }
        if (word.mKind != TokenKind::Name) {
            Expected(std::format("one of the words of `{}`", left.mText));
            return Invalid(offset);
        }
        Take();
        const std::vector<std::string_view> words = WordsOf(*left.mName);
        if (std::ranges::find(words, word.mText) == words.end()) {
            Report(word.mOffset, WithSuggestion(std::format("`{}` is not a value of `{}`",
                                                            word.mText, left.mText),
                                                SuggestName(word.mText, words)));
            return Invalid(offset);
        }
        if (ComparisonOf(Peek()).has_value()) {
            StopChainedComparison();
            return Invalid(offset);
        }
        return FromCondition(Condition{.mKind = ConditionKind::IsWord,
                                       .mOffset = offset,
                                       .mName = std::move(*left.mName),
                                       .mWord = std::string(word.mText)});
    }

    Operand ReadSum() { return ReadTerms(Symbol::Plus, Symbol::Minus, &Reader::ReadProduct); }

    Operand ReadProduct() { return ReadTerms(Symbol::Times, Symbol::Divide, &Reader::ReadPrimary); }

    // Terms joined by two operators, `+` and `-` or `*` and `/`, kept as one flat list.
    Operand ReadTerms(Symbol firstSymbol, Symbol secondSymbol, Operand (Reader::*readTerm)()) {
        Operand first = (this->*readTerm)();
        if (mStopped || !(IsSymbol(firstSymbol) || IsSymbol(secondSymbol))) {
            return first;
        }
        std::vector<Operand> terms;
        std::vector<Operator> operators;
        terms.push_back(std::move(first));
        bool valid = RequireNumber(terms.back());
        while (IsSymbol(firstSymbol) || IsSymbol(secondSymbol)) {
            operators.push_back(OperatorOf(Take().mSymbol));
            terms.push_back((this->*readTerm)());
            if (mStopped) {
                return Invalid(terms.front().mOffset);
            }
            valid = RequireNumber(terms.back()) && valid;
        }
        return valid ? JoinTerms(terms, std::move(operators)) : Invalid(terms.front().mOffset);
    }

    static Operand JoinTerms(std::vector<Operand>& terms, std::vector<Operator> operators) {
        const bool sum =
            operators.front() == Operator::Plus || operators.front() == Operator::Minus;
        Calculation node{.mKind = sum ? CalculationKind::Sum : CalculationKind::Product,
                         .mOffset = terms.front().mOffset,
                         .mOperators = std::move(operators)};
        for (Operand& term : terms) {
            node.mTerms.push_back(std::move(*term.mCalculation));
        }
        return FromCalculation(std::move(node));
    }

    static Operator OperatorOf(Symbol symbol) {
        switch (symbol) {
        case Symbol::Minus:
            return Operator::Minus;
        case Symbol::Times:
            return Operator::Times;
        case Symbol::Divide:
            return Operator::Divide;
        default:
            return Operator::Plus;
        }
    }

    Operand ReadPrimary() {
        const Token& token = Peek();
        if (token.mKind == TokenKind::Number) {
            return ReadNumber();
        }
        if (token.mKind == TokenKind::Name) {
            return ReadName(Take());
        }
        if (IsSymbol(Symbol::Open)) {
            if (!OpenBracket()) {
                return Invalid(token.mOffset);
            }
            Operand inner = ReadOr();
            if (mStopped || !Expect(Symbol::Close, "`)`")) {
                return Invalid(token.mOffset);
            }
            --mBrackets;
            return inner;
        }
        if (IsKeyword(Keyword::Min) || IsKeyword(Keyword::Max)) {
            return ReadMinOrMax();
        }
        ExpectedOperand();
        return Invalid(token.mOffset);
    }

    void ExpectedOperand() { Expected("a number, a name or `(`"); }

    Operand ReadNumber() {
        const Token& token = Take();
        return FromCalculation(Calculation{
            .mKind = CalculationKind::Number, .mOffset = token.mOffset, .mNumber = token.mNumber});
    }

    // Takes a `(`, unless brackets would nest too deep.
    bool OpenBracket() {
        const Token& open = Take();
        if (++mBrackets > kMostBrackets) {
            Stop(open.mOffset, std::format("brackets nest more than {} deep", kMostBrackets));
            return false;
        }
        return true;
    }

    Operand ReadMinOrMax() {
        const Token& name = Take();
        const std::size_t offset = name.mOffset;
        if (!IsSymbol(Symbol::Open)) {
            ExpectedOpenAfter(name);
            return Invalid(offset);
        }
        if (!OpenBracket()) {
            return Invalid(offset);
        }
        Operand first = ReadOr();
        // Each is checked once it is read, since its mistake starts before what follows.
        const bool firstValid = !mStopped && RequireNumber(first);
        if (mStopped || !Expect(Symbol::Comma, "`,`")) {
            return Invalid(offset);
        }
        Operand second = ReadOr();
        const bool secondValid = !mStopped && RequireNumber(second);
        if (mStopped || !Expect(Symbol::Close, "`)`")) {
            return Invalid(offset);
        }
        --mBrackets;
        if (!firstValid || !secondValid) {
            return Invalid(offset);
        }
        return JoinMinOrMax(name, first, second);
    }

    void ExpectedOpenAfter(const Token& name) {
        Expected(std::format("`(` after `{}`", name.mText));
    }

    static Operand JoinMinOrMax(const Token& name, Operand& first, Operand& second) {
        Calculation node{.mKind = name.mKeyword == Keyword::Min ? CalculationKind::Min
                                                                : CalculationKind::Max,
                         .mOffset = name.mOffset};
        node.mTerms.push_back(std::move(*first.mCalculation));
        node.mTerms.push_back(std::move(*second.mCalculation));
        return FromCalculation(std::move(node));
    }

    // ---- Shares

    std::optional<Share> ReadShare(SharesSum& sum) {
        const Token& token = Peek();
        Share share{.mOffset = token.mOffset};
        if (token.mKind == TokenKind::Number) {
            Take();
            if (!Expect(Symbol::Percent, "`%` after the number")) {
                return std::nullopt;
            }
            share.mKind = ShareKind::Percent;
            share.mPercent = token.mNumber;
            sum.mPercent.Add(token.mText);
            sum.mAtSliderMax.Add(token.mText);
        } else if (IsKeyword(Keyword::Rest)) {
            Take();
            if (sum.mRest) {
                Report(token.mOffset, "`rest` can stand only once in shares");
            }
            sum.mRest = true;
            share.mKind = ShareKind::Rest;
        } else if (token.mKind == TokenKind::Name) {
            Take();
            share.mKind = ShareKind::Slider;
            share.mSlider = ResolveShareSlider(token, sum);
        } else {
            Expected("a percentage, a Slider or `rest`");
            return std::nullopt;
        }
        if (!Expect(Symbol::Colon, "`:`")) {
            return std::nullopt;
        }
        const Token& result = Peek();
        if (result.mKind == TokenKind::Number) {
            share.mResult = result.mNumber;
        } else if (result.mKind == TokenKind::Name) {
            share.mResult = std::string(result.mText);
        } else {
            Expected("a number or a word");
            return std::nullopt;
        }
        Take();
        return share;
    }

    Name ResolveShareSlider(const Token& token, SharesSum& sum) {
        Name name{
            .mKind = NameKind::Slider, .mText = std::string(token.mText), .mOffset = token.mOffset};
        const Slider* slider = FindSlider(token.mText);
        if (slider == nullptr) {
            const bool exists =
                FindFact(token.mText) != nullptr || FindChoice(token.mText) != nullptr;
            if (exists) {
                Report(token.mOffset,
                       std::format("`{}` is not a Slider: a share is a percentage, a Slider in % "
                                   "or `rest`",
                                   token.mText));
            } else {
                std::vector<std::string_view> candidates;
                for (const Slider& other : mScope.mSliders) {
                    if (other.mUnit == SliderUnit::Percent) {
                        candidates.emplace_back(other.mName);
                    }
                }
                Report(token.mOffset,
                       WithSuggestion(std::format("no Slider called `{}`", token.mText),
                                      SuggestName(token.mText, candidates)));
            }
            return name;
        }
        name.mIndex = static_cast<std::size_t>(slider - mScope.mSliders.data());
        if (slider->mUnit != SliderUnit::Percent) {
            Report(token.mOffset,
                   std::format("`{}` is in metres, but a share needs a Slider in %", token.mText));
            return name;
        }
        AddSliderMax(*slider, sum);
        if (!sum.mFirstSlider.has_value()) {
            sum.mFirstSlider = token.mOffset;
        }
        return name;
    }

    // Adds the max of `slider` to the sum, as the shortest decimal that reads back as it.
    static void AddSliderMax(const Slider& slider, SharesSum& sum) {
        CITY_GRAMMAR_ASSERT(std::isfinite(slider.mMax) && slider.mMax >= 0.0,
                            "the max of a Slider is a number, 0 or more");
        // Enough for every finite double without an exponent.
        constexpr std::size_t kLongestFixed = 400;
        std::array<char, kLongestFixed> digits{};
        const char* end = std::to_chars(digits.data(), digits.data() + digits.size(), slider.mMax,
                                        std::chars_format::fixed)
                              .ptr;
        sum.mAtSliderMax.Add(std::string_view(digits.data(), end));
    }

    void CheckSum(const SharesSum& sum) {
        if (sum.mFirstSlider.has_value() && !sum.mRest) {
            Report(*sum.mFirstSlider, "shares with a Slider need a `rest`");
        } else if (!sum.mRest && sum.mPercent.CompareWith(100) != 0) {
            Report(0, std::format("shares add up to {}", sum.mPercent.Text()));
        } else if (!sum.mFirstSlider.has_value() && sum.mPercent.CompareWith(100) > 0) {
            Report(0, std::format("shares add up to {}, more than 100", sum.mPercent.Text()));
        } else if (sum.mFirstSlider.has_value() && sum.mAtSliderMax.CompareWith(100) > 0) {
            Report(0,
                   std::format("shares add up to {} with every Slider at its `max`, more than 100",
                               sum.mAtSliderMax.Text()));
        }
    }

    // ---- Rules

    static std::optional<CutDirection> DirectionOf(const Token& token) {
        if (token.mKind != TokenKind::Keyword) {
            return std::nullopt;
        }
        switch (token.mKeyword) {
        case Keyword::Back:
            return CutDirection::Back;
        case Keyword::Across:
            return CutDirection::Across;
        case Keyword::Up:
            return CutDirection::Up;
        case Keyword::Around:
            return CutDirection::Around;
        default:
            return std::nullopt;
        }
    }

    void ReadCut(Rule& rule, const Token& direction) {
        const bool around = rule.mDirection == CutDirection::Around;
        if (around && mScope.mSection != Section::Placement) {
            Report(direction.mOffset, "`around` exists only in Placement");
        }
        if (IsKeyword(Keyword::From)) {
            const Token& from = Take();
            if (around) {
                Report(from.mOffset, "`around` takes no `from`");
            }
            if (Peek().mKind != TokenKind::Name) {
                Expected("a side after `from`");
                return;
            }
            rule.mFrom = ResolveSide(Take());
        }
        if (!Expect(Symbol::OpenBrace, "`{`")) {
            return;
        }
        do {
            std::optional<CutPart> part = ReadCutPart(around);
            if (!part.has_value()) {
                return;
            }
            rule.mParts.push_back(std::move(*part));
        } while (TakeSymbol(Symbol::Bar));
        Expect(Symbol::CloseBrace, "`|` or `}`");
    }

    std::optional<CutPart> ReadCutPart(bool around) {
        const Token& first = Peek();
        CutPart part{.mOffset = first.mOffset};
        if (IsKeyword(Keyword::Rest)) {
            Take();
            part.mKind = SizeKind::Rest;
        } else if (IsKeyword(Keyword::Repeat)) {
            Take();
            if (around) {
                Report(first.mOffset, "`around` takes no `repeat`");
            }
            part.mKind = SizeKind::Repeat;
            AddSize(part);
        } else if (IsKeyword(Keyword::At)) {
            Take();
            if (!IsKeyword(Keyword::Least)) {
                Expected("`least` after `at`");
                return std::nullopt;
            }
            Take();
            part.mKind = SizeKind::AtLeast;
            AddSize(part);
        } else {
            part.mKind = SizeKind::Length;
            AddSize(part);
            if (!mStopped && IsKeyword(Keyword::X)) {
                const Token& times = Take();
                if (around) {
                    Report(times.mOffset, "`around` takes no `x`");
                }
                part.mKind = SizeKind::Rectangle;
                AddSize(part);
            }
        }
        if (mStopped || !Expect(Symbol::Colon, "`:`")) {
            return std::nullopt;
        }
        if (Peek().mKind != TokenKind::Name) {
            Expected("the name of a shape");
            return std::nullopt;
        }
        part.mShape = ResolveShape(Take());
        return part;
    }

    // Reads a calculation and adds it to the sizes of `part`, when it is one without mistakes.
    void AddSize(CutPart& part) {
        Operand size = ReadOr();
        if (!mStopped && RequireNumber(size)) {
            part.mSizes.push_back(std::move(*size.mCalculation));
        }
    }

    Name ResolveShape(const Token& token) {
        Name name{.mText = std::string(token.mText), .mOffset = token.mOffset};
        const auto rule = std::ranges::find(mScope.mRules, token.mText);
        if (rule != mScope.mRules.end()) {
            name.mKind = NameKind::Rule;
            name.mIndex = static_cast<std::size_t>(rule - mScope.mRules.begin());
            return name;
        }
        name.mKind = NameKind::Shape;
        if (const Shape* shape = FindShape(token.mText)) {
            name.mIndex = static_cast<std::size_t>(shape - Shapes().data());
            if (shape->mSection != mScope.mSection) {
                ReportNotAllowed(token.mOffset, token.mText);
            }
            return name;
        }
        std::vector<std::string_view> candidates(mScope.mRules.begin(), mScope.mRules.end());
        for (const Shape& shape : Shapes()) {
            if (shape.mSection == mScope.mSection) {
                candidates.push_back(shape.mName);
            }
        }
        Report(token.mOffset, WithSuggestion(std::format("no shape called `{}`", token.mText),
                                             SuggestName(token.mText, candidates)));
        return name;
    }

    Side ResolveSide(const Token& token) {
        Side side{.mOffset = token.mOffset};
        constexpr std::array<std::string_view, 3> kSideWords = {"paired_side", "left", "right"};
        const bool placement = mScope.mSection == Section::Placement;
        if (const auto word = std::ranges::find(kSideWords, token.mText);
            word != kSideWords.end()) {
            if (!placement) {
                Report(token.mOffset, std::format("`{}` exists only in Placement", token.mText));
            }
            constexpr std::array kKinds = {SideKind::PairedSide, SideKind::Left, SideKind::Right};
            side.mKind = kKinds.at(static_cast<std::size_t>(word - kSideWords.begin()));
            return side;
        }
        side.mKind = SideKind::Choice;
        side.mChoice = Name{
            .mKind = NameKind::Choice, .mText = std::string(token.mText), .mOffset = token.mOffset};
        if (const Choice* choice = FindChoice(token.mText)) {
            side.mChoice.mIndex = static_cast<std::size_t>(choice - mScope.mChoices.data());
            const auto isSide = [](const NumberOrWord& result) {
                const auto* word = std::get_if<std::string>(&result);
                return word != nullptr && (*word == "left" || *word == "right");
            };
            if (!choice->mAllowed) {
                ReportNotAllowed(token.mOffset, token.mText);
            } else if (!std::ranges::all_of(choice->mResults, isSide)) {
                Report(token.mOffset,
                       std::format("`{}` has results other than `left` and `right`, so it can't "
                                   "name a side",
                                   token.mText));
            }
            return side;
        }
        const bool exists = FindFact(token.mText) != nullptr || FindSlider(token.mText) != nullptr;
        if (exists) {
            Report(token.mOffset,
                   std::format("`{}` is not a side: a side is `paired_side`, `left`, `right` or a "
                               "choice of `left` and `right`",
                               token.mText));
            return side;
        }
        std::vector<std::string_view> candidates = AllowedChoices();
        if (placement) {
            candidates.insert(candidates.end(), kSideWords.begin(), kSideWords.end());
        }
        Report(token.mOffset,
               WithSuggestion(std::format("no side or choice called `{}`", token.mText),
                              SuggestName(token.mText, candidates)));
        return side;
    }

    const Scope& mScope;
    std::vector<Token> mTokens;
    std::size_t mNext = 0;
    std::size_t mBrackets = 0;
    std::optional<Mistake> mMistake;
    bool mStopped = false;
};

} // namespace

Result<Calculation> ReadCalculation(std::string_view text, const Scope& scope) noexcept {
    return Reader(text, scope).WholeCalculation();
}

Result<Condition> ReadCondition(std::string_view text, const Scope& scope) noexcept {
    return Reader(text, scope).WholeCondition();
}

Result<Shares> ReadShares(std::string_view text, const Scope& scope) noexcept {
    return Reader(text, scope).WholeShares();
}

Result<Rule> ReadRule(std::string_view text, const Scope& scope) noexcept {
    return Reader(text, scope).WholeRule();
}

} // namespace CityGrammar::Detail
