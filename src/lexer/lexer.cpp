#include "lexer.h"

#include <llvm/ADT/StringExtras.h>
#include <llvm/ADT/StringSwitch.h>
#include <llvm/Support/raw_ostream.h>

#include <cstddef>
#include <cstdint>

namespace cflat::lex {

namespace {

bool isIdentifierStart(char c) {
    return llvm::isAlpha(c) || c == '_';
}

bool isIdentifierContinue(char c) {
    return isIdentifierStart(c) || llvm::isDigit(c);
}

} // namespace

llvm::StringRef tokenKindName(TokenKind kind) {
    switch (kind) {
#define GET_TOKEN_KIND_NAMES
#include "token_kinds.generated.inc"
    }
    return {};
}

llvm::StringRef tokenName(const TokenData& token) {
    if (const TokenKind* kind = std::get_if<TokenKind>(&token))
        return tokenKindName(*kind);
    if (std::holds_alternative<Identifier>(token))
        return "Identifier";
    if (std::holds_alternative<Number>(token))
        return "Number";
    return {};
}

char LexError::ID = 0;

void LexError::log(llvm::raw_ostream& out) const {
    switch (kind) {
    case Kind::LeadingZero:
        out << "integer literal has a leading zero";
        return;
    case Kind::IntegerOutOfRange:
        out << "integer literal exceeds 2147483647";
        return;
    case Kind::UnterminatedBlockComment:
        out << "unterminated block comment";
        return;
    case Kind::UnexpectedCharacter:
        out << "unexpected character";
        return;
    }
}

std::error_code LexError::convertToErrorCode() const {
    return llvm::inconvertibleErrorCode();
}

void scanIdentifierOrKeyword(
        llvm::StringRef source,
        std::size_t& offset,
        std::vector<Token>& tokens) {
    const std::size_t begin = offset++;
    while (offset < source.size() && isIdentifierContinue(source[offset]))
        ++offset;

    const llvm::StringRef lexeme = source.slice(begin, offset);
    const TokenKind kind =
        llvm::StringSwitch<TokenKind>(lexeme)
            .Case("int",    TokenKind::Int)
            .Case("void",   TokenKind::Void)
            .Case("if",     TokenKind::If)
            .Case("else",   TokenKind::Else)
            .Case("while",  TokenKind::While)
            .Case("return", TokenKind::Return)
            .Case("NULL",   TokenKind::Null)
            .Default(TokenKind::Unknown);
    const SourceSpan span{begin, lexeme.size()};
    if (kind == TokenKind::Unknown) {
        tokens.emplace_back(Identifier{lexeme}, span);
    } else {
        tokens.emplace_back(kind, span);
    }
}

llvm::Error scanNumber(
        llvm::StringRef source,
        std::size_t& offset,
        std::vector<Token>& tokens) {
    const std::size_t begin = offset++;
    while (offset < source.size() && llvm::isDigit(source[offset]))
        ++offset;

    const llvm::StringRef spelling = source.slice(begin, offset);
    const SourceSpan span{begin, spelling.size()};
    if (spelling.front() == '0' && span.length > 1) {
        return llvm::make_error<LexError>(LexError::Kind::LeadingZero, span);
    }
    std::int32_t value;
    if (spelling.getAsInteger(10, value)) {
        return llvm::make_error<LexError>(
            LexError::Kind::IntegerOutOfRange, span);
    }

    tokens.emplace_back(Number{value}, span);
    return llvm::Error::success();
}

/// Try to skip a comment starting at the current slash.
llvm::Expected<bool> skipComment(llvm::StringRef source, std::size_t& offset) {
    if (offset + 1 == source.size()) {
        return false;
    }
    if (source[offset + 1] == '/') {
        const std::size_t end = source.find_first_of("\r\n", offset + 2);
        offset = (end == llvm::StringRef::npos) ? source.size() : end;
        return true;
    }
    if (source[offset + 1] == '*') {
        const std::size_t end = source.find("*/", offset + 2);
        if (end == llvm::StringRef::npos) {
            return llvm::make_error<LexError>(
                LexError::Kind::UnterminatedBlockComment,
                SourceSpan{offset, 2});
        }
        offset = end + 2;
        return true;
    }
    return false;
}

bool consumeEqual(llvm::StringRef source, std::size_t& offset) {
    if (offset < source.size() && source[offset] == '=') {
        ++offset;
        return true;
    }
    return false;
}

// Apparently, C calls these "punctuators"
// https://www.open-std.org/jtc1/sc22/wg14/www/docs/n3096.pdf
TokenKind scanPunctuatorKind(llvm::StringRef source, std::size_t& offset) {
    switch (source[offset++]) {
    case '(': return TokenKind::LParen;
    case ')': return TokenKind::RParen;
    case '{': return TokenKind::LBrace;
    case '}': return TokenKind::RBrace;
    case ',': return TokenKind::Comma;
    case ';': return TokenKind::Semi;
    case '+': return TokenKind::Plus;
    case '-': return TokenKind::Minus;
    case '*': return TokenKind::Star;
    case '/': return TokenKind::Slash;
    case '%': return TokenKind::Percent;
    case '&': return TokenKind::Amp;
    case '=': return consumeEqual(source, offset) ? TokenKind::Equal : TokenKind::Assign;
    case '!': return consumeEqual(source, offset) ? TokenKind::NotEqual : TokenKind::Unknown;
    case '<': return consumeEqual(source, offset) ? TokenKind::LessEqual : TokenKind::Less;
    case '>': return consumeEqual(source, offset) ? TokenKind::GreaterEqual : TokenKind::Greater;
    default:  return TokenKind::Unknown;
    }
}

llvm::Error scanPunctuator(
        llvm::StringRef source,
        std::size_t& offset,
        std::vector<Token>& tokens) {
    const std::size_t begin = offset;
    const TokenKind kind = scanPunctuatorKind(source, offset);
    const SourceSpan span{begin, offset - begin};
    if (kind == TokenKind::Unknown) {
        return llvm::make_error<LexError>(
            LexError::Kind::UnexpectedCharacter, span);
    }
    tokens.emplace_back(kind, span);
    return llvm::Error::success();
}

llvm::Expected<std::vector<Token>> scan(llvm::StringRef source) {
    std::vector<Token> tokens;
    std::size_t offset = 0;
    while (offset < source.size()) {
        const char first = source[offset];
        if (llvm::isSpace(first)) {
            ++offset;
            continue;
        }

        if (isIdentifierStart(first)) {
            scanIdentifierOrKeyword(source, offset, tokens);
            continue;
        }

        if (llvm::isDigit(first)) {
            if (llvm::Error error = scanNumber(source, offset, tokens))
                return error;
            continue;
        }

        if (first == '/') {
            llvm::Expected<bool> skipped = skipComment(source, offset);
            if (!skipped)
                return skipped.takeError();
            if (*skipped)
                continue;
        }

        if (llvm::Error error = scanPunctuator(source, offset, tokens))
            return error;
    }

    tokens.emplace_back(TokenKind::End, SourceSpan{offset, 0});
    return tokens;
}

void dumpTokens(llvm::ArrayRef<Token> tokens, llvm::raw_ostream& out) {
    for (const Token& token : tokens) {
        out << tokenName(token.data);
        if (const auto* identifier = std::get_if<Identifier>(&token.data))
            out << ' ' << identifier->spelling;
        else if (const auto* number = std::get_if<Number>(&token.data))
            out << ' ' << number->value;
        out << '\n';
    }
}

} // namespace cflat::lex
