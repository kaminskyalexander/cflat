#include "ast_builder.h"
#include "ast/ast.h"

#include <llvm/Support/ErrorHandling.h>

namespace cflat::parser {

ast::Name ASTBuilder::StackValue::identifier() const {
    auto token = std::get<const lex::Token*>(data);
    return {std::get<lex::Identifier>(token->data).spelling.str(), span};
}

void ASTBuilder::shift(const lex::Token& token) {
    values.push_back({&token, token.span});
}

SourceSpan ASTBuilder::reductionSpan(
        llvm::ArrayRef<StackValue> rhs, SourceSpan lookahead) {
    // Skip trailing zero-length spans that start at the next token.
    // For example: In "if (x == 0) {} return x;", NoElse starts at "return",
    // but the if statement ends at "}".
    while (!rhs.empty() && rhs.back().span.length == 0)
        rhs = rhs.drop_back();
    if (rhs.empty())
        return {lookahead.begin, 0};

    const std::size_t begin = rhs.front().span.begin;
    return {begin, rhs.back().span.end() - begin};
}

llvm::Error ASTBuilder::reduce(
        tables::ProductionKind kind, std::size_t length, SourceSpan lookahead) {
    if (length > values.size()) {
        return llvm::createStringError(
            "internal compiler error: reduction by production %zu "
            "requires %zu AST values, but the stack contains %zu",
            std::to_underlying(kind), length, values.size());
    }

    // Consume the RHS before replacing it with the LHS.
    llvm::MutableArrayRef<StackValue> rhs =
        llvm::MutableArrayRef(values).take_back(length);
    const SourceSpan span = reductionSpan(rhs, lookahead);
    Value value = reduceValue(kind, rhs, span);
    values.pop_back_n(length);
    values.push_back({std::move(value), span});
    return llvm::Error::success();
}

ast::ExprId ASTBuilder::addExpr(ast::Expr expr) {
    const ast::ExprId id{program.expressions.size()};
    program.expressions.push_back(std::move(expr));
    return id;
}

ast::StmtId ASTBuilder::addStmt(ast::Stmt stmt) {
    const ast::StmtId id{program.statements.size()};
    program.statements.push_back(std::move(stmt));
    return id;
}

ast::ExprId ASTBuilder::addBinaryExpr(
        ast::BinaryOperator op,
        llvm::MutableArrayRef<StackValue> rhs,
        SourceSpan span) {
    const ast::ExprId left  = rhs[0].take<ast::ExprId>();
    const ast::ExprId right = rhs[2].take<ast::ExprId>();
    return addExpr({ast::Binary{op, left, right}, span});
}

ast::ExprId ASTBuilder::addUnaryExpr(
        ast::UnaryOperator op,
        llvm::MutableArrayRef<StackValue> rhs,
        SourceSpan span) {
    return addExpr({ast::Unary{op, rhs[1].take<ast::ExprId>()}, span});
}

ASTBuilder::Value ASTBuilder::reduceValue(
        tables::ProductionKind kind,
        llvm::MutableArrayRef<StackValue> rhs,
        SourceSpan span) {
    using enum tables::ProductionKind;
    using BinOp = ast::BinaryOperator;
    using UnOp  = ast::UnaryOperator;
    switch (kind) {
    case ProgramStart:
    case FirstFunction:
    case AppendFunction:
        return std::monostate{};
    case FunctionDefinition:
        program.functions.push_back(ast::Function{
            .name           = rhs[1].identifier(),
            .parameters     = rhs[3].take<ast::Parameters>(),
            .declarations   = rhs[6].take<ast::Declarations>(),
            .body           = rhs[7].take<ast::Block>(),
            .returnExpr     = rhs[9].take<ast::ExprId>(),
            .span           = span});
        return std::monostate{};

    case NoParameters:
    case VoidParameters:
        return ast::Parameters{};
    case FirstParameter: {
        ast::Parameters parameters;
        parameters.push_back(rhs[0].take<ast::Parameter>());
        return parameters;
    }
    case AppendParameter: {
        ast::Parameters parameters = rhs[0].take<ast::Parameters>();
        parameters.push_back(rhs[2].take<ast::Parameter>());
        return parameters;
    }
    case ParameterDefinition:
        return ast::Parameter{
            .type = rhs[0].take<ast::Type>(),
            .name = rhs[1].identifier(),
            .span = span};
    case IntType:
        return ast::Type::Int;
    case PtrType:
        return ast::Type::IntPtr;

    case NoDeclarations:
        return ast::Declarations{};
    case AppendDeclaration: {
        ast::Declarations declarations = rhs[0].take<ast::Declarations>();
        declarations.push_back(rhs[1].take<ast::Decl>());
        return declarations;
    }
    case Declaration:
        return ast::Decl{
            .type           = rhs[0].take<ast::Type>(),
            .name           = rhs[1].identifier(),
            .initializer    = rhs[3].take<ast::ExprId>(),
            .span           = span};

    case NoStatements:
        return ast::Block{};
    case AppendStatement: {
        ast::Block statements = rhs[0].take<ast::Block>();
        statements.push_back(rhs[1].take<ast::StmtId>());
        return statements;
    }
    case Assignment:
        return addStmt({
            .data = ast::Assignment{
                .target     = rhs[0].take<ast::ExprId>(),
                .value      = rhs[2].take<ast::ExprId>()},
            .span = span});
    case ExpressionStatement:
        return addStmt({ast::ExprStmt{rhs[0].take<ast::ExprId>()}, span});
    case IfStatement:
        return addStmt({
            .data = ast::IfStmt{
                .condition  = rhs[2].take<ast::Condition>(),
                .thenBody   = rhs[5].take<ast::Block>(),
                .elseBody   = rhs[7].take<ast::ElseClause>()},
            .span = span});
    case NoElse:
        return ast::ElseClause{};
    case ElseBody:
        return ast::ElseClause{rhs[2].take<ast::Block>()};
    case WhileStatement:
        return addStmt({
            .data = ast::WhileStmt{
                .condition  = rhs[2].take<ast::Condition>(),
                .body       = rhs[5].take<ast::Block>()},
            .span = span});

    case Compare:
        return ast::Condition{
            .op     = rhs[1].take<ast::Comparison>(),
            .lhs    = rhs[0].take<ast::ExprId>(),
            .rhs    = rhs[2].take<ast::ExprId>(),
            .span   = span};

    case Equal:         return ast::Comparison::Equal;
    case NotEqual:      return ast::Comparison::NotEqual;
    case Less:          return ast::Comparison::Less;
    case LessEqual:     return ast::Comparison::LessEqual;
    case Greater:       return ast::Comparison::Greater;
    case GreaterEqual:  return ast::Comparison::GreaterEqual;

    case Add:           return addBinaryExpr(BinOp::Add,        rhs, span);
    case Subtract:      return addBinaryExpr(BinOp::Subtract,   rhs, span);
    case Multiply:      return addBinaryExpr(BinOp::Multiply,   rhs, span);
    case Divide:        return addBinaryExpr(BinOp::Divide,     rhs, span);
    case Remainder:     return addBinaryExpr(BinOp::Remainder,  rhs, span);

    case AddressOf:     return addUnaryExpr(UnOp::AddressOf,    rhs, span);
    case Dereference:   return addUnaryExpr(UnOp::Dereference,  rhs, span);
    case Negate:        return addUnaryExpr(UnOp::Negate,       rhs, span);
    case Positive:      return addUnaryExpr(UnOp::Positive,     rhs, span);

    case Number: {
        const lex::Token* token = rhs[0].take<const lex::Token*>();
        const lex::Number number = std::get<lex::Number>(token->data);
        return addExpr({ast::Number{number.value}, span});
    }
    case Null:
        return addExpr({ast::Null{}, span});
    case Variable:
        return addExpr({ast::Variable{rhs[0].identifier()}, span});
    case Call:
        return addExpr({
            .data = ast::Call{
                .callee = rhs[0].identifier(),
                .arguments = rhs[2].take<ast::Arguments>()},
            .span = span});
    case Group:
        return rhs[1].take<ast::ExprId>();

    case NoArguments:
        return ast::Arguments{};
    case FirstArgument:
        return ast::Arguments{rhs[0].take<ast::ExprId>()};
    case AppendArgument: {
        ast::Arguments arguments = rhs[0].take<ast::Arguments>();
        arguments.push_back(rhs[2].take<ast::ExprId>());
        return arguments;
    }

    // These productions pass their only child's value through unchanged.
    case SomeParameters:
    case SomeArguments:
    case TermExpression:
    case UnaryTerm:
    case PrimaryUnary:
        return std::move(rhs[0].data);
    }
    llvm_unreachable("unknown grammar production");
}

} // namespace cflat::parser
