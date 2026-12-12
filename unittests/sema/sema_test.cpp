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

    // Returning *p reads the pointer, then the integer it points to.
    const ast::ExprId returned = program->functions.front().returnExpr;
    EXPECT_EQ(expressions[returned.idx].valueKind, sema::ValueKind::RValue);
    EXPECT_EQ(expressions[returned.idx].type, ast::Type::Int);
    const ast::ExprId deref = std::get<ast::LValueToRValue>(
        program->expressions[returned.idx].data).operand;
    const auto& unary = std::get<ast::Unary>(
        program->expressions[deref.idx].data);
    const ast::ExprId pointer = std::get<ast::LValueToRValue>(
        program->expressions[unary.operand.idx].data).operand;
    const sema::ExprInfo& param = expressions[pointer.idx];
    EXPECT_EQ(std::get<sema::ParameterId>(param.binding).idx, 0);
    EXPECT_EQ(param.type, ast::Type::IntPtr);
    EXPECT_EQ(param.valueKind, sema::ValueKind::LValue);
    EXPECT_EQ(expressions[deref.idx].type, ast::Type::Int);
    EXPECT_EQ(expressions[deref.idx].valueKind, sema::ValueKind::LValue);

    // The call refers to the function, the return to the new local.
    const ast::Function& main = program->functions[result->entry.idx];
    const auto& input = expressions[main.declarations[0].initializer.idx];
    EXPECT_EQ(std::get<sema::Builtin>(input.binding), sema::Builtin::GetChar);
    const auto& call = expressions[main.declarations[1].initializer.idx];
    EXPECT_EQ(std::get<sema::FunctionId>(call.binding).idx, 0);
    EXPECT_EQ(call.valueKind, sema::ValueKind::RValue);
    const ast::ExprId variable = std::get<ast::LValueToRValue>(
        program->expressions[main.returnExpr.idx].data).operand;
    const auto& local = expressions[variable.idx];
    EXPECT_EQ(std::get<sema::LocalId>(local.binding).idx, 1);
    EXPECT_EQ(local.valueKind, sema::ValueKind::LValue);
}

} // namespace
} // namespace cflat
