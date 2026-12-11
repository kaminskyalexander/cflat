#include "emit.h"

#include <llvm/ADT/STLExtras.h>
#include <llvm/IR/BasicBlock.h>
#include <llvm/IR/Function.h>
#include <llvm/IR/IRBuilder.h>
#include <llvm/IR/LLVMContext.h>
#include <llvm/IR/Module.h>
#include <llvm/IR/NoFolder.h>
#include <llvm/IR/Verifier.h>
#include <llvm/Support/raw_ostream.h>

#include <string>
#include <variant>
#include <vector>

namespace cflat::codegen::ir {
namespace {

class FunctionEmitter {
public:
    FunctionEmitter(
            const ast::Program& program,
            const sema::Analysis& analysis,
            llvm::IRBuilderBase& builder)
      : program(program),
        analysis(analysis),
        builder(builder),
        values(program.expressions.size()) {}

    llvm::Error emitBody(const ast::Function& function);

private:
    llvm::Expected<llvm::Value*> emitExpr(ast::ExprId root);
    llvm::Expected<llvm::Value*> emitExprNode(
        ast::ExprId id, const ast::Expr& expr);
    llvm::Error emitStore(llvm::Value* address, ast::ExprId source);
    llvm::Expected<llvm::AllocaInst*> localAddress(ast::ExprId id) const;

    const ast::Program& program;
    const sema::Analysis& analysis;
    llvm::IRBuilderBase& builder;
    std::vector<llvm::Value*> values;
    std::vector<llvm::AllocaInst*> locals;
};

llvm::Expected<llvm::AllocaInst*>
FunctionEmitter::localAddress(ast::ExprId id) const {
    const sema::Binding& binding = analysis.expressions[id.idx].binding;
    if (const sema::LocalId* local = std::get_if<sema::LocalId>(&binding))
        return locals[local->idx];
    return llvm::createStringError(
        "LLVM IR emission currently supports only local variable addresses");
}

llvm::Expected<llvm::Value*> FunctionEmitter::emitExprNode(
        ast::ExprId id, const ast::Expr& expr) {
    if (const ast::Number* number = std::get_if<ast::Number>(&expr.data))
        return builder.getInt32(number->value);

    if (std::holds_alternative<ast::Variable>(expr.data)) {
        llvm::Expected<llvm::AllocaInst*> address = localAddress(id);
        if (!address)
            return address.takeError();
        return builder.CreateLoad(builder.getInt32Ty(), *address);
    }

    if (const ast::Unary* unary = std::get_if<ast::Unary>(&expr.data)) {
        llvm::Value* operand = values[unary->operand.idx];
        if (unary->op == ast::UnaryOperator::Positive)
            return operand;
        if (unary->op == ast::UnaryOperator::Negate)
            return builder.CreateNSWNeg(operand);
    }

    if (const ast::Binary* binary = std::get_if<ast::Binary>(&expr.data)) {
        using enum ast::BinaryOperator;
        llvm::Value* lhs = values[binary->lhs.idx];
        llvm::Value* rhs = values[binary->rhs.idx];

        // Signed overflow is undefined in C Flat, hence no signed wrap (NSW).
        switch (binary->op) {
        case Add:       return builder.CreateNSWAdd(lhs, rhs);
        case Subtract:  return builder.CreateNSWSub(lhs, rhs);
        case Multiply:  return builder.CreateNSWMul(lhs, rhs);
        case Divide:    return builder.CreateSDiv(lhs, rhs);
        case Remainder: return builder.CreateSRem(lhs, rhs);
        }
    }

    return llvm::createStringError(
        "LLVM IR emission currently supports only integer arithmetic");
}

llvm::Expected<llvm::Value*> FunctionEmitter::emitExpr(ast::ExprId root) {
    llvm::Error err = ast::visitPostOrder(
        program, root,
        [&](ast::ExprId id, const ast::Expr& expr) -> llvm::Error {
            llvm::Expected<llvm::Value*> value = emitExprNode(id, expr);
            if (!value)
                return value.takeError();
            values[id.idx] = *value;
            return llvm::Error::success();
        });
    if (err)
        return err;

    return values[root.idx];
}

llvm::Error FunctionEmitter::emitStore(
        llvm::Value* address, ast::ExprId source) {
    llvm::Expected<llvm::Value*> value = emitExpr(source);
    if (!value)
        return value.takeError();
    builder.CreateStore(*value, address);
    return llvm::Error::success();
}

llvm::Error FunctionEmitter::emitBody(const ast::Function& function) {
    // Keep all stack slots at the start of the entry block in LocalId order.
    locals.reserve(function.declarations.size());
    for (const ast::Decl& decl : function.declarations) {
        if (decl.type != ast::Type::Int)
            return llvm::createStringError(
                "LLVM IR emission currently supports only int locals");
        locals.push_back(builder.CreateAlloca(
            builder.getInt32Ty(), nullptr, decl.name.spelling));
    }

    for (const auto& [idx, decl] : llvm::enumerate(function.declarations)) {
        if (llvm::Error err = emitStore(locals[idx], decl.initializer))
            return err;
    }

    for (ast::StmtId id : function.body) {
        const ast::Stmt& stmt = program.statements[id.idx];
        const ast::Assignment* assignment =
            std::get_if<ast::Assignment>(&stmt.data);
        if (!assignment)
            return llvm::createStringError(
                "LLVM IR emission currently supports only assignment "
                "statements before return");

        llvm::Expected<llvm::AllocaInst*> address =
            localAddress(assignment->target);
        if (!address)
            return address.takeError();
        if (llvm::Error err = emitStore(*address, assignment->value))
            return err;
    }

    llvm::Expected<llvm::Value*> result = emitExpr(function.returnExpr);
    if (!result)
        return result.takeError();
    builder.CreateRet(*result);
    return llvm::Error::success();
}

} // namespace

llvm::Error emit(
        const ast::Program& program,
        const sema::Analysis& analysis,
        llvm::raw_ostream& out) {
    const ast::Function& entry = program.functions[analysis.entry.idx];
    if (program.functions.size() != 1)
        return llvm::createStringError(
            "LLVM IR emission currently supports only a single main");

    llvm::LLVMContext context;
    llvm::Module module("cflat", context);
    llvm::IRBuilder<llvm::NoFolder> builder(context);

    // Semantic analysis guarantees that main takes no arguments.
    llvm::FunctionType* signature = llvm::FunctionType::get(
        builder.getInt32Ty(), /*isVarArg=*/false);
    llvm::Function* function = llvm::Function::Create(
        signature, llvm::Function::ExternalLinkage,
        entry.name.spelling, module);

    llvm::BasicBlock* block =
        llvm::BasicBlock::Create(context, "entry", function);
    builder.SetInsertPoint(block);

    FunctionEmitter emitter(program, analysis, builder);
    if (llvm::Error err = emitter.emitBody(entry))
        return err;

    std::string diagnostic;
    llvm::raw_string_ostream errors(diagnostic);
    if (llvm::verifyModule(module, &errors))
        return llvm::createStringError(
            "internal compiler error: invalid LLVM IR\n%s", diagnostic.c_str());

    module.print(out, nullptr);
    return llvm::Error::success();
}

} // namespace cflat::codegen::ir
