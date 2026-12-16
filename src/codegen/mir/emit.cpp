#include "emit.h"
#include "optimize.h"
#include "sysv.h"
#include "x86.h"

#include "ast/ast.h"
#include "codegen/functions.h"
#include "sema/sema.h"

#include <llvm/ADT/ArrayRef.h>
#include <llvm/ADT/STLExtras.h>
#include <llvm/ADT/SmallVector.h>
#include <llvm/CodeGen/MIRPrinter.h>
#include <llvm/CodeGen/MachineFrameInfo.h>
#include <llvm/CodeGen/MachineFunction.h>
#include <llvm/CodeGen/MachineInstrBuilder.h>
#include <llvm/CodeGen/MachineModuleInfo.h>
#include <llvm/CodeGen/MachineRegisterInfo.h>
#include <llvm/CodeGen/TargetSubtargetInfo.h>
#include <llvm/IR/BasicBlock.h>
#include <llvm/IR/Function.h>
#include <llvm/IR/Instructions.h>
#include <llvm/IR/LLVMContext.h>
#include <llvm/IR/Module.h>
#include <llvm/MC/TargetRegistry.h>
#include <llvm/Support/TargetSelect.h>
#include <llvm/Target/TargetMachine.h>
#include <llvm/TargetParser/Triple.h>

#include <cstddef>
#include <cstdint>
#include <iterator>
#include <memory>
#include <string>
#include <vector>

namespace cflat::codegen::mir {
namespace {

llvm::Expected<std::unique_ptr<llvm::TargetMachine>> createX86Target() {
    LLVMInitializeX86TargetInfo();
    LLVMInitializeX86Target();
    LLVMInitializeX86TargetMC();

    const llvm::Triple triple("x86_64-unknown-linux-gnu");
    std::string diagnostic;
    const llvm::Target* target =
        llvm::TargetRegistry::lookupTarget(triple, diagnostic);
    if (!target)
        return llvm::createStringError("%s", diagnostic.c_str());

    std::unique_ptr<llvm::TargetMachine> machine(target->createTargetMachine(
        triple, "generic", "", llvm::TargetOptions{}, llvm::Reloc::PIC_));
    if (!machine)
        return llvm::createStringError("cannot create x86-64 target machine");
    return machine;
}

ConditionCode conditionCode(ast::Comparison op, bool ptr) {
    using enum ast::Comparison;
    switch (op) {
    case Equal:         return Zero;
    case NotEqual:      return Nonzero;
    case Less:          return ptr ? Below       : SignedLess;
    case LessEqual:     return ptr ? BelowEqual  : SignedLessEqual;
    case Greater:       return ptr ? Above       : SignedGreater;
    case GreaterEqual:  return ptr ? AboveEqual  : SignedGreaterEqual;
    }
    llvm_unreachable("unknown comparison");
}

/// Append the four remaining operands for an X86 base plus displacement.
/// @pre The caller has already added the base register or frame index.
void completeAddress(
        llvm::MachineInstrBuilder instruction, std::int64_t displacement = 0) {
    instruction
        .addImm(1)  // Scale by 1
        .addReg(0)  // No index register
        .addImm(displacement)
        .addReg(0); // No segment override
}

class FunctionEmitter {
public:
    FunctionEmitter(
            const ast::Program& program,
            const sema::Analysis& analysis,
            llvm::ArrayRef<llvm::Function*> functions,
            llvm::MutableArrayRef<llvm::Register> values,
            const X86& x86,
            llvm::MachineFunction& function)
      : program(program),
        analysis(analysis),
        functions(functions),
        values(values),
        x86(x86),
        function(function),
        block(&function.front()) {}

    llvm::Error emitBody(const ast::Function& definition);

private:
    llvm::MachineInstrBuilder emit(const llvm::MCInstrDesc& instruction);
    llvm::Register temporary(const llvm::TargetRegisterClass* regClass);

    ast::Type type(ast::ExprId id) const {
        return analysis.expressions[id.idx].type;
    }

    void emitParameters(const ast::Parameters& params);
    llvm::Register emitCall(const ast::Call& call, llvm::Function& callee);
    llvm::Register frameAddress(int frame);
    llvm::Register createSlot(ast::Type type);
    llvm::Register load(ast::Type type, llvm::Register address);
    void store(
        ast::Type type,
        llvm::Register address,
        llvm::Register value,
        std::int64_t displacement = 0);
    llvm::MachineBasicBlock* insertAfter(llvm::MachineBasicBlock* previous);
    void jump(llvm::MachineBasicBlock* destination);
    llvm::Error branch(
        const ast::Condition& condition,
        llvm::MachineBasicBlock* onTrue,
        llvm::MachineBasicBlock* onFalse);

    struct PendingBlock {
        llvm::MachineBasicBlock* entry;
        llvm::ArrayRef<ast::StmtId> statements;
        llvm::MachineBasicBlock* successor;
    };
    using BlockStack = llvm::SmallVector<PendingBlock, 8>;

    llvm::Error emitBlock(const ast::Block& body);
    llvm::Error emitPendingBlock(BlockStack& pending);
    llvm::Error emitIf(const ast::IfStmt& stmt, BlockStack& pending);
    llvm::Error emitWhile(const ast::WhileStmt& stmt, BlockStack& pending);
    llvm::Error emitStatement(const ast::Stmt& stmt);
    llvm::Expected<llvm::Register> emitExpr(ast::ExprId root);
    llvm::Expected<llvm::Register> emitNode(
        ast::ExprId id, const ast::Expr& expr);
    llvm::Register emitPtrArithmetic(const ast::Binary& binary);
    llvm::Register emitArithmetic(const ast::Binary& binary);

    const ast::Program& program;
    const sema::Analysis& analysis;

    /// FunctionId -> LLVM function declaration.
    llvm::ArrayRef<llvm::Function*> functions;

    /// ExprId -> virtual register holding an rvalue or an lvalue's address.
    llvm::MutableArrayRef<llvm::Register> values;

    const X86& x86;
    llvm::MachineFunction& function;

    /// emit() appends instructions to this block. Switching blocks changes
    /// where all subsequent helpers emit instructions.
    llvm::MachineBasicBlock* block;

    /// ParameterId -> virtual register holding the parameter's stack address.
    std::vector<llvm::Register> parameters;

    /// LocalId -> virtual register holding the local's stack address.
    std::vector<llvm::Register> locals;
};

llvm::MachineInstrBuilder FunctionEmitter::emit(
        const llvm::MCInstrDesc& instruction) {
    return llvm::BuildMI(block, {}, instruction);
}

llvm::Register FunctionEmitter::temporary(
        const llvm::TargetRegisterClass* regClass) {
    return function.getRegInfo().createVirtualRegister(regClass);
}

llvm::Register FunctionEmitter::createSlot(ast::Type type) {
    const unsigned int size = (type == ast::Type::IntPtr) ? 8 : 4;
    const int frame = function.getFrameInfo().CreateStackObject(
        size, llvm::Align(size), /*isSpillSlot=*/false);
    return frameAddress(frame);
}

llvm::Register FunctionEmitter::frameAddress(int frame) {
    llvm::Register address = temporary(x86.GR64);
    completeAddress(emit(x86.LEA64r).addDef(address).addFrameIndex(frame));
    return address;
}

llvm::Register FunctionEmitter::load(ast::Type type, llvm::Register address) {
    const bool ptr = type == ast::Type::IntPtr;
    llvm::Register value = temporary(ptr ? x86.GR64 : x86.GR32);
    llvm::MachineInstrBuilder move = emit(ptr ? x86.MOV64rm : x86.MOV32rm);
    completeAddress(move.addDef(value).addReg(address));
    return value;
}

void FunctionEmitter::store(
        ast::Type type,
        llvm::Register address,
        llvm::Register value,
        std::int64_t displacement) {
    llvm::MachineInstrBuilder move =
        emit(type == ast::Type::IntPtr ? x86.MOV64mr : x86.MOV32mr);
    completeAddress(move.addReg(address), displacement);
    move.addReg(value);
}

llvm::Register FunctionEmitter::emitPtrArithmetic(const ast::Binary& binary) {
    const bool lhsPtr = type(binary.lhs) == ast::Type::IntPtr;
    const bool rhsPtr = type(binary.rhs) == ast::Type::IntPtr;
    const llvm::Register lhs = values[binary.lhs.idx];
    const llvm::Register rhs = values[binary.rhs.idx];

    if (lhsPtr && rhsPtr) {
        // Divide the byte difference by sizeof(int).
        llvm::Register bytes = temporary(x86.GR64);
        llvm::Register count = temporary(x86.GR64);
        emit(x86.SUB64rr).addDef(bytes).addReg(lhs).addReg(rhs);
        emit(x86.SAR64ri).addDef(count).addReg(bytes).addImm(2);

        // Truncate the pointer difference to a 32-bit int.
        const llvm::TargetRegisterInfo& registers =
            *function.getSubtarget().getRegisterInfo();
        const unsigned int low32 = registers.getSubRegIndex(
            x86.RAX.asMCReg(), x86.EAX.asMCReg());
        llvm::Register result = temporary(x86.GR32);
        emit(x86.COPY).addDef(result).addReg(count, {}, low32);
        return result;
    }

    // LLVM already reserves RSP, but the verifier still requires
    // GR64_NOSP for LEA's index operand.
    const llvm::Register base = lhsPtr ? lhs : rhs;
    llvm::Register offset = temporary(x86.GR64_NOSP);
    emit(x86.MOVSX64rr32).addDef(offset).addReg(lhsPtr ? rhs : lhs);
    if (binary.op == ast::BinaryOperator::Subtract) {
        llvm::Register negative = temporary(x86.GR64_NOSP);
        emit(x86.NEG64r).addDef(negative).addReg(offset);
        offset = negative;
    }
    llvm::Register result = temporary(x86.GR64);
    emit(x86.LEA64r).addDef(result)
        .addReg(base)
        .addImm(4)
        .addReg(offset)
        .addImm(0)
        .addReg(0);
    return result;
}

void FunctionEmitter::emitParameters(const ast::Parameters& params) {
    // Copy incoming arguments from physical registers into
    // virtual registers so LLVM can manage their lifetimes.
    llvm::SmallVector<llvm::Register, sysv::registerCount> incoming;
    for (const auto& [param, location] :
            llvm::zip(params, sysv::argumentRegisters(x86))) {
        const ast::Type type = param.type;
        llvm::Register reg = location.forType(type);
        llvm::Register value =
            temporary((type == ast::Type::IntPtr) ? x86.GR64 : x86.GR32);
        function.getRegInfo().addLiveIn(reg.asMCReg(), value);
        block->addLiveIn(reg.asMCReg());
        emit(x86.COPY).addDef(value).addReg(reg);
        incoming.push_back(value);
    }

    for (const auto& [param, value] : llvm::zip(params, incoming)) {
        llvm::Register address = createSlot(param.type);
        store(param.type, address, value);
        parameters.push_back(address);
    }

    const llvm::ArrayRef<ast::Parameter> stack =
        sysv::stackArguments(llvm::ArrayRef(params));
    for (const auto& [idx, param] : llvm::enumerate(stack)) {
        // A stack argument already has its own writable copy.
        const int frame = function.getFrameInfo().CreateFixedObject(
            (param.type == ast::Type::IntPtr) ? 8 : 4,
            idx * sysv::slotSize,
            /*IsImmutable=*/false,
            /*isAliased=*/true);
        parameters.push_back(frameAddress(frame));
    }
}

llvm::Register FunctionEmitter::emitCall(
        const ast::Call& call, llvm::Function& callee) {
    const ast::Arguments& args = call.arguments;
    const llvm::ArrayRef<ast::ExprId> stack =
        sysv::stackArguments(llvm::ArrayRef(args));
    const std::size_t bytes = stack.size() * sysv::slotSize;
    function.getFrameInfo().setHasCalls(true);
    function.getFrameInfo().setAdjustsStack(true);
    emit(x86.ADJCALLSTACKDOWN64).addImm(bytes).addImm(0).addImm(0);

    // Stack arguments.
    for (const auto& [idx, arg] : llvm::enumerate(stack)) {
        store(type(arg), x86.RSP, values[arg.idx], idx * sysv::slotSize);
    }

    // Register arguments.
    llvm::SmallVector<llvm::Register, sysv::registerCount> inputs;
    for (const auto& [arg, location] :
            llvm::zip(args, sysv::argumentRegisters(x86))) {
        llvm::Register reg = location.forType(type(arg));
        emit(x86.COPY).addDef(reg).addReg(values[arg.idx]);
        inputs.push_back(reg);
    }

    // The register mask tells the allocator which values survive the call.
    const llvm::TargetRegisterInfo& tri =
        *function.getSubtarget().getRegisterInfo();
    llvm::MachineInstrBuilder invoke = emit(x86.CALL64pcrel32);
    const unsigned int flags = callee.isDeclaration() ? x86.PLT : 0;
    invoke.addGlobalAddress(&callee, 0, flags);
    invoke.addRegMask(
        tri.getCallPreservedMask(function, callee.getCallingConv()));
    // The call implicitly uses and defines these registers.
    for (llvm::Register reg : inputs)
        invoke.addUse(reg, llvm::RegState::Implicit);
    invoke.addDef(x86.RSP, llvm::RegState::Implicit);
    invoke.addDef(x86.SSP, llvm::RegState::Implicit);

    const llvm::Type* returnType = callee.getReturnType();
    const bool ptr = returnType->isPointerTy();
    const llvm::Register output = ptr ? x86.RAX : x86.EAX;
    if (!returnType->isVoidTy())
        invoke.addDef(output, llvm::RegState::Implicit);
    emit(x86.ADJCALLSTACKUP64).addImm(bytes).addImm(0);

    if (returnType->isVoidTy())
        return llvm::Register();
    llvm::Register result = temporary(ptr ? x86.GR64 : x86.GR32);
    emit(x86.COPY).addDef(result).addReg(output);
    return result;
}

llvm::Register FunctionEmitter::emitArithmetic(const ast::Binary& binary) {
    using enum ast::BinaryOperator;
    const llvm::Register lhs = values[binary.lhs.idx];
    const llvm::Register rhs = values[binary.rhs.idx];
    const llvm::Register result = temporary(x86.GR32);

    switch (binary.op) {
    case Add:
        emit(x86.ADD32rr).addDef(result).addReg(lhs).addReg(rhs);
        break;
    case Subtract:
        emit(x86.SUB32rr).addDef(result).addReg(lhs).addReg(rhs);
        break;
    case Multiply:
        emit(x86.IMUL32rr).addDef(result).addReg(lhs).addReg(rhs);
        break;
    case Divide:
    case Remainder:
        // CDQ sign-extends EAX into EDX:EAX.
        // IDIV leaves the quotient in EAX and the remainder in EDX.
        emit(x86.COPY).addDef(x86.EAX).addReg(lhs);
        emit(x86.CDQ);
        emit(x86.IDIV32r).addReg(rhs);
        emit(x86.COPY).addDef(result).addReg(
            binary.op == Divide ? x86.EAX : x86.EDX);
        break;
    }
    return result;
}

llvm::Expected<llvm::Register> FunctionEmitter::emitNode(
        ast::ExprId id, const ast::Expr& expr) {
    if (std::holds_alternative<ast::Variable>(expr.data)) {
        const sema::Binding& binding = analysis.expressions[id.idx].binding;
        if (const sema::ParameterId* param =
                std::get_if<sema::ParameterId>(&binding))
            return parameters[param->idx];
        if (const sema::LocalId* local = std::get_if<sema::LocalId>(&binding))
            return locals[local->idx];
        return llvm::createStringError(
            "internal compiler error: missing variable binding");
    }
    if (const ast::LValueToRValue* read =
            std::get_if<ast::LValueToRValue>(&expr.data))
        return load(type(id), values[read->operand.idx]);

    if (std::holds_alternative<ast::Null>(expr.data)) {
        llvm::Register value = temporary(x86.GR64);
        emit(x86.MOV64ri).addDef(value).addImm(0);
        return value;
    }

    if (const ast::Number* number = std::get_if<ast::Number>(&expr.data)) {
        llvm::Register value = temporary(x86.GR32);
        emit(x86.MOV32ri).addDef(value).addImm(number->value);
        return value;
    }
    if (const ast::Unary* unary = std::get_if<ast::Unary>(&expr.data)) {
        llvm::Register operand = values[unary->operand.idx];
        using enum ast::UnaryOperator;
        switch (unary->op) {
        // Address-of and dereference forward the address.
        // The LValueToRValue node inserted by sema triggers the load.
        case AddressOf:
        case Dereference:
        case Positive:
            return operand;
        case Negate:
            llvm::Register value = temporary(x86.GR32);
            emit(x86.NEG32r).addDef(value).addReg(operand);
            return value;
        }
        llvm_unreachable("unknown unary operator");
    }
    if (const ast::Binary* binary = std::get_if<ast::Binary>(&expr.data)) {
        if (type(binary->lhs) == ast::Type::IntPtr
                || type(binary->rhs) == ast::Type::IntPtr)
            return emitPtrArithmetic(*binary);
        return emitArithmetic(*binary);
    }

    if (const ast::Call* call = std::get_if<ast::Call>(&expr.data)) {
        const sema::Binding& binding = analysis.expressions[id.idx].binding;
        if (const sema::FunctionId* callee =
                std::get_if<sema::FunctionId>(&binding))
            return emitCall(*call, *functions[callee->idx]);
        if (const sema::Builtin* builtin =
                std::get_if<sema::Builtin>(&binding)) {
            llvm::FunctionCallee callee = declareBuiltin(
                *function.getFunction().getParent(), *builtin);
            return emitCall(
                *call, *llvm::cast<llvm::Function>(callee.getCallee()));
        }
        return llvm::createStringError(
            "internal compiler error: missing call binding");
    }
    llvm_unreachable("unknown expression");
}

llvm::Expected<llvm::Register> FunctionEmitter::emitExpr(ast::ExprId root) {
    llvm::Error err = ast::visitPostOrder(
        program, root,
        [&](ast::ExprId id, const ast::Expr& expr) -> llvm::Error {
            llvm::Expected<llvm::Register> value = emitNode(id, expr);
            if (!value)
                return value.takeError();
            values[id.idx] = *value;
            return llvm::Error::success();
        });
    if (err)
        return err;
    return values[root.idx];
}

llvm::MachineBasicBlock* FunctionEmitter::insertAfter(
        llvm::MachineBasicBlock* previous) {
    llvm::MachineBasicBlock* next = function.CreateMachineBasicBlock();
    function.insert(std::next(previous->getIterator()), next);
    return next;
}

void FunctionEmitter::jump(llvm::MachineBasicBlock* destination) {
    block->addSuccessor(destination);
    emit(x86.JMP_1).addMBB(destination);
}

llvm::Error FunctionEmitter::branch(
        const ast::Condition& condition,
        llvm::MachineBasicBlock* onTrue,
        llvm::MachineBasicBlock* onFalse) {
    llvm::Expected<llvm::Register> lhs = emitExpr(condition.lhs);
    if (!lhs)
        return lhs.takeError();
    llvm::Expected<llvm::Register> rhs = emitExpr(condition.rhs);
    if (!rhs)
        return rhs.takeError();

    const bool ptr = type(condition.lhs) == ast::Type::IntPtr;
    emit(ptr ? x86.CMP64rr : x86.CMP32rr).addReg(*lhs).addReg(*rhs);
    block->addSuccessor(onTrue);
    emit(x86.JCC_1).addMBB(onTrue).addImm(conditionCode(condition.op, ptr));
    jump(onFalse);
    return llvm::Error::success();
}

llvm::Error FunctionEmitter::emitBlock(const ast::Block& body) {
    BlockStack pending{{block, body, nullptr}};
    while (!pending.empty()) {
        if (llvm::Error err = emitPendingBlock(pending))
            return err;
    }
    return llvm::Error::success();
}

llvm::Error FunctionEmitter::emitPendingBlock(BlockStack& pending) {
    PendingBlock& current = pending.back();
    block = current.entry;
    while (!current.statements.empty()) {
        const ast::StmtId id = current.statements.front();
        current.statements = current.statements.drop_front();
        const ast::Stmt& stmt = program.statements[id.idx];

        if (const ast::IfStmt* branch = std::get_if<ast::IfStmt>(&stmt.data))
            return emitIf(*branch, pending);
        if (const ast::WhileStmt* loop = std::get_if<ast::WhileStmt>(&stmt.data))
            return emitWhile(*loop, pending);
        if (llvm::Error err = emitStatement(stmt))
            return err;
    }

    if (current.successor)
        jump(current.successor);
    pending.pop_back();
    return llvm::Error::success();
}

llvm::Error FunctionEmitter::emitIf(
        const ast::IfStmt& stmt, BlockStack& pending) {
    llvm::MachineBasicBlock* thenBlock = insertAfter(block);
    llvm::MachineBasicBlock* merge = insertAfter(thenBlock);
    llvm::MachineBasicBlock* elseBlock = merge;
    // Resume the remaining statements at the merge after both arms.
    pending.back().entry = merge;
    if (stmt.elseBody) {
        elseBlock = insertAfter(thenBlock);
        pending.push_back(PendingBlock{
            .entry      = elseBlock,
            .statements = *stmt.elseBody,
            .successor  = merge});
    }
    pending.push_back(PendingBlock{
        .entry      = thenBlock,
        .statements = stmt.thenBody,
        .successor  = merge});
    return branch(stmt.condition, thenBlock, elseBlock);
}

llvm::Error FunctionEmitter::emitWhile(
        const ast::WhileStmt& stmt, BlockStack& pending) {
    llvm::MachineBasicBlock* header = insertAfter(block);
    llvm::MachineBasicBlock* body = insertAfter(header);
    llvm::MachineBasicBlock* exit = insertAfter(body);
    jump(header);
    block = header;
    pending.back().entry = exit;
    pending.push_back(PendingBlock{
        .entry      = body,
        .statements = stmt.body,
        .successor  = header});
    return branch(stmt.condition, body, exit);
}

llvm::Error FunctionEmitter::emitStatement(const ast::Stmt& stmt) {
    if (const ast::Assignment* assignment =
            std::get_if<ast::Assignment>(&stmt.data)) {
        llvm::Expected<llvm::Register> address = emitExpr(assignment->target);
        if (!address)
            return address.takeError();
        llvm::Expected<llvm::Register> value = emitExpr(assignment->value);
        if (!value)
            return value.takeError();
        store(type(assignment->target), *address, *value);
        return llvm::Error::success();
    }
    if (const ast::ExprStmt* expr = std::get_if<ast::ExprStmt>(&stmt.data))
        return emitExpr(expr->expression).takeError();
    llvm_unreachable("unexpected statement in straight-line code");
}

llvm::Error FunctionEmitter::emitBody(const ast::Function& definition) {
    emitParameters(definition.parameters);

    for (const ast::Decl& decl : definition.declarations) {
        llvm::Register address = createSlot(decl.type);
        llvm::Expected<llvm::Register> value = emitExpr(decl.initializer);
        if (!value)
            return value.takeError();
        store(decl.type, address, *value);
        locals.push_back(address);
    }
    if (llvm::Error err = emitBlock(definition.body))
        return err;

    llvm::Expected<llvm::Register> value = emitExpr(definition.returnExpr);
    if (!value)
        return value.takeError();

    // Linux on x86-64 uses the System V AMD64 ABI, which returns int in EAX.
    emit(x86.COPY).addDef(x86.EAX).addReg(*value);
    emit(x86.RET).addImm(0).addReg(x86.EAX);
    return llvm::Error::success();
}

} // namespace

llvm::Error emit(
        const ast::Program& program,
        const sema::Analysis& analysis,
        bool optimizeMIR,
        llvm::raw_ostream& out) {
    llvm::Expected<std::unique_ptr<llvm::TargetMachine>> target =
        createX86Target();
    if (!target)
        return target.takeError();

    llvm::TargetMachine& machine = **target;
    llvm::LLVMContext context;
    llvm::Module module("cflat", context);
    module.setTargetTriple(machine.getTargetTriple());
    module.setDataLayout(machine.createDataLayout());

    // MachineFunction requires an IR Function.
    // Its body is unused because we perform instruction selection
    // directly from the AST.
    const std::vector<llvm::Function*> functions =
        declareFunctions(program, analysis.entry, module);
    for (llvm::Function* function : functions) {
        llvm::BasicBlock* entry =
            llvm::BasicBlock::Create(context, "entry", function);
        new llvm::UnreachableInst(context, entry);
    }

    llvm::Expected<X86> x86 = X86::create(
        *machine.getSubtargetImpl(*functions.front()));
    if (!x86)
        return x86.takeError();

    std::vector<llvm::Register> values(program.expressions.size());
    llvm::MachineModuleInfo machines(&machine);
    for (const auto& [idx, function] : llvm::enumerate(functions)) {
        llvm::MachineFunction& body =
            machines.getOrCreateMachineFunction(*function);
        llvm::BasicBlock& entry = function->getEntryBlock();
        body.push_back(body.CreateMachineBasicBlock(&entry));

        FunctionEmitter emitter(
            program, analysis, functions, values, *x86, body);
        if (llvm::Error err = emitter.emitBody(program.functions[idx]))
            return err;

        if (!body.verify(nullptr, "cflat MIR", &llvm::errs(),
                         /*AbortOnError=*/false)) {
            return llvm::createStringError(
                "internal compiler error: invalid MIR for '%s'",
                program.functions[idx].name.spelling.c_str());
        }
    }

    if (optimizeMIR) {
        if (llvm::Error err = optimize(machines, functions, *x86))
            return err;
    }

    llvm::printMIR(out, module);
    for (llvm::Function* function : functions)
        llvm::printMIR(out, machines, *machines.getMachineFunction(*function));
    return llvm::Error::success();
}

} // namespace cflat::codegen::mir
