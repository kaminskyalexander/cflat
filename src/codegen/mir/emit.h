#pragma once

#include "ast/ast.h"
#include "sema/sema.h"

#include <llvm/Support/Error.h>

namespace cflat::codegen::mir {

/// Print verified x86-64 Machine IR for a checked program.
llvm::Error emit(
    const ast::Program& program,
    const sema::Analysis& analysis,
    bool optimizeMIR,
    llvm::raw_ostream& out);

} // namespace cflat::codegen::mir
