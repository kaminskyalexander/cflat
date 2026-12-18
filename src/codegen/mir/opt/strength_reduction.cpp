#include "strength_reduction.h"

#include "constant.h"

#include <llvm/ADT/STLExtras.h>
#include <llvm/CodeGen/MachineInstrBuilder.h>
#include <llvm/CodeGen/MachineRegisterInfo.h>

#include <bit>
#include <cstdint>
#include <optional>

namespace cflat::codegen::mir {

namespace {

void replaceWithRegister(llvm::MachineInstr& instr, llvm::Register input) {
    llvm::MachineRegisterInfo& registers = instr.getMF()->getRegInfo();
    const llvm::Register result = instr.getOperand(0).getReg();
    instr.eraseFromParent();
    registers.replaceRegWith(result, input);
}

} // namespace

bool StrengthReduction::reduce(llvm::MachineInstr& instr) const {
    const unsigned int op = instr.getOpcode();
    if (op != x86.ADD32rr.getOpcode()
            && op != x86.SUB32rr.getOpcode()
            && op != x86.IMUL32rr.getOpcode())
        return false;

    for (unsigned int idx : {1, 2}) {
        const std::optional<std::int32_t> imm =
            constant(x86, instr.getOperand(idx));
        if (!imm)
            continue;

        if (op == x86.IMUL32rr.getOpcode())
            return reduceMultiply(instr, idx, *imm);

        if (reduceAdditionSubtraction(instr, idx, *imm))
            return true;
    }
    return false;
}

bool StrengthReduction::reduceAdditionSubtraction(
        llvm::MachineInstr& instr,
        unsigned int idx,
        std::int32_t imm) const {
    // Eliminate x + 0, 0 + x and x - 0, but preserve 0 - x.
    if (imm != 0 || (idx == 1 && instr.getOpcode() == x86.SUB32rr.getOpcode()))
        return false;

    replaceWithRegister(instr, instr.getOperand(3 - idx).getReg());
    return true;
}

bool StrengthReduction::reduceMultiply(
        llvm::MachineInstr& instr,
        unsigned int idx,
        std::int32_t factor) const {
    if (factor == 0) {
        // Replace multiplication by zero with zero (x * 0 -> 0).
        replaceWithRegister(instr, instr.getOperand(idx).getReg());
        return true;
    }

    const llvm::Register input = instr.getOperand(3 - idx).getReg();
    if (factor == 1) {
        // Reuse the input (x * 1 -> x).
        replaceWithRegister(instr, input);
        return true;
    }

    const unsigned int scale = static_cast<unsigned int>(factor);
    if (factor < 0 || !std::has_single_bit(scale))
        return false;

    // Replace multiplication with a left shift (x * 8 -> x << 3).
    const llvm::Register result = instr.getOperand(0).getReg();
    llvm::BuildMI(*instr.getParent(), instr, {}, x86.SHL32ri, result)
        .addReg(input).addImm(std::countr_zero(scale));
    instr.eraseFromParent();
    return true;
}

llvm::PreservedAnalyses StrengthReduction::run(
        llvm::MachineFunction& function,
        llvm::MachineFunctionAnalysisManager&) {
    bool changed = false;
    for (llvm::MachineBasicBlock& block : function) {
        for (llvm::MachineInstr& instr : llvm::make_early_inc_range(block))
            changed |= reduce(instr);
    }
    return changed ? llvm::PreservedAnalyses::none()
                   : llvm::PreservedAnalyses::all();
}

} // namespace cflat::codegen::mir
