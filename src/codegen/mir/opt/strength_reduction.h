#pragma once

#include <llvm/CodeGen/MachinePassManager.h>

#include <cstdint>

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
    bool reduce(llvm::MachineInstr& instr) const;
    bool reduceAdditionSubtraction(
        llvm::MachineInstr& instr,
        unsigned int idx,
        std::int32_t imm) const;
    bool reduceMultiply(
        llvm::MachineInstr& instr,
        unsigned int idx,
        std::int32_t factor) const;

    const X86& x86;
};

} // namespace cflat::codegen::mir
