#pragma once

#include "ast/ast.h"
#include "lexer/lexer.h"
#include "parser_tables.h"

#include <llvm/ADT/ArrayRef.h>
#include <llvm/ADT/SmallVector.h>
#include <llvm/Support/Error.h>

#include <cstddef>
#include <utility>
#include <variant>

namespace cflat::parser {

/// Keeps one semantic value per grammar symbol on the SLR(1) stack.
class ASTBuilder {
public:
    void shift(const lex::Token& token);
    llvm::Error reduce(
        tables::ProductionKind kind, std::size_t length, SourceSpan lookahead);

    ast::Program finish() && { return std::move(program); }

private:
    using Value = std::variant<
        std::monostate,
        const lex::Token*,
        ast::Type,
        ast::Parameter,
        ast::Parameters,
        ast::Decl,
        ast::Declarations,
        ast::StmtId,
        ast::Block,
        ast::ElseClause,
        ast::Comparison,
        ast::Condition,
        ast::ExprId,
        ast::Arguments>;

    struct StackValue {
        Value data;
        SourceSpan span;

        template<typename T>
        T take() {
            return std::get<T>(std::move(data));
        }

        ast::Name identifier() const;
    };

    static SourceSpan reductionSpan(
        llvm::ArrayRef<StackValue> rhs, SourceSpan lookahead);

    Value reduceValue(
        tables::ProductionKind kind,
        llvm::MutableArrayRef<StackValue> rhs,
        SourceSpan span);

    ast::ExprId addBinaryExpr(
        ast::BinaryOperator op,
        llvm::MutableArrayRef<StackValue> rhs,
        SourceSpan span);
    ast::ExprId addUnaryExpr(
        ast::UnaryOperator op,
        llvm::MutableArrayRef<StackValue> rhs,
        SourceSpan span);

    ast::ExprId addExpr(ast::Expr expr);
    ast::StmtId addStmt(ast::Stmt stmt);

    llvm::SmallVector<StackValue, 32> values;
    ast::Program program;
};

} // namespace cflat::parser
