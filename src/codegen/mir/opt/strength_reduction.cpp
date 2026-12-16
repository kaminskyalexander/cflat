#include "strength_reduction.h"

#include "constant.h"

#include <llvm/ADT/STLExtras.h>
#include <llvm/CodeGen/MachineInstrBuilder.h>

#include <bit>
#include <cstdint>
#include <optional>

namespace cflat::codegen::mir {

bool StrengthReduction::reduceMultiply(llvm::MachineInstr& instr) const {
    for (unsigned int idx : {1, 2}) {
        const std::optional<std::int32_t> factor =
            constant(x86, instr.getOperand(idx));
        if (!factor || *factor <= 0)
            continue;
        const unsigned int scale = *factor;
        if (!std::has_single_bit(scale))
            continue;

        llvm::Register result = instr.getOperand(0).getReg();
        llvm::Register input = instr.getOperand(3 - idx).getReg();
        llvm::MachineBasicBlock& block = *instr.getParent();
        if (scale == 1) {
            // Copy the input (x * 1 -> x)
            llvm::BuildMI(block, instr, {}, x86.COPY, result).addReg(input);
        } else {
            // Replace multiplication with a left shift (x * 8 -> x << 3)
            llvm::BuildMI(block, instr, {}, x86.SHL32ri, result)
                .addReg(input).addImm(std::countr_zero(scale));
        }
        instr.eraseFromParent();
        return true;
    }
    return false;
}

llvm::PreservedAnalyses StrengthReduction::run(
        llvm::MachineFunction& function,
        llvm::MachineFunctionAnalysisManager&) {
    bool changed = false;
    for (llvm::MachineBasicBlock& block : function) {
        for (llvm::MachineInstr& instr : llvm::make_early_inc_range(block)) {
            if (instr.getOpcode() == x86.IMUL32rr.getOpcode())
                changed |= reduceMultiply(instr);
        }
    }
    return changed ? llvm::PreservedAnalyses::none()
                   : llvm::PreservedAnalyses::all();
}

} // namespace cflat::codegen::mir
