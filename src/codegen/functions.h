#pragma once

#include "ast/ast.h"
#include "sema/sema.h"

#include <vector>

namespace llvm {
class Function;
class FunctionCallee;
class LLVMContext;
class Module;
class Type;
} // namespace llvm

namespace cflat::codegen {

llvm::Type* toLLVMType(ast::Type type, llvm::LLVMContext& context);

llvm::FunctionCallee declareBuiltin(
    llvm::Module& module, sema::Builtin builtin);

/// Declare user functions in FunctionId order for either backend.
std::vector<llvm::Function*> declareFunctions(
    const ast::Program& program, sema::FunctionId entry, llvm::Module& module);

} // namespace cflat::codegen
