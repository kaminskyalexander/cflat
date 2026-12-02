#pragma once

#include "grammar.h"

#include <llvm/ADT/ArrayRef.h>

#include <cstddef>
#include <vector>

namespace cflat::tblgen {

struct LR0Item {
    std::size_t production;
    std::size_t dot;

    auto operator<=>(const LR0Item&) const = default;
};

struct LR0Transition {
    const llvm::Record* symbol;
    std::size_t destination;
};

struct LR0State {
    std::vector<LR0Item> items;
    std::vector<LR0Transition> transitions;
};

std::vector<LR0State> buildLR0Graph(
    llvm::ArrayRef<Production> productions,
    llvm::ArrayRef<LR0Item> initialKernel);

} // namespace cflat::tblgen
