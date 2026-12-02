#pragma once

#include "grammar.h"
#include "lr0.h"

#include <llvm/ADT/ArrayRef.h>
#include <llvm/ADT/DenseMap.h>
#include <llvm/Support/Error.h>

#include <cstddef>
#include <variant>
#include <vector>

namespace cflat::tblgen {

// operator== is needed for std::variant

struct Shift {
    std::size_t destination;
    bool operator==(const Shift&) const = default;
};

struct Reduce {
    std::size_t production;
    bool operator==(const Reduce&) const = default;
};

struct Accept {
    bool operator==(const Accept&) const = default;
};

using Action = std::variant<Shift, Reduce, Accept>;

struct SLR1TableRow {
    llvm::DenseMap<const llvm::Record*, Action> actions;
    llvm::DenseMap<const llvm::Record*, std::size_t> gotos;
};

llvm::Expected<std::vector<SLR1TableRow>> buildSLR1Tables(
    llvm::ArrayRef<Production> productions,
    llvm::ArrayRef<LR0State> states,
    const GrammarSets& sets,
    const llvm::Record& end);

} // namespace cflat::tblgen
