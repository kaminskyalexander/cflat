#pragma once

#include <llvm/CodeGen/MachinePassManager.h>

namespace cflat::codegen::mir {

struct X86;

/// Replace expensive operations with cheaper equivalent instructions.
class StrengthReduction
    : public llvm::OptionalPassInfoMixin<StrengthReduction> {
public:
    explicit StrengthReduction(const X86& x86) : x86(x86) {}

    llvm::PreservedAnalyses run(
        llvm::MachineFunction& function,
        llvm::MachineFunctionAnalysisManager&);

private:
    bool reduceMultiply(llvm::MachineInstr& instr) const;

    const X86& x86;
};

} // namespace cflat::codegen::mir
