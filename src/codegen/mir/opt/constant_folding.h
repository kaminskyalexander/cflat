#pragma once

#include <llvm/CodeGen/MachinePassManager.h>

namespace cflat::codegen::mir {

struct X86;

/// Evaluate integer arithmetic with constant operands.
class ConstantFolding
    : public llvm::OptionalPassInfoMixin<ConstantFolding> {
public:
    explicit ConstantFolding(const X86& x86) : x86(x86) {}

    llvm::PreservedAnalyses run(
        llvm::MachineFunction& function,
        llvm::MachineFunctionAnalysisManager&);

private:
    bool fold(llvm::MachineInstr& instr) const;
    bool foldDivision(llvm::MachineInstr& result) const;

    const X86& x86;
};

} // namespace cflat::codegen::mir
