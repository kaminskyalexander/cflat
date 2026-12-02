#include "grammar.h"

#include <llvm/ADT/STLExtras.h>
#include <llvm/TableGen/Record.h>

namespace cflat::tblgen {
namespace {

bool addTerminals(TerminalSet& destination, const TerminalSet& source) {
    if (&destination == &source)
        return false;
    const std::size_t previousSize = destination.size();
    destination.insert_range(source);
    return destination.size() != previousSize;
}

// https://en.wikipedia.org/wiki/Context-free_grammar#Reachability,_productiveness,_nullability
void computeNullable(
        llvm::ArrayRef<Production> productions, GrammarSets& sets) {
    bool changed;
    do {
        changed = false;
        for (const Production& production : productions) {
            bool& nullable = sets.at(production.lhs).nullable;
            if (nullable)
                continue;
            nullable = llvm::all_of(
                production.rhs, [&sets](const llvm::Record* symbol) {
                    return sets.at(symbol).nullable;
                });
            changed |= nullable;
        }
    } while (changed);
}

// https://en.wikipedia.org/wiki/LL_parser#Constructing_an_LL(1)_parsing_table
void computeFirst(llvm::ArrayRef<Production> productions, GrammarSets& sets) {
    bool changed;
    do {
        changed = false;
        for (const Production& production : productions) {
            TerminalSet& first = sets.at(production.lhs).first;
            for (const llvm::Record* symbol : production.rhs) {
                const SymbolSets& symbolSets = sets.at(symbol);
                changed |= addTerminals(first, symbolSets.first);
                if (!symbolSets.nullable)
                    break;
            }
        }
    } while (changed);
}

// https://en.wikipedia.org/wiki/LL_parser#Constructing_an_LL(1)_parsing_table
void computeFollow(llvm::ArrayRef<Production> productions, GrammarSets& sets) {
    bool changed;
    do {
        changed = false;
        for (const Production& production : productions) {
            // Track what can follow the current position, right to left.
            TerminalSet following = sets.at(production.lhs).follow;
            for (const llvm::Record* symbol : llvm::reverse(production.rhs)) {
                SymbolSets& symbolSets = sets.at(symbol);
                if (symbol->isSubClassOf("Nonterminal"))
                    changed |= addTerminals(symbolSets.follow, following);
                if (!symbolSets.nullable)
                    following.clear();
                following.insert_range(symbolSets.first);
            }
        }
    } while (changed);
}

} // namespace

std::vector<Production> readProductions(
        llvm::ArrayRef<const llvm::Record*> records) {
    std::vector<Production> productions;
    productions.reserve(records.size());
    for (const llvm::Record* record : records) {
        productions.emplace_back(
            record->getValueAsDef("LHS"),
            record->getValueAsListOfDefs("RHS"));
    }
    return productions;
}

GrammarSets computeGrammarSets(
        llvm::ArrayRef<Production> productions,
        llvm::ArrayRef<const llvm::Record*> symbols,
        const llvm::Record& start,
        const llvm::Record& end) {
    GrammarSets sets;
    sets.reserve(symbols.size());
    for (const llvm::Record* symbol : symbols) {
        SymbolSets& symbolSets = sets[symbol];
        if (symbol->isSubClassOf("Terminal"))
            symbolSets.first.insert(symbol);
    }

    computeNullable(productions, sets);
    computeFirst(productions, sets);
    sets.at(&start).follow.insert(&end);
    computeFollow(productions, sets);
    return sets;
}

} // namespace cflat::tblgen
