#pragma once

#include "codegen/mir/x86.h"

#include <llvm/CodeGen/MachineFunction.h>
#include <llvm/CodeGen/MachineRegisterInfo.h>

#include <cstdint>
#include <optional>

namespace cflat::codegen::mir {

/// Read a 32-bit constant defined by MOV32ri.
inline std::optional<std::int32_t> constant(
        const X86& x86, const llvm::MachineOperand& operand) {
    llvm::Register reg = operand.getReg();

    // Physical registers can be redefined.
    // Subregisters select only part of the defining instruction's result.
    if (!reg.isVirtual() || operand.getSubReg())
        return std::nullopt;

    const llvm::MachineRegisterInfo& registers =
        operand.getParent()->getMF()->getRegInfo();
    const llvm::MachineInstr* def = registers.getVRegDef(reg);
    if (def && def->getOpcode() == x86.MOV32ri.getOpcode())
        return def->getOperand(1).getImm();

    // No constant found.
    return std::nullopt;
}

} // namespace cflat::codegen::mir
