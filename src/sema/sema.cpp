#include "sema.h"

#include <llvm/ADT/STLExtras.h>
#include <llvm/ADT/SmallVector.h>
#include <llvm/ADT/StringMap.h>
#include <llvm/Support/ErrorHandling.h>
#include <llvm/Support/FormatVariadic.h>
#include <llvm/Support/raw_ostream.h>

namespace cflat::sema {

char SemaError::ID = 0;

void SemaError::log(llvm::raw_ostream& out) const {
    out << diagnostic;
}

std::error_code SemaError::convertToErrorCode() const {
    return llvm::inconvertibleErrorCode();
}

namespace {

using ast::ExprId;
using ast::Type;
using enum Type;

struct Signature {
    Binding binding;
    Type result;
    llvm::SmallVector<Type, 2> parameters;
};

class Analyzer {
    using StmtStack = llvm::SmallVector<ast::StmtId, 16>;

    ast::Program& program;
    Analysis result{};
    llvm::StringMap<Signature> functions;
    llvm::StringMap<ExprInfo> variables;

    const ExprInfo& info(ExprId id) const {
        return result.expressions[id.idx];
    }

    SourceSpan span(ExprId id) const {
        return program.expressions[id.idx].span;
    }

    llvm::Error checkFunction(const ast::Function& function);
    llvm::Error checkName(const ast::Name& name) const;
    llvm::Error checkBlock(const ast::Block& block);
    llvm::Error checkAssignment(const ast::Assignment& assignment);
    llvm::Error checkIf(const ast::IfStmt& stmt, StmtStack& pending);
    llvm::Error checkWhile(const ast::WhileStmt& stmt, StmtStack& pending);
    llvm::Error checkCondition(const ast::Condition& condition);
    llvm::Error checkExpr(ExprId root);
    llvm::Error checkRValue(ExprId root);
    void convertToRValue(ExprId id);
    void convertOperands(const ast::Expr& expr);

    /// Check that the expression `id` has the `expected` type.
    /// @param context
    ///     Label used in type mismatch diagnostics, for example "assignment".
    /// @returns
    ///     Success or semantic error, for example
    ///     `error: assignment requires 'int', got 'int*'`.
    llvm::Error requireType(ExprId id, Type expected, llvm::StringRef context);

    llvm::Expected<ExprInfo> infer(const ast::Expr& expr) const;
    llvm::Expected<ExprInfo> lookupVariable(const ast::Name& name) const;
    llvm::Expected<ExprInfo> checkCall(const ast::Call& call) const;
    llvm::Expected<ExprInfo> checkUnary(const ast::Unary& unary) const;
    llvm::Expected<ExprInfo> checkBinary(
        const ast::Binary& binary, SourceSpan location) const;

public:
    explicit Analyzer(ast::Program& program) : program(program) {
        result.expressions.resize(program.expressions.size());
        functions["alloc"]   = {Builtin::Alloc, IntPtr, {Int}};
        functions["free"]    = {Builtin::Free, Void, {IntPtr}};
        functions["getchar"] = {Builtin::GetChar, Int, {}};
        functions["putchar"] = {Builtin::PutChar, Int, {Int}};
        functions["println"] = {Builtin::PrintLn, Void, {Int}};
    }

    llvm::Expected<Analysis> run();
};

llvm::Expected<Analysis> Analyzer::run() {
    for (const auto& [idx, function] : llvm::enumerate(program.functions)) {
        if (llvm::Error err = checkName(function.name))
            return err;
        const ast::Name& name = function.name;

        if (functions.contains(name.spelling))
            return llvm::make_error<SemaError>(
                name.span,
                llvm::formatv("redefinition of function '{0}'", name.spelling));

        if (name.spelling == "main" && !function.parameters.empty())
            return llvm::make_error<SemaError>(
                name.span, "'main' must take no parameters");

        // Register before checking the body to allow direct recursion.
        Signature signature{FunctionId{idx}, Int, {}};
        for (const ast::Parameter& parameter : function.parameters)
            signature.parameters.push_back(parameter.type);
        functions.try_emplace(name.spelling, std::move(signature));

        if (llvm::Error err = checkFunction(function))
            return err;

        variables.clear();
    }

    // Resolve the entry point last since main can appear anywhere in the file.
    const auto main = functions.find("main");
    if (main == functions.end()) {
        const std::size_t end = program.functions.empty()
            ? 0 : program.functions.back().span.end();
        return llvm::make_error<SemaError>(
            SourceSpan{end, 0}, "missing entry point 'main'");
    }
    result.entry = std::get<FunctionId>(main->second.binding);

    return std::move(result);
}

llvm::Error Analyzer::checkName(const ast::Name& identifier) const {
    const auto& [name, location] = identifier;
    const auto function = functions.find(name);
    if (function != functions.end() &&
        std::holds_alternative<Builtin>(function->second.binding))
        return llvm::make_error<SemaError>(
            location,
            llvm::formatv("'{0}' is reserved for a built-in function", name));
    if (variables.contains(name))
        return llvm::make_error<SemaError>(
            location,
            llvm::formatv("redefinition of variable '{0}'", name));
    return llvm::Error::success();
}

llvm::Error Analyzer::checkFunction(const ast::Function& function) {
    for (const auto& [idx, param] : llvm::enumerate(function.parameters)) {
        if (llvm::Error err = checkName(param.name))
            return err;
        variables[param.name.spelling] = ExprInfo{
            .type       = param.type,
            .valueKind  = ValueKind::LValue,
            .binding    = ParameterId{idx}};
    }

    for (const auto& [idx, decl] : llvm::enumerate(function.declarations)) {
        if (llvm::Error err = checkName(decl.name))
            return err;
        // The initializer still sees any function shadowed by this local.
        if (llvm::Error err = requireType(
                decl.initializer, decl.type, "initializer"))
            return err;
        variables[decl.name.spelling] = ExprInfo{
            .type       = decl.type,
            .valueKind  = ValueKind::LValue,
            .binding    = LocalId{idx}};
    }

    if (llvm::Error err = checkBlock(function.body))
        return err;
    return requireType(function.returnExpr, Int, "return expression");
}

llvm::Error Analyzer::checkBlock(const ast::Block& block) {
    StmtStack pending;
    const auto check = llvm::makeVisitor(
        [&](const ast::Assignment& stmt) { return checkAssignment(stmt); },
        [&](const ast::ExprStmt& stmt) { return checkRValue(stmt.expression); },
        [&](const ast::IfStmt& stmt) { return checkIf(stmt, pending); },
        [&](const ast::WhileStmt& stmt) { return checkWhile(stmt, pending); });

    llvm::append_range(pending, llvm::reverse(block));
    while (!pending.empty()) {
        const ast::StmtId id = pending.pop_back_val();
        const ast::Stmt& stmt = program.statements[id.idx];
        if (llvm::Error err = std::visit(check, stmt.data))
            return err;
    }
    return llvm::Error::success();
}

llvm::Error Analyzer::checkAssignment(const ast::Assignment& assignment) {
    if (llvm::Error err = checkExpr(assignment.target))
        return err;
    const ExprInfo& target = info(assignment.target);
    if (target.valueKind != ValueKind::LValue)
        return llvm::make_error<SemaError>(
            span(assignment.target),
            "left side of assignment is not assignable");
    return requireType(assignment.value, target.type, "assignment");
}

llvm::Error Analyzer::checkIf(const ast::IfStmt& stmt, StmtStack& pending) {
    if (llvm::Error err = checkCondition(stmt.condition))
        return err;
    // Push in reverse so the then block is checked first.
    if (stmt.elseBody)
        llvm::append_range(pending, llvm::reverse(*stmt.elseBody));
    llvm::append_range(pending, llvm::reverse(stmt.thenBody));
    return llvm::Error::success();
}

llvm::Error Analyzer::checkWhile(
        const ast::WhileStmt& stmt, StmtStack& pending) {
    if (llvm::Error err = checkCondition(stmt.condition))
        return err;
    llvm::append_range(pending, llvm::reverse(stmt.body));
    return llvm::Error::success();
}

llvm::Error Analyzer::checkCondition(const ast::Condition& condition) {
    if (llvm::Error err = checkRValue(condition.lhs))
        return err;
    const Type lhs = info(condition.lhs).type;
    if (lhs == Void)
        return llvm::make_error<SemaError>(
            span(condition.lhs), "cannot compare a void expression");
    return requireType(condition.rhs, lhs, "comparison");
}

llvm::Error Analyzer::requireType(
        ExprId id, Type expected, llvm::StringRef context) {
    if (llvm::Error err = checkRValue(id))
        return err;
    const Type actual = info(id).type;
    if (actual != expected)
        return llvm::make_error<SemaError>(
            span(id),
            llvm::formatv(
                "{0} requires '{1}', got '{2}'",
                context, typeName(expected), typeName(actual)));
    return llvm::Error::success();
}

void Analyzer::convertToRValue(ExprId id) {
    const ExprInfo original = info(id);
    if (original.valueKind == ValueKind::RValue)
        return;

    const ExprId operand{program.expressions.size()};
    ast::Expr lvalue = std::move(program.expressions[id.idx]);
    program.expressions[id.idx] = {ast::LValueToRValue{operand}, lvalue.span};
    program.expressions.push_back(std::move(lvalue));
    result.expressions[id.idx] = ExprInfo{original.type};
    result.expressions.push_back(original);
}

void Analyzer::convertOperands(const ast::Expr& expr) {
    llvm::SmallVector<ExprId, 2> operands;
    if (const ast::Unary* unary = std::get_if<ast::Unary>(&expr.data)) {
        if (unary->op != ast::UnaryOperator::AddressOf)
            operands.push_back(unary->operand);
    } else if (const ast::Binary* binary =
                   std::get_if<ast::Binary>(&expr.data)) {
        operands.push_back(binary->lhs);
        operands.push_back(binary->rhs);
    } else if (const ast::Call* call = std::get_if<ast::Call>(&expr.data)) {
        llvm::append_range(operands, call->arguments);
    }
    for (ExprId operand : operands)
        convertToRValue(operand);
}

llvm::Error Analyzer::checkRValue(ExprId root) {
    if (llvm::Error err = checkExpr(root))
        return err;
    convertToRValue(root);
    return llvm::Error::success();
}

llvm::Error Analyzer::checkExpr(ExprId root) {
    return ast::visitPostOrder(
        program, root, [&](ExprId id, const ast::Expr& expr) -> llvm::Error {
            llvm::Expected<ExprInfo> checked = infer(expr);
            if (!checked)
                return checked.takeError();
            result.expressions[id.idx] = *checked;
            convertOperands(expr);
            return llvm::Error::success();
        });
}

llvm::Expected<ExprInfo> Analyzer::infer(const ast::Expr& expr) const {
    const auto inferType = llvm::makeVisitor(
        [](const ast::Number&) { return ExprInfo{Int}; },
        [](const ast::Null&) { return ExprInfo{IntPtr}; },
        [&](const ast::Variable& var) {
            return lookupVariable(var.name);
        },
        [&](const ast::Call& call) {
            return checkCall(call);
        },
        [&](const ast::LValueToRValue& conversion) {
            return ExprInfo{info(conversion.operand).type};
        },
        [&](const ast::Unary& unary) {
            return checkUnary(unary);
        },
        [&](const ast::Binary& binary) {
            return checkBinary(binary, expr.span);
        });
    return std::visit<llvm::Expected<ExprInfo>>(inferType, expr.data);
}

llvm::Expected<ExprInfo> Analyzer::lookupVariable(const ast::Name& name) const {
    const auto entry = variables.find(name.spelling);
    if (entry != variables.end())
        return entry->second;
    if (functions.contains(name.spelling))
        return llvm::make_error<SemaError>(
            name.span,
            llvm::formatv("function '{0}' used as a variable", name.spelling));
    return llvm::make_error<SemaError>(
        name.span,
        llvm::formatv("undeclared variable '{0}'", name.spelling));
}

llvm::Expected<ExprInfo> Analyzer::checkCall(const ast::Call& call) const {
    const auto& [callee, location] = call.callee;
    if (variables.contains(callee))
        return llvm::make_error<SemaError>(
            location,
            llvm::formatv("variable '{0}' is not callable", callee));

    const auto entry = functions.find(callee);
    if (entry == functions.end())
        return llvm::make_error<SemaError>(
            location,
            llvm::formatv("undeclared function '{0}'", callee));

    const Signature& signature = entry->second;
    if (call.arguments.size() != signature.parameters.size())
        return llvm::make_error<SemaError>(
            location,
            llvm::formatv(
                "wrong number of arguments to '{0}': expected {1}, got {2}",
                callee, signature.parameters.size(), call.arguments.size()));

    for (const auto& [idx, arg] : llvm::enumerate(call.arguments)) {
        const Type expected = signature.parameters[idx];
        const Type actual = info(arg).type;
        if (actual != expected)
            return llvm::make_error<SemaError>(
                span(arg),
                llvm::formatv(
                    "argument {0} to '{1}' requires '{2}', got '{3}'",
                    idx + 1, callee, typeName(expected), typeName(actual)));
    }
    return ExprInfo{
        .type       = signature.result,
        .valueKind  = ValueKind::RValue,
        .binding    = signature.binding};
}

llvm::Expected<ExprInfo> Analyzer::checkUnary(const ast::Unary& unary) const {
    using enum ast::UnaryOperator;
    const ExprInfo& operand = info(unary.operand);
    switch (unary.op) {
    case AddressOf:
        if (operand.valueKind != ValueKind::LValue || operand.type != Int)
            return llvm::make_error<SemaError>(
                span(unary.operand),
                llvm::formatv(
                    "'{0}' requires an assignable 'int'", spelling(unary.op)));
        return ExprInfo{IntPtr};
    case Dereference:
        if (operand.type != IntPtr)
            return llvm::make_error<SemaError>(
                span(unary.operand),
                llvm::formatv(
                    "'{0}' requires 'int*', got '{1}'",
                    spelling(unary.op), typeName(operand.type)));
        return ExprInfo{
            .type      = Int,
            .valueKind = ValueKind::LValue};
    case Negate:
    case Positive:
        if (operand.type != Int)
            return llvm::make_error<SemaError>(
                span(unary.operand),
                llvm::formatv(
                    "unary '{0}' requires 'int', got '{1}'",
                    spelling(unary.op), typeName(operand.type)));
        return ExprInfo{Int};
    }
    llvm_unreachable("unknown unary operator");
}

llvm::Expected<ExprInfo> Analyzer::checkBinary(
        const ast::Binary& binary, SourceSpan location) const {
    using enum ast::BinaryOperator;
    struct Rule {
        ast::BinaryOperator op;
        Type lhs;
        Type rhs;
        Type result;
    };
    static constexpr Rule rules[] = {
        {Add,       Int,    Int,    Int},
        {Add,       IntPtr, Int,    IntPtr},
        {Add,       Int,    IntPtr, IntPtr},
        {Subtract,  Int,    Int,    Int},
        {Subtract,  IntPtr, Int,    IntPtr},
        {Subtract,  IntPtr, IntPtr, Int},
        {Multiply,  Int,    Int,    Int},
        {Divide,    Int,    Int,    Int},
        {Remainder, Int,    Int,    Int},
    };

    const Type lhs = info(binary.lhs).type;
    const Type rhs = info(binary.rhs).type;
    for (const Rule& rule : rules) {
        if (rule.op == binary.op && rule.lhs == lhs && rule.rhs == rhs)
            return ExprInfo{rule.result};
    }
    return llvm::make_error<SemaError>(
        location,
        llvm::formatv(
            "invalid operands to '{0}': '{1}' and '{2}'",
            spelling(binary.op), typeName(lhs), typeName(rhs)));
}

} // namespace

llvm::Expected<Analysis> analyze(ast::Program& program) {
    return Analyzer(program).run();
}

} // namespace cflat::sema
