#include "lexer/lexer.h"

#include <gtest/gtest.h>
#include <llvm/ADT/ArrayRef.h>
#include <llvm/Support/Error.h>

#include <algorithm>
#include <cstddef>
#include <ostream>
#include <utility>

namespace cflat::lex {

void printTo(TokenKind kind, std::ostream* out) {
    const llvm::StringRef name = tokenKindName(kind);
    if (name.empty()) {
        *out << "TokenKind(" << std::to_underlying(kind) << ')';
        return;
    }
    *out << name.str();
}

} // namespace cflat::lex

namespace {

using cflat::SourceSpan;
using cflat::lex::Identifier;
using cflat::lex::LexError;
using cflat::lex::Number;
using cflat::lex::Token;
using cflat::lex::TokenKind;

/// Scan source and compare token data and spans in order.
void expectTokens(llvm::StringRef source, llvm::ArrayRef<Token> expected) {
    llvm::Expected<std::vector<Token>> result = cflat::lex::scan(source);
    if (!result) {
        FAIL() << llvm::toString(result.takeError());
    }
    const std::size_t count = std::min(result->size(), expected.size());
    for (std::size_t idx = 0; idx < count; ++idx) {
        const SourceSpan& span = expected[idx].span;
        SCOPED_TRACE(::testing::Message()
            << "Token " << idx + 1 << " at byte " << span.begin);
        ASSERT_EQ((*result)[idx].data, expected[idx].data);
        ASSERT_EQ((*result)[idx].span.begin, span.begin);
        ASSERT_EQ((*result)[idx].span.length, span.length);
    }
    EXPECT_EQ(result->size(), expected.size());
}

void expectLexError(
        llvm::StringRef source, LexError::Kind kind, SourceSpan span) {
    auto result = cflat::lex::scan(source);
    ASSERT_FALSE(static_cast<bool>(result));
    llvm::handleAllErrors(result.takeError(), [&](const LexError& error) {
        EXPECT_EQ(error.kind, kind);
        EXPECT_EQ(error.span.begin, span.begin);
        EXPECT_EQ(error.span.length, span.length);
    });
}

TEST(Lexer, EmptyInput) {
    expectTokens("", {{TokenKind::End, {0, 0}}});
}

TEST(Lexer, WhitespaceOnly) {
    // \t horizontal tab
    // \r carriage return
    // \n line feed
    // \f form feed
    // \v vertical tab
    expectTokens("\t\r\n \f\v", {{TokenKind::End, {6, 0}}});
}

TEST(Lexer, Keywords) {
    expectTokens("\tint void if else while return NULL\n", {
        {TokenKind::Int,    {1, 3}},
        {TokenKind::Void,   {5, 4}},
        {TokenKind::If,     {10, 2}},
        {TokenKind::Else,   {13, 4}},
        {TokenKind::While,  {18, 5}},
        {TokenKind::Return, {24, 6}},
        {TokenKind::Null,   {31, 4}},
        {TokenKind::End,    {36, 0}},
    });
}

TEST(Lexer, Identifiers) {
    expectTokens(" \t\r\ninteger return42 _name a_1 null", {
        {Identifier{"integer"},     {4, 7}},
        {Identifier{"return42"},    {12, 8}},
        {Identifier{"_name"},       {21, 5}},
        {Identifier{"a_1"},         {27, 3}},
        {Identifier{"null"},        {31, 4}},
        {TokenKind::End,            {35, 0}},
    });
}

TEST(Lexer, Numbers) {
    expectTokens("0 42 2147483647", {
        {Number{0},             {0, 1}},
        {Number{42},            {2, 2}},
        {Number{2147483647},    {5, 10}},
        {TokenKind::End,        {15, 0}},
    });
}

TEST(Lexer, InvalidNumbers) {
    expectLexError(" 012", LexError::Kind::LeadingZero, {1, 3});
    expectLexError("2147483648", LexError::Kind::IntegerOutOfRange, {0, 10});
}

TEST(Lexer, Comments) {
    expectTokens("// 2147483648\n/* 012 */42// 000", {
        {Number{42},        {23, 2}},
        {TokenKind::End,    {31, 0}},
    });
}

TEST(Lexer, UnterminatedBlockComment) {
    expectLexError("x /* 012", LexError::Kind::UnterminatedBlockComment, {2, 2});
}

TEST(Lexer, SingleCharacterPunctuation) {
    expectTokens("(){},;=<>+-%&*/", {
        {TokenKind::LParen,     {0, 1}},
        {TokenKind::RParen,     {1, 1}},
        {TokenKind::LBrace,     {2, 1}},
        {TokenKind::RBrace,     {3, 1}},
        {TokenKind::Comma,      {4, 1}},
        {TokenKind::Semi,       {5, 1}},
        {TokenKind::Assign,     {6, 1}},
        {TokenKind::Less,       {7, 1}},
        {TokenKind::Greater,    {8, 1}},
        {TokenKind::Plus,       {9, 1}},
        {TokenKind::Minus,      {10, 1}},
        {TokenKind::Percent,    {11, 1}},
        {TokenKind::Amp,        {12, 1}},
        {TokenKind::Star,       {13, 1}},
        {TokenKind::Slash,      {14, 1}},
        {TokenKind::End,        {15, 0}},
    });
}

TEST(Lexer, TwoCharacterOperators) {
    expectTokens("==" "=" "!=" "=" "<=" "=" ">=" "=", {
        {TokenKind::Equal,          {0, 2}},
        {TokenKind::Assign,         {2, 1}},
        {TokenKind::NotEqual,       {3, 2}},
        {TokenKind::Assign,         {5, 1}},
        {TokenKind::LessEqual,      {6, 2}},
        {TokenKind::Assign,         {8, 1}},
        {TokenKind::GreaterEqual,   {9, 2}},
        {TokenKind::Assign,         {11, 1}},
        {TokenKind::End,            {12, 0}},
    });
}

TEST(Lexer, InvalidCharacters) {
    expectLexError("int @", LexError::Kind::UnexpectedCharacter, {4, 1});
    expectLexError("x !",   LexError::Kind::UnexpectedCharacter, {2, 1});
    expectLexError("!x",    LexError::Kind::UnexpectedCharacter, {0, 1});
}

} // namespace
