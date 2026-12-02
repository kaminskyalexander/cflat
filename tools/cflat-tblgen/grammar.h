#pragma once

#include <llvm/ADT/ArrayRef.h>
#include <llvm/ADT/DenseMap.h>
#include <llvm/ADT/SmallPtrSet.h>

#include <vector>

namespace llvm {
class Record;
}

namespace cflat::tblgen {

struct Production {
    const llvm::Record* lhs; ///< Null for the augmented start production.
    std::vector<const llvm::Record*> rhs;
};

std::vector<Production> readProductions(
    llvm::ArrayRef<const llvm::Record*> records);

using TerminalSet = llvm::SmallPtrSet<const llvm::Record*, 8>;

struct SymbolSets {
    bool nullable = false;
    TerminalSet first;
    TerminalSet follow;
};

using GrammarSets = llvm::DenseMap<const llvm::Record*, SymbolSets>;

// Compute sets for the grammar's declared productions.
GrammarSets computeGrammarSets(
    llvm::ArrayRef<Production> productions,
    llvm::ArrayRef<const llvm::Record*> symbols,
    const llvm::Record& start,
    const llvm::Record& end);

} // namespace cflat::tblgen
