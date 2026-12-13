#include "emit_parser_tables.h"
#include "emit_token_kinds.h"
#include "emit_x86.h"
#include "grammar.h"
#include "lr0.h"
#include "slr1.h"

#include <llvm/ADT/ArrayRef.h>
#include <llvm/ADT/STLExtras.h>
#include <llvm/Support/CommandLine.h>
#include <llvm/Support/Error.h>
#include <llvm/Support/InitLLVM.h>
#include <llvm/Support/raw_ostream.h>
#include <llvm/TableGen/Error.h>
#include <llvm/TableGen/Main.h>
#include <llvm/TableGen/Record.h>

#include <algorithm>
#include <cstddef>
#include <vector>

namespace cflat::tblgen {
namespace {

enum class OutputMode { None, DumpGrammar, TokenKinds, ParserTables, X86 };

llvm::cl::opt<OutputMode> outputMode(
    llvm::cl::desc("Output mode"),
    llvm::cl::values(
        clEnumValN(OutputMode::DumpGrammar, "dump-grammar",
                   "Print the grammar, grammar sets, and LR(0) states"),
        clEnumValN(OutputMode::TokenKinds, "gen-token-kinds",
                   "Emit the lexer token kinds and their names"),
        clEnumValN(OutputMode::ParserTables, "gen-parser-tables",
                   "Emit the SLR(1) parser tables and production kinds"),
        clEnumValN(OutputMode::X86, "gen-x86",
                   "Emit X86 selector members and initialization")),
    llvm::cl::init(OutputMode::None));

void printItem(
        llvm::raw_ostream& output,
        const Production& production,
        std::size_t dot) {
    output << (production.lhs ? production.lhs->getName() : "S'") << " ->";
    const llvm::ArrayRef<const llvm::Record*> rhs = production.rhs;
    for (const llvm::Record* symbol : rhs.take_front(dot)) {
        output << ' ' << symbol->getName();
    }
    output << " .";
    for (const llvm::Record* symbol : rhs.drop_front(dot)) {
        output << ' ' << symbol->getName();
    }
    output << '\n';
}

void printTerminalSet(llvm::raw_ostream& output, const TerminalSet& terminals) {
    std::vector<const llvm::Record*> ordered(
        terminals.begin(), terminals.end());
    std::ranges::sort(ordered, {}, &llvm::Record::getName);
    output << '{';
    llvm::interleaveComma(
        ordered, output,
        [&output](const llvm::Record* token) { output << token->getName(); });
    output << '}';
}

void dumpGrammar(
        llvm::raw_ostream& output,
        const llvm::RecordKeeper& records,
        const llvm::Record& grammar,
        llvm::ArrayRef<Production> productions,
        const GrammarSets& sets,
        llvm::ArrayRef<LR0State> states,
        std::size_t tableRows) {
    const llvm::ArrayRef<const llvm::Record *> productionRecords =
        records.getAllDerivedDefinitionsIfDefined("Production");
    output << "Start: " << grammar.getValueAsDef("Start")->getName() << '\n';
    output << "End: " << grammar.getValueAsDef("End")->getName() << '\n';
    output << "Productions: " << productionRecords.size() << '\n';

    for (const auto& [record, production]
            : llvm::zip_equal(productionRecords, productions.drop_back())) {
        output << record->getName() << ' ' << production.lhs->getName() << " ->";
        if (production.rhs.empty())
            output << " []";
        for (const llvm::Record* symbol : production.rhs)
            output << ' ' << symbol->getName();
        output << '\n';
    }

    output << "\nGrammar sets\n";
    for (const llvm::Record* symbol :
        records.getAllDerivedDefinitionsIfDefined("Nonterminal")) {
        const SymbolSets& symbolSets = sets.at(symbol);
        output << symbol->getName()
               << " nullable=" << (symbolSets.nullable ? "yes" : "no")
               << " FIRST=";
        printTerminalSet(output, symbolSets.first);
        output << " FOLLOW=";
        printTerminalSet(output, symbolSets.follow);
        output << '\n';
    }

    output << "\nLR(0) states: " << states.size() << '\n';
    for (std::size_t id = 0; id < states.size(); ++id) {
        const LR0State& state = states[id];
        output << "\nState " << id << '\n';
        for (const LR0Item& item : state.items) {
            printItem(output, productions[item.production], item.dot);
        }
        for (const LR0Transition& transition : state.transitions) {
            output << "  on " << transition.symbol->getName() << " -> state "
                   << transition.destination << '\n';
        }
    }
    output << "\nSLR(1) table rows: " << tableRows << '\n';
}

bool emitOutput(
        llvm::raw_ostream& output,
        const llvm::RecordKeeper& records) {
    if (outputMode == OutputMode::TokenKinds) {
        emitTokenKinds(output, records);
        return false;
    }
    if (outputMode == OutputMode::X86)
        return emitX86(output, records);

    const llvm::ArrayRef<const llvm::Record *> grammars =
        records.getAllDerivedDefinitionsIfDefined("Grammar");
    if (grammars.size() != 1) {
        llvm::PrintError("expected exactly one Grammar definition");
        return true;
    }

    const llvm::Record& grammar = *grammars.front();
    const llvm::Record* start = grammar.getValueAsDef("Start");
    const llvm::Record* end = grammar.getValueAsDef("End");
    const llvm::ArrayRef<const llvm::Record *> productionRecords =
        records.getAllDerivedDefinitionsIfDefined("Production");
    std::vector<Production> productions = readProductions(productionRecords);
    const llvm::ArrayRef<const llvm::Record *> symbols =
        records.getAllDerivedDefinitionsIfDefined("Symbol");
    const GrammarSets sets = computeGrammarSets(
        productions, symbols, *start, *end);

    const LR0Item kernel[] = {{productions.size(), 0}};
    productions.push_back({nullptr, {start}});
    const std::vector<LR0State> states = buildLR0Graph(productions, kernel);
    llvm::Expected<std::vector<SLR1TableRow>> tables = buildSLR1Tables(
        productions, states, sets, *end);
    if (!tables) {
        llvm::PrintError(llvm::toString(tables.takeError()));
        return true;
    }

    const auto declaredProductions = llvm::ArrayRef(productions).drop_back();
    if (outputMode == OutputMode::ParserTables) {
        emitParserTables(output, records, declaredProductions, *tables);
    } else if (outputMode == OutputMode::DumpGrammar) {
        dumpGrammar(
            output, records, grammar, productions, sets, states, tables->size());
    }
    return false;
}

} // namespace
} // namespace cflat::tblgen

int main(int argc, char* argv[]) {
    llvm::InitLLVM init(argc, argv);
    llvm::cl::ParseCommandLineOptions(argc, argv, "C Flat TableGen tool\n");
    if (cflat::tblgen::outputMode == cflat::tblgen::OutputMode::None) {
        llvm::cl::PrintHelpMessage(false, true);
        return 0;
    }
    return llvm::TableGenMain(argv[0], cflat::tblgen::emitOutput);
}
