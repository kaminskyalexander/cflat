#include "lr0.h"

#include <llvm/ADT/SetVector.h>

#include <algorithm>
#include <map>
#include <set>
#include <utility>

namespace cflat::tblgen {
namespace {

const llvm::Record* symbolAfterDot(
        llvm::ArrayRef<Production> productions,
        const LR0Item& item) {
    const std::vector<const llvm::Record *>& rhs =
        productions[item.production].rhs;
    return (item.dot == rhs.size()) ? nullptr : rhs[item.dot];
}

// https://en.wikipedia.org/wiki/LR_parser#Closure_of_item_sets
std::vector<LR0Item> closure(
        llvm::ArrayRef<Production> productions,
        llvm::ArrayRef<LR0Item> kernel) {
    std::set<LR0Item> seen(kernel.begin(), kernel.end());
    // Construct from seen to eliminate duplicates.
    std::vector<LR0Item> items(seen.begin(), seen.end());
    // Visit appended items until no more productions can be added.
    for (std::size_t index = 0; index < items.size(); ++index) {
        const llvm::Record* symbol = symbolAfterDot(productions, items[index]);
        if (!symbol)
            continue;
        for (std::size_t id = 0; id < productions.size(); ++id) {
            const LR0Item next{id, 0};
            if (productions[id].lhs == symbol && seen.insert(next).second) {
                items.push_back(next);
            }
        }
    }
    return items;
}

std::vector<LR0Item> goTo(
        llvm::ArrayRef<Production> productions,
        llvm::ArrayRef<LR0Item> state,
        const llvm::Record& symbol) {
    std::vector<LR0Item> kernel;
    for (const LR0Item& item : state)
        if (symbolAfterDot(productions, item) == &symbol)
            kernel.push_back({item.production, item.dot + 1});
    return closure(productions, kernel);
}

std::size_t findOrAddState(
        std::vector<LR0Item> items,
        std::vector<LR0State>& states,
        std::map<std::vector<LR0Item>, std::size_t>& stateIds) {
    std::ranges::sort(items);
    const auto [entry, inserted] = stateIds.try_emplace(items, states.size());
    if (inserted)
        states.push_back({std::move(items), {}});
    return entry->second;
}

} // namespace

std::vector<LR0State> buildLR0Graph(
        llvm::ArrayRef<Production> productions,
        llvm::ArrayRef<LR0Item> initialKernel) {
    std::vector<LR0State> states;
    std::map<std::vector<LR0Item>, std::size_t> stateIds;

    findOrAddState(closure(productions, initialKernel), states, stateIds);
    for (std::size_t source = 0; source < states.size(); ++source) {
        llvm::SmallSetVector<const llvm::Record*, 8> symbols;
        // Collect distinct symbols after dots.
        for (const LR0Item& item : states[source].items) {
            const llvm::Record* symbol = symbolAfterDot(productions, item);
            if (symbol) {
                symbols.insert(symbol);
            }
        }

        // Record one transition per symbol.
        for (const llvm::Record* symbol : symbols) {
            const std::size_t destination = findOrAddState(
                goTo(productions, states[source].items, *symbol),
                states, stateIds);
            states[source].transitions.push_back({symbol, destination});
        }
    }
    return states;
}

} // namespace cflat::tblgen
