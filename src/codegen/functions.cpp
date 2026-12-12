#include "functions.h"

#include <llvm/ADT/STLExtras.h>
#include <llvm/ADT/SmallVector.h>
#include <llvm/IR/Function.h>
#include <llvm/IR/Module.h>
#include <llvm/Support/ErrorHandling.h>

#include <string>

namespace cflat::codegen {

llvm::Type* toLLVMType(ast::Type type, llvm::LLVMContext& context) {
    switch (type) {
    case ast::Type::Int:    return llvm::Type::getInt32Ty(context);
    case ast::Type::IntPtr: return llvm::PointerType::getUnqual(context);
    case ast::Type::Void:   return llvm::Type::getVoidTy(context);
    }
    llvm_unreachable("unknown AST type");
}

llvm::FunctionCallee declareBuiltin(
        llvm::Module& module,
        sema::Builtin builtin) {
    llvm::LLVMContext& context = module.getContext();
    llvm::Type* int32Ty = llvm::Type::getInt32Ty(context);
    llvm::Type* ptrTy = llvm::PointerType::getUnqual(context);
    llvm::Type* voidTy = llvm::Type::getVoidTy(context);

    using enum sema::Builtin;
    switch (builtin) {
    case Alloc:     return module.getOrInsertFunction("cflat_alloc", ptrTy, int32Ty);
    case Free:      return module.getOrInsertFunction("free", voidTy, ptrTy);
    case GetChar:   return module.getOrInsertFunction("getchar", int32Ty);
    case PutChar:   return module.getOrInsertFunction("putchar", int32Ty, int32Ty);
    case PrintLn:   return module.getOrInsertFunction("cflat_println", voidTy, int32Ty);
    }
    llvm_unreachable("unknown builtin");
}

std::vector<llvm::Function*> declareFunctions(
        const ast::Program& program,
        sema::FunctionId entry,
        llvm::Module& module) {
    std::vector<llvm::Function*> functions;
    llvm::Type* int32Ty = llvm::Type::getInt32Ty(module.getContext());
    functions.reserve(program.functions.size());
    for (const auto& [idx, definition] : llvm::enumerate(program.functions)) {
        llvm::SmallVector<llvm::Type*, 4> types;
        for (const ast::Parameter& param : definition.parameters)
            types.push_back(toLLVMType(param.type, module.getContext()));

        llvm::FunctionType* signature = llvm::FunctionType::get(
            int32Ty, types, /*isVarArg=*/false);
        const auto linkage = (idx == entry.idx)
            ? llvm::Function::ExternalLinkage
            : llvm::Function::InternalLinkage;
        // Keep user definitions distinct from the runtime's cflat_* symbols.
        std::string name = definition.name.spelling;
        if (name.starts_with("cflat_"))
            name.insert(0, ".");
        llvm::Function* function = llvm::Function::Create(
            signature, linkage, name, module);
        for (llvm::Argument& arg : function->args())
            arg.setName(definition.parameters[arg.getArgNo()].name.spelling);
        functions.push_back(function);
    }
    return functions;
}

} // namespace cflat::codegen
