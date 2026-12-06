#include "lexer/lexer.h"
#include "parser/parser.h"
#include "sema/sema.h"

#include <gtest/gtest.h>

namespace cflat {
namespace {

TEST(Sema, ResolvesShadowedNamesAfterInitializers) {
    constexpr llvm::StringLiteral source(R"cpp(
        int read(int* p) { return *p; }
        int main() {
            int n = getchar();
            int read = read(&n);
            return read;
        }
    )cpp");
    llvm::Expected<std::vector<lex::Token>> tokens = lex::scan(source);
    if (!tokens)
        FAIL() << llvm::toString(tokens.takeError());
    llvm::Expected<ast::Program> program = parser::parse(*tokens);
    if (!program)
        FAIL() << llvm::toString(program.takeError());
    llvm::Expected<sema::Analysis> result = sema::analyze(*program);
    if (!result)
        FAIL() << llvm::toString(result.takeError());

    const auto& expressions = result->expressions;
    ASSERT_EQ(expressions.size(), program->expressions.size());
    ASSERT_EQ(result->entry.idx, 1u);

    // Dereferencing the pointer parameter yields an assignable integer.
    const ast::ExprId deref = program->functions.front().returnExpr;
    const auto& unary =
        std::get<ast::Unary>(program->expressions[deref.idx].data);
    const sema::ExprInfo& param = expressions[unary.operand.idx];
    EXPECT_EQ(std::get<sema::ParameterId>(param.binding).idx, 0);
    EXPECT_EQ(param.type, ast::Type::IntPtr);
    EXPECT_TRUE(param.assignable);
    EXPECT_EQ(expressions[deref.idx].type, ast::Type::Int);
    EXPECT_TRUE(expressions[deref.idx].assignable);

    // The call refers to the function, the return to the new local.
    const ast::Function& main = program->functions[result->entry.idx];
    const auto& input = expressions[main.declarations[0].initializer.idx];
    EXPECT_EQ(std::get<sema::Builtin>(input.binding), sema::Builtin::GetChar);
    const auto& call = expressions[main.declarations[1].initializer.idx];
    EXPECT_EQ(std::get<sema::FunctionId>(call.binding).idx, 0);
    EXPECT_FALSE(call.assignable);
    const auto& local = expressions[main.returnExpr.idx];
    EXPECT_EQ(std::get<sema::LocalId>(local.binding).idx, 1);
    EXPECT_TRUE(local.assignable);
}

} // namespace
} // namespace cflat
