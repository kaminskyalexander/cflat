#include "branch_folding.h"
#include "constant.h"

#include <llvm/Support/ErrorHandling.h>

#include <cstdint>
#include <optional>
#include <utility>

namespace cflat::codegen::mir {
namespace {

bool compare(ConditionCode condition, std::int32_t lhs, std::int32_t rhs) {
    switch (condition) {
    case Zero:                  return lhs == rhs;
    case Nonzero:               return lhs != rhs;
    case SignedLess:            return lhs < rhs;
    case SignedGreaterEqual:    return lhs >= rhs;
    case SignedLessEqual:       return lhs <= rhs;
    case SignedGreater:         return lhs > rhs;
    default:
        llvm_unreachable("expected a signed integer comparison");
    }
}

} // namespace

bool BranchFolding::foldBranch(llvm::MachineBasicBlock& block) const {
    if (block.empty())
        return false;

    // Match the final comparison, conditional jump and fallback jump.
    llvm::MachineInstr& jump = block.back();
    if (jump.getOpcode() != x86.JMP_1.getOpcode())
        return false;
    llvm::MachineInstr* branch = jump.getPrevNode();
    if (!branch || branch->getOpcode() != x86.JCC_1.getOpcode())
        return false;
    llvm::MachineInstr* cmp = branch->getPrevNode();
    if (!cmp || cmp->getOpcode() != x86.CMP32rr.getOpcode())
        return false;

    const std::optional<std::int32_t> lhs = constant(x86, cmp->getOperand(0));
    const std::optional<std::int32_t> rhs = constant(x86, cmp->getOperand(1));
    if (!lhs || !rhs)
        return false;

    const ConditionCode condition = static_cast<ConditionCode>(
        branch->getOperand(1).getImm());
    llvm::MachineBasicBlock* taken = branch->getOperand(0).getMBB();
    llvm::MachineBasicBlock* skipped = jump.getOperand(0).getMBB();
    if (!compare(condition, *lhs, *rhs))
        std::swap(taken, skipped);

    jump.getOperand(0).setMBB(taken);
    branch->eraseFromParent();
    cmp->eraseFromParent();

    // Remove the untaken edge and its incoming values from any PHIs.
    skipped->removePHIsIncomingValuesForPredecessor(block);
    block.removeSuccessor(skipped, /*NormalizeSuccProbs=*/true);
    return true;
}

llvm::PreservedAnalyses BranchFolding::run(
        llvm::MachineFunction& function,
        llvm::MachineFunctionAnalysisManager&) {
    bool changed = false;
    for (llvm::MachineBasicBlock& block : function)
        changed |= foldBranch(block);
    return changed ? llvm::PreservedAnalyses::none()
                   : llvm::PreservedAnalyses::all();
}

} // namespace cflat::codegen::mir
