#pragma once

#include "ast/ast.h"
#include "x86.h"

#include <llvm/ADT/ArrayRef.h>

#include <algorithm>
#include <array>
#include <cstddef>

namespace cflat::codegen::mir::sysv {

// Linux x86-64 uses the System V AMD64 ABI.
// The first six integer or pointer arguments go in registers.
// Each remaining argument occupies an eight-byte stack slot.
inline constexpr std::size_t registerCount = 6;
inline constexpr std::size_t slotSize = 8;

struct ArgumentRegister {
    llvm::Register intReg;
    llvm::Register ptrReg;

    llvm::Register forType(ast::Type type) const {
        return (type == ast::Type::IntPtr) ? ptrReg : intReg;
    }
};

inline std::array<ArgumentRegister, registerCount> argumentRegisters(
        const X86& x86) {
    return {{
        {x86.EDI, x86.RDI},
        {x86.ESI, x86.RSI},
        {x86.EDX, x86.RDX},
        {x86.ECX, x86.RCX},
        {x86.R8D, x86.R8},
        {x86.R9D, x86.R9},
    }};
}

template <typename T>
llvm::ArrayRef<T> stackArguments(llvm::ArrayRef<T> args) {
    return args.drop_front(std::min(args.size(), registerCount));
}

} // namespace cflat::codegen::mir::sysv
