#pragma once

#include <llvm/CodeGen/MachinePassManager.h>

namespace cflat::codegen::mir {

struct X86;

/// Promote private parameter and local stack slots to virtual registers.
class PromoteStackSlots
    : public llvm::OptionalPassInfoMixin<PromoteStackSlots> {
public:
    explicit PromoteStackSlots(const X86& x86) : x86(x86) {}

    llvm::PreservedAnalyses run(
        llvm::MachineFunction& function,
        llvm::MachineFunctionAnalysisManager&);

private:
    const X86& x86;
};

} // namespace cflat::codegen::mir
