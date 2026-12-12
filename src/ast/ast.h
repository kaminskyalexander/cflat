#pragma once

#include "source_span.h"

#include <llvm/ADT/STLFunctionalExtras.h>
#include <llvm/Support/Error.h>

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <variant>
#include <vector>

namespace llvm {
class raw_ostream;
}

namespace cflat::ast {

/// Index into `Program::expressions`.
struct ExprId {
    std::size_t idx;
};

struct Number {
    std::int32_t value;
};

struct Null {};

struct Name {
    std::string spelling;
    SourceSpan span;
};

struct Variable {
    Name name;
};

using Arguments = std::vector<ExprId>;

struct Call {
    Name callee;
    Arguments arguments;
};

enum class UnaryOperator { AddressOf, Dereference, Negate, Positive };

const char* spelling(UnaryOperator op);

struct Unary {
    UnaryOperator op;
    ExprId operand;
};

enum class BinaryOperator { Add, Subtract, Multiply, Divide, Remainder };

const char* spelling(BinaryOperator op);

struct Binary {
    BinaryOperator op;
    ExprId lhs;
    ExprId rhs;
};

/// Implicit conversion inserted by semantic analysis.
struct LValueToRValue {
    ExprId operand;
};

struct Expr {
    using Data = std::variant<
        Number, Null, Variable, Call, Unary, Binary, LValueToRValue>;

    Data data;
    SourceSpan span;
};

enum class Comparison {
    Equal,
    NotEqual,
    Less,
    LessEqual,
    Greater,
    GreaterEqual,
};

const char* spelling(Comparison op);

struct Condition {
    Comparison op;
    ExprId lhs;
    ExprId rhs;
    SourceSpan span;
};

/// Index into `Program::statements`.
struct StmtId {
    std::size_t idx;
};

using Block = std::vector<StmtId>;

struct Assignment {
    ExprId target;
    ExprId value;
};

struct ExprStmt {
    ExprId expression;
};

using ElseClause = std::optional<Block>;

struct IfStmt {
    Condition condition;
    Block thenBody;
    ElseClause elseBody;
};

struct WhileStmt {
    Condition condition;
    Block body;
};

struct Stmt {
    std::variant<Assignment, ExprStmt, IfStmt, WhileStmt> data;
    SourceSpan span;
};

enum class Type { Int, IntPtr, Void };

const char* typeName(Type type);

struct Parameter {
    Type type;
    Name name;
    SourceSpan span;
};

struct Decl {
    Type type;
    Name name;
    ExprId initializer;
    SourceSpan span;
};

using Parameters = std::vector<Parameter>;
using Declarations = std::vector<Decl>;

struct Function {
    Name name;
    Parameters parameters;
    Declarations declarations;
    Block body;
    ExprId returnExpr;
    SourceSpan span;
};

struct Program {
    std::vector<Function> functions;
    std::vector<Expr> expressions;
    std::vector<Stmt> statements;
};

/// Perform a post-order traversal of the AST rooted at `root`.
/// Visits operands left-to-right before their parent, stopping on error.
llvm::Error visitPostOrder(
    const Program& program,
    ExprId root,
    llvm::function_ref<llvm::Error(ExprId, const Expr&)> visit);

void dump(const Program& program, llvm::raw_ostream& out);

} // namespace cflat::ast
