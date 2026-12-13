#include "x86.h"

#include <llvm/ADT/StringRef.h>
#include <llvm/CodeGen/TargetInstrInfo.h>
#include <llvm/CodeGen/TargetOpcodes.h>
#include <llvm/CodeGen/TargetSubtargetInfo.h>

namespace cflat::codegen::mir {
namespace {

// LLVM's installed headers omit the generated x86 enums.
// Resolve only the names we need.

llvm::Expected<const llvm::MCInstrDesc&> instruction(
        const llvm::TargetInstrInfo& info, llvm::StringRef name) {
    for (unsigned int idx = 0; idx < info.getNumOpcodes(); ++idx) {
        if (info.getName(idx) == name)
            return info.get(idx);
    }
    return llvm::createStringError("unknown x86 instruction: " + name);
}

llvm::Expected<llvm::Register> reg(
        const llvm::TargetRegisterInfo& info, llvm::StringRef name) {
    for (unsigned int idx = 1; idx < info.getNumRegs(); ++idx) {
        if (info.getName(idx) == name)
            return llvm::Register(idx);
    }
    return llvm::createStringError("unknown x86 register: " + name);
}

llvm::Expected<const llvm::TargetRegisterClass*> regClass(
        const llvm::TargetRegisterInfo& info, llvm::StringRef name) {
    for (unsigned int idx = 0; idx < info.getNumRegClasses(); ++idx) {
        const llvm::TargetRegisterClass* rc = info.getRegClass(idx);
        if (info.getRegClassName(rc) == name)
            return rc;
    }
    return llvm::createStringError("unknown x86 register class: " + name);
}

llvm::Expected<unsigned int> operandFlag(
        const llvm::TargetInstrInfo& info, llvm::StringRef name) {
    for (const auto& [flag, spelling] :
            info.getSerializableDirectMachineOperandTargetFlags()) {
        if (name == spelling)
            return flag;
    }
    return llvm::createStringError("unknown x86 operand flag: " + name);
}

} // namespace

llvm::Expected<X86> X86::create(const llvm::TargetSubtargetInfo& target) {
    const llvm::TargetInstrInfo& instructions = *target.getInstrInfo();
    const llvm::TargetRegisterInfo& registers = *target.getRegisterInfo();

#define GET_X86_INIT
#include "x86.generated.inc"
}

} // namespace cflat::codegen::mir
