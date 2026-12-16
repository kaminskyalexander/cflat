#include "constant_folding.h"
#include "constant.h"

#include <llvm/ADT/STLExtras.h>
#include <llvm/CodeGen/MachineInstrBuilder.h>
#include <llvm/Support/ErrorHandling.h>

#include <cstdint>
#include <limits>
#include <optional>
#include <utility>

namespace cflat::codegen::mir {
namespace {

void replaceWithConstant(
        const X86& x86, llvm::MachineInstr& instr, std::int32_t value) {
    llvm::BuildMI(
        *instr.getParent(), instr, {}, x86.MOV32ri,
        instr.getOperand(0).getReg()).addImm(value);
    instr.eraseFromParent();
}

} // namespace

bool ConstantFolding::foldDivision(llvm::MachineInstr& result) const {
    // Match these four instructions backwards from the final COPY:
    //  COPY        Load the dividend into EAX.
    //  CDQ         Sign-extend EAX into EDX:EAX.
    //  IDIV32r     Divide EDX:EAX by the divisor.
    //  COPY        Read the quotient from EAX or the remainder from EDX.
    llvm::MachineInstr* divide = result.getPrevNode();
    if (!divide || divide->getOpcode() != x86.IDIV32r.getOpcode())
        return false;
    llvm::MachineInstr* extend = divide->getPrevNode();
    if (!extend || extend->getOpcode() != x86.CDQ.getOpcode())
        return false;
    llvm::MachineInstr* dividend = extend->getPrevNode();
    if (!dividend || !dividend->isCopy()
            || dividend->getOperand(0).getReg() != x86.EAX)
        return false;
    const llvm::Register output = result.getOperand(1).getReg();
    if (output != x86.EAX && output != x86.EDX)
        return false;

    // Both operands must be known and the divisor cannot be zero.
    const std::optional<std::int32_t> lhs =
        constant(x86, dividend->getOperand(1));
    const std::optional<std::int32_t> rhs =
        constant(x86, divide->getOperand(0));
    if (!lhs || !rhs || *rhs == 0)
        return false;

    // min() / -1 overflows.
    if (*lhs == std::numeric_limits<std::int32_t>::min() && *rhs == -1)
        return false;

    const std::int32_t value = (output == x86.EAX) ? *lhs / *rhs : *lhs % *rhs;
    replaceWithConstant(x86, result, value);
    divide->eraseFromParent();
    extend->eraseFromParent();
    dividend->eraseFromParent();
    return true;
}

bool ConstantFolding::fold(llvm::MachineInstr& instr) const {
    if (instr.isCopy())
        return foldDivision(instr);

    const unsigned int op = instr.getOpcode();
    if (op != x86.NEG32r.getOpcode()
            && op != x86.ADD32rr.getOpcode()
            && op != x86.SUB32rr.getOpcode()
            && op != x86.IMUL32rr.getOpcode())
        return false; // Not an instruction we support folding.

    // Every input must be constant
    const std::optional<std::int32_t> lhs32 =
        constant(x86, instr.getOperand(1));
    if (!lhs32)
        return false;

    // Evaluate in 64 bit.
    const std::int64_t lhs64 = *lhs32;
    std::int64_t result;
    if (op == x86.NEG32r.getOpcode()) {
        result = -lhs64;
    } else {
        const std::optional<std::int32_t> rhs32 =
            constant(x86, instr.getOperand(2));
        if (!rhs32)
            return false;
        const std::int64_t rhs64 = *rhs32;
        if      (op == x86.ADD32rr.getOpcode())     result = lhs64 + rhs64;
        else if (op == x86.SUB32rr.getOpcode())     result = lhs64 - rhs64;
        else if (op == x86.IMUL32rr.getOpcode())    result = lhs64 * rhs64;
        else llvm_unreachable("unexpected opcode");
    }

    if (!std::in_range<std::int32_t>(result))
        return false; // result overflowed!

    replaceWithConstant(x86, instr, result);
    return true;
}

llvm::PreservedAnalyses ConstantFolding::run(
        llvm::MachineFunction& function,
        llvm::MachineFunctionAnalysisManager&) {
    bool changed = false;
    for (llvm::MachineBasicBlock& block : function) {
        for (llvm::MachineInstr& instr : llvm::make_early_inc_range(block))
            changed |= fold(instr);
    }
    return changed ? llvm::PreservedAnalyses::none()
                   : llvm::PreservedAnalyses::all();
}

} // namespace cflat::codegen::mir
