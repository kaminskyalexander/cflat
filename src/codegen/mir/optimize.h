#pragma once

#include <llvm/ADT/ArrayRef.h>
#include <llvm/Support/Error.h>

namespace llvm {
class Function;
class MachineModuleInfo;
} // namespace llvm

namespace cflat::codegen::mir {

struct X86;

/// Optimize selected machine functions before register allocation.
llvm::Error optimize(
    llvm::MachineModuleInfo& machines,
    llvm::ArrayRef<llvm::Function*> functions,
    const X86& x86);

} // namespace cflat::codegen::mir
