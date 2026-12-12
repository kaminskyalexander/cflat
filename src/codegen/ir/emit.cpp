#include "emit.h"

#include <llvm/ADT/ArrayRef.h>
#include <llvm/ADT/STLExtras.h>
#include <llvm/ADT/SmallVector.h>
#include <llvm/IR/Argument.h>
#include <llvm/IR/BasicBlock.h>
#include <llvm/IR/Constants.h>
#include <llvm/IR/Function.h>
#include <llvm/IR/IRBuilder.h>
#include <llvm/IR/Instructions.h>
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

llvm::Type* toLLVMType(ast::Type type, llvm::LLVMContext& context) {
    switch (type) {
    case ast::Type::Int:    return llvm::Type::getInt32Ty(context);
    case ast::Type::IntPtr: return llvm::PointerType::getUnqual(context);
    case ast::Type::Void:   return llvm::Type::getVoidTy(context);
    }
    llvm_unreachable("unknown AST type");
}

class ModuleEmitter {
public:
    ModuleEmitter(
            const ast::Program& program,
            const sema::Analysis& analysis,
            llvm::Module& module)
      : program(program),
        analysis(analysis),
        module(module) {}

    llvm::Error emitFunctions();

private:
    void declareFunctions();

    const ast::Program& program;
    const sema::Analysis& analysis;
    llvm::Module& module;
    std::vector<llvm::Function*> functions;
};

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
            llvm::ArrayRef<llvm::Function*> functions,
            llvm::MutableArrayRef<llvm::Value*> values,
            llvm::Function& function)
      : program(program),
        analysis(analysis),
        functions(functions),
        values(values),
        function(function),
        builder(function.getContext()) {}

    llvm::Error emitBody(const ast::Function& definition);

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
    llvm::Value* emitBinary(const ast::Binary& binary);
    llvm::Expected<llvm::Value*> emitCall(
        ast::ExprId id, const ast::Call& call);
    llvm::Error emitStore(llvm::Value* address, ast::ExprId source);
    llvm::Expected<llvm::AllocaInst*> variableAddress(ast::ExprId id) const;

    const ast::Program& program;
    const sema::Analysis& analysis;
    llvm::ArrayRef<llvm::Function*> functions;
    llvm::MutableArrayRef<llvm::Value*> values;
    llvm::Function& function;
    llvm::IRBuilder<llvm::NoFolder> builder;
    std::vector<llvm::AllocaInst*> parameters;
    std::vector<llvm::AllocaInst*> locals;
};

llvm::Expected<llvm::AllocaInst*>
FunctionEmitter::variableAddress(ast::ExprId id) const {
    const sema::Binding& binding = analysis.expressions[id.idx].binding;
    if (const sema::ParameterId* param =
            std::get_if<sema::ParameterId>(&binding))
        return parameters[param->idx];
    if (const sema::LocalId* local = std::get_if<sema::LocalId>(&binding))
        return locals[local->idx];
    return llvm::createStringError(
        "internal compiler error: missing variable binding");
}

llvm::Expected<llvm::Value*> FunctionEmitter::emitCall(
        ast::ExprId id, const ast::Call& call) {
    const sema::Binding& binding = analysis.expressions[id.idx].binding;
    const sema::FunctionId* callee = std::get_if<sema::FunctionId>(&binding);
    if (!callee)
        return llvm::createStringError(
            "LLVM IR emission does not yet support builtin '%s'",
            call.callee.spelling.c_str());

    llvm::SmallVector<llvm::Value*, 4> arguments;
    for (ast::ExprId arg : call.arguments)
        arguments.push_back(values[arg.idx]);
    return builder.CreateCall(functions[callee->idx], arguments);
}

llvm::Expected<llvm::Value*> FunctionEmitter::emitExprNode(
        ast::ExprId id, const ast::Expr& expr) {
    if (const ast::Number* number = std::get_if<ast::Number>(&expr.data))
        return builder.getInt32(number->value);

    if (std::holds_alternative<ast::Null>(expr.data))
        return llvm::ConstantPointerNull::get(builder.getPtrTy());

    if (std::holds_alternative<ast::Variable>(expr.data))
        return variableAddress(id);

    if (const auto* read = std::get_if<ast::LValueToRValue>(&expr.data)) {
        llvm::Type* type = toLLVMType(
            analysis.expressions[id.idx].type, builder.getContext());
        return builder.CreateLoad(type, values[read->operand.idx]);
    }

    if (const ast::Call* call = std::get_if<ast::Call>(&expr.data))
        return emitCall(id, *call);

    if (const ast::Unary* unary = std::get_if<ast::Unary>(&expr.data)) {
        llvm::Value* operand = values[unary->operand.idx];
        using enum ast::UnaryOperator;
        switch (unary->op) {
        case AddressOf:
        case Dereference:
        case Positive:
            return operand;
        case Negate:
            return builder.CreateNSWNeg(operand);
        }
    }

    if (const ast::Binary* binary = std::get_if<ast::Binary>(&expr.data))
        return emitBinary(*binary);

    llvm_unreachable("unknown expression kind");
}

llvm::Value* FunctionEmitter::emitBinary(const ast::Binary& binary) {
    using enum ast::BinaryOperator;
    llvm::Value* lhs = values[binary.lhs.idx];
    llvm::Value* rhs = values[binary.rhs.idx];
    const bool isLhsPtr =
        analysis.expressions[binary.lhs.idx].type == ast::Type::IntPtr;
    const bool isRhsPtr =
        analysis.expressions[binary.rhs.idx].type == ast::Type::IntPtr;

    // Pointer difference:
    if (isLhsPtr && isRhsPtr) {
        llvm::Value* distance =
            builder.CreatePtrDiff(builder.getInt32Ty(), lhs, rhs);
        return builder.CreateSExtOrTrunc(distance, builder.getInt32Ty());
    }

    // Pointer offset:
    if (isLhsPtr || isRhsPtr) {
        llvm::Value* base = isLhsPtr ? lhs : rhs;
        llvm::Value* offset = isLhsPtr ? rhs : lhs;

        // Convert to the target's pointer index type before negating.
        llvm::Type* indexType = builder.getIndexTy(function.getDataLayout(), 0);
        offset = builder.CreateSExtOrTrunc(offset, indexType);
        if (binary.op == Subtract)
            offset = builder.CreateNeg(offset);
        return builder.CreateInBoundsGEP(builder.getInt32Ty(), base, offset);
    }

    // Integer arithmetic:
    // Signed overflow is undefined in C Flat, hence no signed wrap (NSW).
    switch (binary.op) {
    case Add:       return builder.CreateNSWAdd(lhs, rhs);
    case Subtract:  return builder.CreateNSWSub(lhs, rhs);
    case Multiply:  return builder.CreateNSWMul(lhs, rhs);
    case Divide:    return builder.CreateSDiv(lhs, rhs);
    case Remainder: return builder.CreateSRem(lhs, rhs);
    }
    llvm_unreachable("unknown binary operator");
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
    llvm::Expected<llvm::Value*> lhs = emitExpr(condition.lhs);
    if (!lhs)
        return lhs.takeError();
    llvm::Expected<llvm::Value*> rhs = emitExpr(condition.rhs);
    if (!rhs)
        return rhs.takeError();

    llvm::CmpInst::Predicate predicate = toICmpPredicate(condition.op);
    if (analysis.expressions[condition.lhs.idx].type == ast::Type::IntPtr)
        predicate = llvm::ICmpInst::getUnsignedPredicate(predicate);
    return builder.CreateICmp(predicate, *lhs, *rhs);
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
    llvm::BasicBlock* insertBefore = builder.GetInsertBlock()->getNextNode();
    llvm::BasicBlock* thenBlock = llvm::BasicBlock::Create(
        context, "if.then", &function, insertBefore);
    llvm::BasicBlock* elseBlock = nullptr;
    if (stmt.elseBody)
        elseBlock = llvm::BasicBlock::Create(
            context, "if.else", &function, insertBefore);
    llvm::BasicBlock* merge = llvm::BasicBlock::Create(
        context, "if.end", &function, insertBefore);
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
    llvm::BasicBlock* insertBefore = builder.GetInsertBlock()->getNextNode();
    llvm::BasicBlock* header = llvm::BasicBlock::Create(
        context, "while.cond", &function, insertBefore);
    llvm::BasicBlock* body = llvm::BasicBlock::Create(
        context, "while.body", &function, insertBefore);
    llvm::BasicBlock* exit = llvm::BasicBlock::Create(
        context, "while.end", &function, insertBefore);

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

        if (const ast::WhileStmt* loop = std::get_if<ast::WhileStmt>(&stmt.data))
            return emitWhile(*loop, block, pending);

        if (const ast::ExprStmt* expr =
                std::get_if<ast::ExprStmt>(&stmt.data)) {
            llvm::Expected<llvm::Value*> value = emitExpr(expr->expression);
            if (!value)
                return value.takeError();
            continue;
        }

        if (const ast::Assignment* assignment =
                std::get_if<ast::Assignment>(&stmt.data)) {
            llvm::Expected<llvm::Value*> address =
                emitExpr(assignment->target);
            if (!address)
                return address.takeError();
            if (llvm::Error err = emitStore(*address, assignment->value))
                return err;
            continue;
        }

        llvm_unreachable("unknown statement kind");
    }

    if (block.successor)
        builder.CreateBr(block.successor);
    return llvm::Error::success();
}

llvm::Error FunctionEmitter::emitBody(const ast::Function& definition) {
    builder.SetInsertPoint(llvm::BasicBlock::Create(
        function.getContext(), "entry", &function));

    // Parameters are assignable, so give each incoming value its own slot.
    parameters.reserve(function.arg_size());
    for (llvm::Argument& arg : function.args())
        parameters.push_back(builder.CreateAlloca(
            arg.getType(), nullptr, arg.getName() + ".addr"));

    locals.reserve(definition.declarations.size());
    for (const ast::Decl& decl : definition.declarations) {
        llvm::Type* type = toLLVMType(decl.type, builder.getContext());
        locals.push_back(
            builder.CreateAlloca(type, nullptr, decl.name.spelling));
    }

    for (llvm::Argument& arg : function.args())
        builder.CreateStore(&arg, parameters[arg.getArgNo()]);

    for (const auto& [idx, decl] : llvm::enumerate(definition.declarations)) {
        if (llvm::Error err = emitStore(locals[idx], decl.initializer))
            return err;
    }

    BlockStack pending{PendingBlock{
        .entry = builder.GetInsertBlock(),
        .statements = definition.body,
        // No successor needed because we emit the
        // return after the top-level AST block.
        .successor = nullptr}};
    while (!pending.empty()) {
        if (llvm::Error err = emitBlock(pending.pop_back_val(), pending))
            return err;
    }

    llvm::Expected<llvm::Value*> result = emitExpr(definition.returnExpr);
    if (!result)
        return result.takeError();
    builder.CreateRet(*result);
    return llvm::Error::success();
}

void ModuleEmitter::declareFunctions() {
    llvm::Type* intType = llvm::Type::getInt32Ty(module.getContext());
    functions.reserve(program.functions.size());
    for (const auto& [idx, definition] : llvm::enumerate(program.functions)) {
        llvm::SmallVector<llvm::Type*, 4> types;
        for (const ast::Parameter& param : definition.parameters)
            types.push_back(toLLVMType(param.type, module.getContext()));

        llvm::FunctionType* signature = llvm::FunctionType::get(
            intType, types, /*isVarArg=*/false);
        const auto linkage = (idx == analysis.entry.idx)
            ? llvm::Function::ExternalLinkage
            : llvm::Function::InternalLinkage;
        llvm::Function* function = llvm::Function::Create(
            signature, linkage, definition.name.spelling, module);
        for (llvm::Argument& arg : function->args())
            arg.setName(definition.parameters[arg.getArgNo()].name.spelling);
        functions.push_back(function);
    }
}

llvm::Error ModuleEmitter::emitFunctions() {
    declareFunctions();

    std::vector<llvm::Value*> values(program.expressions.size());
    for (const auto& [idx, definition] : llvm::enumerate(program.functions)) {
        FunctionEmitter emitter(
            program, analysis, functions, values, *functions[idx]);
        if (llvm::Error err = emitter.emitBody(definition))
            return err;
    }
    return llvm::Error::success();
}

} // namespace

llvm::Error emit(
        const ast::Program& program,
        const sema::Analysis& analysis,
        llvm::raw_ostream& out) {
    llvm::LLVMContext context;
    llvm::Module module("cflat", context);
    ModuleEmitter emitter(program, analysis, module);
    if (llvm::Error err = emitter.emitFunctions())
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
