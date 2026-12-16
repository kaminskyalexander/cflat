#pragma once

#include <llvm/CodeGen/MachinePassManager.h>

namespace cflat::codegen::mir {

struct X86;

/// Replace constant conditional branches with unconditional jumps.
class BranchFolding
    : public llvm::OptionalPassInfoMixin<BranchFolding> {
public:
    explicit BranchFolding(const X86& x86) : x86(x86) {}

    llvm::PreservedAnalyses run(
        llvm::MachineFunction& function,
        llvm::MachineFunctionAnalysisManager&);

private:
    bool foldBranch(llvm::MachineBasicBlock& block) const;

    const X86& x86;
};

} // namespace cflat::codegen::mir
