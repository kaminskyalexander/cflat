#include "slr1.h"

#include <llvm/ADT/STLExtras.h>
#include <llvm/ADT/Twine.h>
#include <llvm/Support/raw_ostream.h>
#include <llvm/TableGen/Record.h>

#include <algorithm>
#include <string>

namespace cflat::tblgen {

namespace {

/// Used for printing diagnostics.
void printAction(
        llvm::raw_ostream& output,
        const Action& action,
        llvm::ArrayRef<Production> productions) {
    if (const auto* shift = std::get_if<Shift>(&action)) {
        output << "shift to state " << shift->destination;
    } else if (const auto* reduce = std::get_if<Reduce>(&action)) {
        const auto& production = productions[reduce->production];
        output << "reduce by production " << reduce->production << " ("
               << production.lhs->getName() << " ->";
        if (production.rhs.empty())
            output << " []";
        for (const llvm::Record* symbol : production.rhs)
            output << ' ' << symbol->getName();
        output << ')';
    } else {
        output << "accept";
    }
}

/// Insert an action or report a conflict.
/// https://en.wikipedia.org/wiki/LR_parser#Conflicts_in_the_constructed_tables
llvm::Error addAction(
        SLR1TableRow& row,
        std::size_t state,
        const llvm::Record& lookahead,
        const Action& action,
        llvm::ArrayRef<Production> productions) {
    const auto [entry, inserted] = row.actions.try_emplace(&lookahead, action);
    if (inserted || entry->second == action)
        return llvm::Error::success();

    // Error!
    std::string message;
    llvm::raw_string_ostream output(message);
    output << "SLR(1) conflict in state " << state
           << " on " << lookahead.getName() << ": ";
    printAction(output, entry->second, productions);
    output << " vs ";
    printAction(output, action, productions);
    return llvm::createStringError(llvm::inconvertibleErrorCode(), message);
}

} // namespace

llvm::Expected<std::vector<SLR1TableRow>> buildSLR1Tables(
        llvm::ArrayRef<Production> productions,
        llvm::ArrayRef<LR0State> states,
        const GrammarSets& sets,
        const llvm::Record& end) {
    std::vector<SLR1TableRow> tables(states.size());
    for (std::size_t id = 0; id < states.size(); ++id) {
        SLR1TableRow& row = tables[id];
        // Add shifts for terminal edges and GOTOs for nonterminal edges.
        // https://en.wikipedia.org/wiki/LR_parser#Action_and_goto_tables
        for (const LR0Transition& edge : states[id].transitions) {
            const llvm::Record& symbol = *edge.symbol;
            if (symbol.isSubClassOf("Nonterminal")) {
                row.gotos.try_emplace(&symbol, edge.destination);
                continue;
            }
            if (!symbol.isSubClassOf("Terminal")) {
                return llvm::createStringError(
                    llvm::inconvertibleErrorCode(),
                    llvm::Twine("expected a grammar terminal or nonterminal: ")
                        + symbol.getName());
            }
            if (llvm::Error error = addAction(
                    row, id, symbol, Shift{edge.destination}, productions))
                return error;
        }

        // Reduce completed rules on FOLLOW. Accept the augmented start on EOF.
        // https://en.wikipedia.org/wiki/Simple_LR_parser#Lookahead_sets
        for (const LR0Item& item : states[id].items) {
            const Production& production = productions[item.production];
            if (item.dot != production.rhs.size())
                continue;

            if (!production.lhs) {
                if (llvm::Error error = addAction(
                        row, id, end, Accept{}, productions))
                    return error;
                continue;
            }

            // Quality of life: convert the follow set to a vector...
            llvm::SmallVector<const llvm::Record *> lookaheads =
                llvm::to_vector(sets.at(production.lhs).follow);
            /// ...and sort it, so that the first reported conflict
            /// is stable between runs.
            std::ranges::sort(lookaheads, {}, &llvm::Record::getName);
            for (const llvm::Record* lookahead : lookaheads) {
                if (llvm::Error error = addAction(
                        row, id, *lookahead, Reduce{item.production},
                        productions))
                    return error;
            }
        }
    }
    return tables;
}

} // namespace cflat::tblgen
