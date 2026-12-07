#pragma once

#include "ast/ast.h"
#include "sema/sema.h"

#include <llvm/Support/Error.h>

namespace cflat::codegen::ir {

/// Emit verified LLVM IR for a semantically checked program.
llvm::Error emit(const ast::Program& program, const sema::Analysis& analysis,
                 llvm::raw_ostream& out);

} // namespace cflat::codegen::ir
