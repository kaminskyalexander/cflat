#include "promote_stack_slots.h"
#include "codegen/mir/x86.h"

#include <llvm/ADT/MapVector.h>
#include <llvm/ADT/SmallVector.h>
#include <llvm/CodeGen/MachineFrameInfo.h>
#include <llvm/CodeGen/MachineInstrBuilder.h>
#include <llvm/CodeGen/MachineRegisterInfo.h>
#include <llvm/CodeGen/MachineSSAUpdater.h>
#include <llvm/Support/ErrorHandling.h>

#include <cstdint>

namespace cflat::codegen::mir {
namespace {

struct Slot {
    llvm::MachineInstr* address;
    llvm::SmallVector<llvm::MachineInstr*, 4> accesses;
};

/// Check for a load or store of matching size at the stack slot's address,
/// with no offset.
bool isDirectAccess(
        const X86& x86,
        const llvm::MachineOperand& use,
        std::int64_t size) {
    const llvm::MachineInstr& instr = *use.getParent();
    const unsigned int op = instr.getOpcode();
    if (size == 4) {
        if (op != x86.MOV32rm.getOpcode() && op != x86.MOV32mr.getOpcode())
            return false;
    } else if (size == 8) {
        if (op != x86.MOV64rm.getOpcode() && op != x86.MOV64mr.getOpcode())
            return false;
    } else {
        llvm_unreachable("unsupported size");
    }

    const unsigned int base = instr.mayLoad() ? 1 : 0;
    return &use == &instr.getOperand(base)
        && !instr.getOperand(base + 2).getReg().isValid()
        && instr.getOperand(base + 3).getImm() == 0
        && !instr.getOperand(base + 4).getReg().isValid();
}

llvm::MapVector<llvm::Register, Slot> collectSlots(
        llvm::MachineFunction& function, const X86& x86) {
    llvm::MapVector<llvm::Register, Slot> slots;
    llvm::MachineFrameInfo& frame = function.getFrameInfo();
    for (llvm::MachineInstr& instr : function.front()) {
        if (instr.getOpcode() != x86.LEA64r.getOpcode()
                || !instr.getOperand(1).isFI())
            continue;
        const int idx = instr.getOperand(1).getIndex();
        const std::int64_t size = frame.getObjectSize(idx);

        // Only promote stack slots accessed directly.
        // Other uses of the address could let another pointer alias the slot.
        llvm::Register address = instr.getOperand(0).getReg();
        // Note: use_operands() may return uses out of instruction order.
        if (llvm::all_of(
                function.getRegInfo().use_operands(address),
                [&](const llvm::MachineOperand& use) {
                    return isDirectAccess(x86, use, size);
                }))
            slots.try_emplace(address, Slot{.address = &instr});
    }

    // Collect accesses in instruction order.
    for (llvm::MachineBasicBlock& block : function) {
        for (llvm::MachineInstr& instr : block) {
            const unsigned int op = instr.getOpcode();
            const bool isLoad =
                op == x86.MOV32rm.getOpcode() || op == x86.MOV64rm.getOpcode();
            const bool isStore =
                op == x86.MOV32mr.getOpcode() || op == x86.MOV64mr.getOpcode();
            if (!isLoad && !isStore)
                continue;
            const llvm::MachineOperand& base = instr.getOperand(isLoad ? 1 : 0);
            const auto slot = slots.find(base.getReg());
            if (slot != slots.end())
                slot->second.accesses.push_back(&instr);
        }
    }
    return slots;
}

/// Load a stack argument into a new virtual register and return that register.
llvm::Register loadArgument(const X86& x86, llvm::MachineInstr& address) {
    llvm::MachineFunction& function = *address.getMF();
    const int idx = address.getOperand(1).getIndex();
    const std::int64_t size = function.getFrameInfo().getObjectSize(idx);
    const llvm::MCInstrDesc* load;
    llvm::Register value;
    if (size == 4) {
        load = &x86.MOV32rm;
        value = function.getRegInfo().createVirtualRegister(x86.GR32);
    } else if (size == 8) {
        load = &x86.MOV64rm;
        value = function.getRegInfo().createVirtualRegister(x86.GR64);
    } else {
        llvm_unreachable("unsupported size");
    }
    llvm::BuildMI(function.front(), address, {}, *load, value)
        .addFrameIndex(idx).addImm(1).addReg(0).addImm(0).addReg(0);
    return value;
}

/// Tell the SSA updater which register holds the slot's value at the end
/// of each block that defines it.
void recordDefinitions(
        llvm::MachineSSAUpdater& updater,
        const Slot& slot,
        llvm::Register initial) {
    llvm::MachineBasicBlock* block = slot.address->getParent();
    llvm::Register value = initial;
    for (llvm::MachineInstr* access : slot.accesses) {
        if (!access->mayStore())
            continue;
        // Only the final definition in each block reaches its successors.
        if (block != access->getParent()) {
            updater.AddAvailableValue(block, value);
            block = access->getParent();
        }
        value = access->getOperand(5).getReg();
    }
    updater.AddAvailableValue(block, value);
}

void promote(const X86& x86, const Slot& slot) {
    llvm::MachineFunction& function = *slot.address->getMF();
    llvm::MachineFrameInfo& frame = function.getFrameInfo();
    const int idx = slot.address->getOperand(1).getIndex();
    llvm::MachineSSAUpdater updater(function);
    llvm::Register initial;
    if (frame.isFixedObjectIndex(idx)) {
        // Stack arguments need one initial load from their ABI slot.
        initial = loadArgument(x86, *slot.address);
    } else {
        // Locals and register parameters always start with a store.
        initial = slot.accesses.front()->getOperand(5).getReg();
        frame.RemoveStackObject(idx);
    }
    updater.Initialize(initial);
    recordDefinitions(updater, slot, initial);
    slot.address->eraseFromParent();

    // Replace stack accesses with virtual registers:
    llvm::SmallVector<llvm::MachineInstr*> copies;
    llvm::MachineBasicBlock* currentBlock = &function.front();
    llvm::Register currentReg = initial;
    for (llvm::MachineInstr* access : slot.accesses) {
        if (currentBlock != access->getParent()) {
            // Reset the tracked register on entry to a new basic block.
            currentBlock = access->getParent();
            currentReg = llvm::Register();
        }
        if (access->mayStore()) {
            // Remember the source register for subsequent loads.
            currentReg = access->getOperand(5).getReg();
        } else {
            // For a load before the first store, ask LLVM for the incoming
            // register. LLVM may insert a PHI and return its destination.
            if (!currentReg)
                currentReg = updater.GetValueInMiddleOfBlock(currentBlock);
            llvm::Register result = access->getOperand(0).getReg();
            // Add the new copy instruction and save it.
            copies.push_back(
                llvm::BuildMI(*currentBlock, *access, {}, x86.COPY, result)
                    .addReg(currentReg));
        }
        // Remove the old load/store.
        access->eraseFromParent();
    }

    // Wait until all PHIs are built so replaceRegWith() also updates
    // any PHIs that use the copy's destination register.
    for (llvm::MachineInstr* copy : copies) {
        llvm::Register from = copy->getOperand(0).getReg();
        llvm::Register to   = copy->getOperand(1).getReg();
        copy->eraseFromParent();
        function.getRegInfo().replaceRegWith(from, to);
    }
}

} // namespace

llvm::PreservedAnalyses PromoteStackSlots::run(
        llvm::MachineFunction& function,
        llvm::MachineFunctionAnalysisManager&) {
    const llvm::MapVector<llvm::Register, Slot> slots =
        collectSlots(function, x86);
    if (slots.empty())
        return llvm::PreservedAnalyses::all();
    function.getProperties().resetNoPHIs();
    for (const auto& [address, slot] : slots)
        promote(x86, slot);
    return llvm::PreservedAnalyses::none();
}

} // namespace cflat::codegen::mir
