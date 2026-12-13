#pragma once

#include <llvm/CodeGen/TargetRegisterInfo.h>
#include <llvm/Support/Error.h>

namespace llvm {
class MCInstrDesc;
class TargetSubtargetInfo;
} // namespace llvm

namespace cflat::codegen::mir {

// The low four bits of the Jcc opcode select the condition (JL: 0x7C -> 0xC).
// https://intel.github.io/SDM/instruction/Jcc.html
enum ConditionCode {
    Below               = 0x2,
    AboveEqual          = 0x3,
    Zero                = 0x4,
    Nonzero             = 0x5,
    BelowEqual          = 0x6,
    Above               = 0x7,
    SignedLess          = 0xC,
    SignedGreaterEqual  = 0xD,
    SignedLessEqual     = 0xE,
    SignedGreater       = 0xF,
};

/// X86 instructions and registers used by the selector.
/// LLVM owns the underlying instruction descriptors and register classes.
struct X86 {
    static llvm::Expected<X86> create(const llvm::TargetSubtargetInfo& target);

#define GET_X86_MEMBERS
#include "x86.generated.inc"
};

} // namespace cflat::codegen::mir
