#include "ast/ast.h"
#include "lexer/lexer.h"
#include "parser/parser.h"

#include <gtest/gtest.h>

namespace cflat {
namespace {

TEST(AST, PreservesSourceSpansAcrossEmptyProductions) {
    constexpr llvm::StringLiteral source(
        "int f(int* p) { int n = 0; if (p != NULL) { n = *p; } /* gap */ "
        "if (n < 0) {} else {} return n; }");
    llvm::Expected<std::vector<lex::Token>> tokens = lex::scan(source);
    if (!tokens)
        FAIL() << llvm::toString(tokens.takeError());
    llvm::Expected<ast::Program> program = parser::parse(*tokens);
    if (!program)
        FAIL() << llvm::toString(program.takeError());

    const auto text = [&](SourceSpan span) {
        return source.substr(span.begin, span.length);
    };

    // Check the spans of the function, parameter, and local declaration.
    ASSERT_EQ(program->functions.size(), 1);
    const ast::Function& function = program->functions.front();
    EXPECT_EQ(text(function.name.span), "f");
    EXPECT_EQ(text(function.span), source);
    ASSERT_EQ(function.parameters.size(), 1);
    EXPECT_EQ(text(function.parameters.front().name.span), "p");
    EXPECT_EQ(text(function.parameters.front().span), "int* p");
    ASSERT_EQ(function.declarations.size(), 1);
    EXPECT_EQ(text(function.declarations.front().name.span), "n");
    EXPECT_EQ(text(function.declarations.front().span), "int n = 0;");

    // Without an else, the if span ends at the closing brace.
    ASSERT_EQ(function.body.size(), 2);
    const ast::Stmt& first = program->statements.at(function.body[0].idx);
    EXPECT_EQ(text(first.span), "if (p != NULL) { n = *p; }");
    const ast::IfStmt& branch = std::get<ast::IfStmt>(first.data);
    EXPECT_EQ(text(branch.condition.span), "p != NULL");
    EXPECT_FALSE(branch.elseBody);

    // An explicit empty else still belongs to the if span.
    const ast::Stmt& second = program->statements.at(function.body[1].idx);
    EXPECT_EQ(text(second.span), "if (n < 0) {} else {}");
    const ast::IfStmt& next = std::get<ast::IfStmt>(second.data);
    ASSERT_TRUE(next.elseBody);
    EXPECT_TRUE(next.elseBody->empty());
}

} // namespace
} // namespace cflat
