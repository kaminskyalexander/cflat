#include "optimize.h"
#include "opt/branch_folding.h"
#include "opt/constant_folding.h"
#include "opt/promote_stack_slots.h"
#include "opt/strength_reduction.h"

#include <llvm/CodeGen/DeadMachineInstructionElim.h>
#include <llvm/CodeGen/MachineModuleInfo.h>
#include <llvm/CodeGen/MachinePassManager.h>
#include <llvm/CodeGen/MachineRegisterInfo.h>
#include <llvm/CodeGen/UnreachableBlockElim.h>
#include <llvm/IR/PassInstrumentation.h>

namespace cflat::codegen::mir {

llvm::Error optimize(
        llvm::MachineModuleInfo& machines,
        llvm::ArrayRef<llvm::Function*> functions,
        const X86& x86) {
    llvm::MachineFunctionAnalysisManager analyses;
    analyses.registerPass([] { return llvm::PassInstrumentationAnalysis(); });
    llvm::MachineFunctionPassManager passes;
    passes.addPass(PromoteStackSlots(x86));
    passes.addPass(ConstantFolding(x86));
    passes.addPass(StrengthReduction(x86));
    passes.addPass(BranchFolding(x86));
    passes.addPass(llvm::UnreachableMachineBlockElimPass());
    passes.addPass(llvm::DeadMachineInstructionElimPass());

    for (llvm::Function* function : functions) {
        llvm::MachineFunction& body = *machines.getMachineFunction(*function);
        // Preserve writes to reserved registers during dead code elimination.
        body.getRegInfo().freezeReservedRegs();
        passes.run(body, analyses);
        if (!body.verify(
                nullptr, "optimized MIR", &llvm::errs(),
                /*AbortOnError=*/false)) {
            return llvm::createStringError(
                "internal compiler error: invalid optimized MIR for '%s'",
                function->getName().str().c_str());
        }
    }
    return llvm::Error::success();
}

} // namespace cflat::codegen::mir
