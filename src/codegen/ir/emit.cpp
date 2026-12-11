#include "emit.h"

#include <llvm/ADT/ArrayRef.h>
#include <llvm/ADT/STLExtras.h>
#include <llvm/ADT/SmallVector.h>
#include <llvm/IR/BasicBlock.h>
#include <llvm/IR/Function.h>
#include <llvm/IR/IRBuilder.h>
#include <llvm/IR/LLVMContext.h>
#include <llvm/IR/Module.h>
#include <llvm/IR/NoFolder.h>
#include <llvm/IR/Verifier.h>
#include <llvm/Support/ErrorHandling.h>
#include <llvm/Support/raw_ostream.h>

#include <string>
#include <variant>
#include <vector>

namespace cflat::codegen::ir {
namespace {

struct PendingBlock {
    llvm::BasicBlock* entry;
    llvm::ArrayRef<ast::StmtId> statements;
    llvm::BasicBlock* successor;
};

using BlockStack = llvm::SmallVector<PendingBlock, 8>;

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
    llvm::Error emitBlock(PendingBlock block, BlockStack& pending);
    llvm::Error emitIf(
        const ast::IfStmt& stmt, PendingBlock remaining, BlockStack& pending);
    llvm::Error emitWhile(
        const ast::WhileStmt& stmt,
        PendingBlock remaining,
        BlockStack& pending);
    llvm::Expected<llvm::Value*> emitCondition(const ast::Condition& condition);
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

llvm::CmpInst::Predicate toICmpPredicate(ast::Comparison op) {
    using enum ast::Comparison;
    switch (op) {
    case Equal:        return llvm::CmpInst::ICMP_EQ;
    case NotEqual:     return llvm::CmpInst::ICMP_NE;
    case Less:         return llvm::CmpInst::ICMP_SLT;
    case LessEqual:    return llvm::CmpInst::ICMP_SLE;
    case Greater:      return llvm::CmpInst::ICMP_SGT;
    case GreaterEqual: return llvm::CmpInst::ICMP_SGE;
    }
    llvm_unreachable("unknown comparison operator");
}

llvm::Expected<llvm::Value*> FunctionEmitter::emitCondition(
        const ast::Condition& condition) {
    if (analysis.expressions[condition.lhs.idx].type != ast::Type::Int)
        return llvm::createStringError(
            "LLVM IR emission currently supports only integer comparisons");

    llvm::Expected<llvm::Value*> lhs = emitExpr(condition.lhs);
    if (!lhs)
        return lhs.takeError();
    llvm::Expected<llvm::Value*> rhs = emitExpr(condition.rhs);
    if (!rhs)
        return rhs.takeError();
    return builder.CreateICmp(toICmpPredicate(condition.op), *lhs, *rhs);
}

llvm::Error FunctionEmitter::emitIf(
        const ast::IfStmt& stmt, PendingBlock remaining, BlockStack& pending) {
    llvm::Expected<llvm::Value*> condition = emitCondition(stmt.condition);
    if (!condition)
        return condition.takeError();
    //
    //      With else:            Without else:
    //
    //       condition              condition
    //       /      \                /    \
    //    true      false        true     false
    //      |        |              |      |
    //  if.then    if.else      if.then    |
    //       \      /                \    /
    //        if.end                 if.end
    //
    llvm::LLVMContext& context = builder.getContext();
    llvm::Function* function = builder.GetInsertBlock()->getParent();
    llvm::BasicBlock* insertBefore = builder.GetInsertBlock()->getNextNode();
    llvm::BasicBlock* thenBlock = llvm::BasicBlock::Create(
        context, "if.then", function, insertBefore);
    llvm::BasicBlock* elseBlock = nullptr;
    if (stmt.elseBody)
        elseBlock = llvm::BasicBlock::Create(
            context, "if.else", function, insertBefore);
    llvm::BasicBlock* merge = llvm::BasicBlock::Create(
        context, "if.end", function, insertBefore);
    builder.CreateCondBr(*condition, thenBlock, elseBlock ? elseBlock : merge);

    remaining.entry = merge;
    pending.push_back(remaining);
    if (stmt.elseBody)
        pending.push_back({elseBlock, *stmt.elseBody, merge});
    pending.push_back({thenBlock, stmt.thenBody, merge});
    return llvm::Error::success();
}

llvm::Error FunctionEmitter::emitWhile(
        const ast::WhileStmt& stmt,
        PendingBlock remaining,
        BlockStack& pending) {
    //
    //  +------> while.cond
    //  |          /     \
    //  |       true     false
    //  |        /         \
    //  +--while.body     while.end
    //
    llvm::LLVMContext& context = builder.getContext();
    llvm::Function* function = builder.GetInsertBlock()->getParent();
    llvm::BasicBlock* insertBefore = builder.GetInsertBlock()->getNextNode();
    llvm::BasicBlock* header = llvm::BasicBlock::Create(
        context, "while.cond", function, insertBefore);
    llvm::BasicBlock* body = llvm::BasicBlock::Create(
        context, "while.body", function, insertBefore);
    llvm::BasicBlock* exit = llvm::BasicBlock::Create(
        context, "while.end", function, insertBefore);

    builder.CreateBr(header);
    builder.SetInsertPoint(header);
    llvm::Expected<llvm::Value*> condition = emitCondition(stmt.condition);
    if (!condition)
        return condition.takeError();
    builder.CreateCondBr(*condition, body, exit);

    remaining.entry = exit;
    pending.push_back(remaining);
    pending.push_back({body, stmt.body, header});
    return llvm::Error::success();
}

llvm::Error FunctionEmitter::emitBlock(
        PendingBlock block, BlockStack& pending) {
    builder.SetInsertPoint(block.entry);
    while (!block.statements.empty()) {
        const ast::StmtId id = block.statements.front();
        block.statements = block.statements.drop_front();
        const ast::Stmt& stmt = program.statements[id.idx];
        if (const ast::IfStmt* branch = std::get_if<ast::IfStmt>(&stmt.data))
            return emitIf(*branch, block, pending);
        if (const ast::WhileStmt* loop =
                std::get_if<ast::WhileStmt>(&stmt.data))
            return emitWhile(*loop, block, pending);

        const ast::Assignment* assignment =
            std::get_if<ast::Assignment>(&stmt.data);
        if (!assignment)
            return llvm::createStringError(
                "LLVM IR emission does not yet support expression statements");

        llvm::Expected<llvm::AllocaInst*> address =
            localAddress(assignment->target);
        if (!address)
            return address.takeError();
        if (llvm::Error err = emitStore(*address, assignment->value))
            return err;
    }

    if (block.successor)
        builder.CreateBr(block.successor);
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

    // The outermost block falls through to the return expression.
    BlockStack pending{{builder.GetInsertBlock(), function.body, nullptr}};
    while (!pending.empty()) {
        if (llvm::Error err = emitBlock(pending.pop_back_val(), pending))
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
