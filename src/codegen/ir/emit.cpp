#include "emit.h"

#include <llvm/ADT/ArrayRef.h>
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

llvm::Expected<llvm::Value*> emitExpr(
        llvm::IRBuilderBase& builder,
        const ast::Expr& expr,
        llvm::ArrayRef<llvm::Value*> values) {
    if (const ast::Number* number = std::get_if<ast::Number>(&expr.data))
        return builder.getInt32(number->value);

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

} // namespace

llvm::Error emit(
        const ast::Program& program,
        const sema::Analysis& analysis,
        llvm::raw_ostream& out) {
    const ast::Function& entry = program.functions[analysis.entry.idx];
    if (program.functions.size() != 1 || !entry.declarations.empty() ||
        !entry.body.empty())
        return llvm::createStringError(
            "LLVM IR emission currently supports only a single main "
            "whose only statement is a return");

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

    std::vector<llvm::Value*> values(program.expressions.size());
    llvm::Error err = ast::visitPostOrder(
        program, entry.returnExpr,
        [&](ast::ExprId id, const ast::Expr& expr) -> llvm::Error {
            llvm::Expected<llvm::Value*> value =
                emitExpr(builder, expr, values);
            if (!value)
                return value.takeError();
            values[id.idx] = *value;
            return llvm::Error::success();
        });
    if (err)
        return err;

    builder.CreateRet(values[entry.returnExpr.idx]);

    std::string diagnostic;
    llvm::raw_string_ostream errors(diagnostic);
    if (llvm::verifyModule(module, &errors))
        return llvm::createStringError(
            "internal compiler error: invalid LLVM IR\n%s", diagnostic.c_str());

    module.print(out, nullptr);
    return llvm::Error::success();
}

} // namespace cflat::codegen::ir
