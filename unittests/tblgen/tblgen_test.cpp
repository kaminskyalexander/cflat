#include "grammar.h"
#include "lr0.h"
#include "slr1.h"

#include <gtest/gtest.h>
#include <llvm/ADT/ArrayRef.h>
#include <llvm/ADT/SmallPtrSet.h>
#include <llvm/ADT/StringRef.h>
#include <llvm/Support/Error.h>
#include <llvm/Support/MemoryBuffer.h>
#include <llvm/Support/SourceMgr.h>
#include <llvm/TableGen/Parser.h>
#include <llvm/TableGen/Record.h>

#include <algorithm>
#include <cstddef>
#include <memory>
#include <ostream>
#include <utility>
#include <vector>

namespace cflat::tblgen {

void printTo(const LR0Item& item, std::ostream* output) {
    *output << '(' << item.production << ", " << item.dot << ')';
}

namespace {

void expectItems(const LR0State& state, std::vector<LR0Item> expected) {
    std::ranges::sort(expected);
    EXPECT_EQ(state.items, expected);
}

void expectProperties(
        const GrammarSets& sets,
        const llvm::Record* symbol,
        bool nullable,
        const TerminalSet& first,
        const TerminalSet& follow) {
    ASSERT_NE(symbol, nullptr);
    SCOPED_TRACE(symbol->getName().str());
    const auto found = sets.find(symbol);
    ASSERT_NE(found, sets.end());
    EXPECT_EQ(found->second.nullable, nullable);
    EXPECT_EQ(found->second.first, first);
    EXPECT_EQ(found->second.follow, follow);
}

class TableGenTest : public testing::Test {
protected:
    bool load(std::unique_ptr<llvm::MemoryBuffer> buffer) {
        sources.AddNewSourceBuffer(std::move(buffer), {});
        return !llvm::TableGenParseFile(sources, records);
    }

    llvm::SourceMgr sources;
    llvm::RecordKeeper records;
};

class CFlatTableGen : public TableGenTest {
protected:
    void SetUp() override {
        auto input = llvm::MemoryBuffer::getFile(CFLAT_GRAMMAR);
        ASSERT_TRUE(input) << input.getError().message();
        ASSERT_TRUE(load(std::move(*input)));

        const llvm::ArrayRef<const llvm::Record *> grammars =
            records.getAllDerivedDefinitions("Grammar");
        ASSERT_EQ(grammars.size(), 1u);
        start = grammars.front()->getValueAsDef("Start");
        end = grammars.front()->getValueAsDef("End");
        productionRecords = records.getAllDerivedDefinitions("Production");
        productions = readProductions(productionRecords);
    }

    std::size_t productionId(llvm::StringRef name) const {
        const auto found = std::ranges::find(
            productionRecords, records.getDef(name));
        return found - productionRecords.begin();
    }

    const llvm::Record* start = nullptr;
    const llvm::Record* end = nullptr;
    llvm::ArrayRef<const llvm::Record*> productionRecords;
    std::vector<Production> productions;
};

TEST_F(CFlatTableGen, ReadsOrderedAndEmptyProductions) {
    // Check the start symbol, end token, and production count.
    EXPECT_EQ(start, records.getDef("program"));
    EXPECT_EQ(end, records.getDef("END"));
    EXPECT_EQ(productions.size(), productionRecords.size());

    // PtrType preserves the INT STAR order.
    const std::size_t ptr = productionId("PtrType");
    ASSERT_LT(ptr, productions.size());
    EXPECT_EQ(productions[ptr].lhs, records.getDef("type"));
    EXPECT_EQ(productions[ptr].rhs, (std::vector{
        records.getDef("INT"), records.getDef("STAR")}));

    // NoParameters has an empty right-hand side.
    const std::size_t noParameters = productionId("NoParameters");
    ASSERT_LT(noParameters, productions.size());
    EXPECT_EQ(productions[noParameters].lhs, records.getDef("parameters"));
    EXPECT_TRUE(productions[noParameters].rhs.empty());
}

TEST_F(CFlatTableGen, ComputesGrammarSets) {
    const GrammarSets sets = computeGrammarSets(
        productions, records.getAllDerivedDefinitions("Symbol"), *start, *end);
    const llvm::Record* integer = records.getDef("INT");

    // A program starts with INT and is followed by END.
    expectProperties(sets, start, false, {integer}, {end});

    // A type starts with INT and precedes an identifier.
    expectProperties(
        sets, records.getDef("type"), false,
        {integer}, {records.getDef("IDENTIFIER")});

    // Parameters can be empty or start with INT or VOID, with ')' to follow.
    expectProperties(
        sets, records.getDef("parameters"), true,
        {integer, records.getDef("VOID")}, {records.getDef("R_PAREN")});
}

TEST_F(CFlatTableGen, BuildsLR0Graph) {
    const std::size_t augmented = productions.size();
    productions.push_back({nullptr, {start}});
    const auto states = buildLR0Graph(productions, {{augmented, 0}});

    const std::size_t program   = productionId("ProgramStart");
    const std::size_t first     = productionId("FirstFunction");
    const std::size_t append    = productionId("AppendFunction");
    const std::size_t function  = productionId("FunctionDefinition");
    const LR0State& initial = states.front();
    expectItems(
        initial,
        {{augmented, 0}, {program, 0}, {first, 0}, {append, 0}, {function, 0}});

    const auto functions = std::ranges::find(
        initial.transitions, records.getDef("functions"),
        &LR0Transition::symbol);
    ASSERT_NE(functions, initial.transitions.end());
    ASSERT_LT(functions->destination, states.size());
    expectItems(
        states[functions->destination],
        {{program, 1}, {append, 1}, {function, 0}});

    // Each distinct symbol after a dot has exactly one outgoing edge.
    for (std::size_t stateId = 0; stateId < states.size(); ++stateId) {
        SCOPED_TRACE(stateId);
        const LR0State& state = states[stateId];
        llvm::SmallPtrSet<const llvm::Record*, 8> expectedSymbols;
        for (const LR0Item& item : state.items) {
            ASSERT_LT(item.production, productions.size());
            const auto& rhs = productions[item.production].rhs;
            ASSERT_LE(item.dot, rhs.size());
            if (item.dot < rhs.size())
                expectedSymbols.insert(rhs[item.dot]);
        }
        for (const LR0Transition& edge : state.transitions) {
            EXPECT_TRUE(expectedSymbols.erase(edge.symbol));
            EXPECT_LT(edge.destination, states.size());
        }
        EXPECT_TRUE(expectedSymbols.empty());
    }
}

TEST_F(CFlatTableGen, BuildsSLR1ActionAndGotoTables) {
    // Build the LR(0) graph and its SLR(1) tables.
    const GrammarSets sets = computeGrammarSets(
        productions, records.getAllDerivedDefinitions("Symbol"), *start, *end);
    const std::size_t augmented = productions.size();
    productions.push_back({nullptr, {start}});
    const std::vector<LR0State> states = buildLR0Graph(
        productions, {{augmented, 0}});
    llvm::Expected<std::vector<SLR1TableRow>> tables = buildSLR1Tables(
        productions, states, sets, *end);
    if (!tables)
        FAIL() << llvm::toString(tables.takeError());
    ASSERT_EQ(tables->size(), states.size());

    // After INT in a type, shift on STAR and reduce on IDENTIFIER.
    const std::size_t intType = productionId("IntType");
    const std::size_t ptrType = productionId("PtrType");
    const auto afterInt = std::ranges::find_if(
        states, [intType](const LR0State& state) {
            return std::ranges::contains(state.items, LR0Item{intType, 1});
        });
    ASSERT_NE(afterInt, states.end());
    const llvm::DenseMap<const llvm::Record*, Action>& typeActions =
        (*tables)[afterInt - states.begin()].actions;
    const llvm::Record* star = records.getDef("STAR");
    const llvm::Record* identifier = records.getDef("IDENTIFIER");
    ASSERT_TRUE(typeActions.contains(star));
    const Shift* shift = std::get_if<Shift>(&typeActions.at(star));
    ASSERT_NE(shift, nullptr);
    ASSERT_LT(shift->destination, states.size());
    expectItems(states[shift->destination], {{ptrType, 2}});
    ASSERT_TRUE(typeActions.contains(identifier));
    EXPECT_EQ(typeActions.at(identifier), Action{Reduce{intType}});
    EXPECT_FALSE(typeActions.contains(end));

    // Reduce an empty parameter list on R_PAREN.
    const std::size_t noParameters = productionId("NoParameters");
    const auto parameters = std::ranges::find_if(
        states, [noParameters](const LR0State& state) {
            return std::ranges::contains(state.items, LR0Item{noParameters, 0});
        });
    ASSERT_NE(parameters, states.end());
    const llvm::DenseMap<const llvm::Record*, Action>& parameterActions =
        (*tables)[parameters - states.begin()].actions;
    const llvm::Record* rParen = records.getDef("R_PAREN");
    ASSERT_TRUE(parameterActions.contains(rParen));
    EXPECT_EQ(parameterActions.at(rParen), Action{Reduce{noParameters}});

    // GOTO on the start symbol leads to acceptance on END.
    const llvm::DenseMap<const llvm::Record *, std::size_t>& initialGotos =
        tables->front().gotos;
    ASSERT_TRUE(initialGotos.contains(start));
    const std::size_t acceptState = initialGotos.at(start);
    ASSERT_LT(acceptState, states.size());
    expectItems(states[acceptState], {{augmented, 1}});
    const llvm::DenseMap<const llvm::Record*, Action>& acceptActions =
        (*tables)[acceptState].actions;
    ASSERT_TRUE(acceptActions.contains(end));
    EXPECT_EQ(acceptActions.at(end), Action{Accept{}});
    EXPECT_EQ(acceptActions.size(), 1u);
}

class SmallTableGen : public TableGenTest {
protected:
    void SetUp() override {
        auto input = llvm::MemoryBuffer::getFile(
            CFLAT_TBLGEN_INPUTS "/symbols.td");
        ASSERT_TRUE(input) << input.getError().message();
        ASSERT_TRUE(load(std::move(*input)));
    }

    llvm::Expected<std::vector<SLR1TableRow>> buildTables(
            std::vector<Production> productions) {
        const llvm::Record* root = records.getDef("root");
        const llvm::Record* end  = records.getDef("END");
        const GrammarSets sets = computeGrammarSets(
            productions, records.getAllDerivedDefinitions("Symbol"),
            *root, *end);
        const LR0Item kernel[] = {{productions.size(), 0}};
        productions.push_back({nullptr, {root}});
        const auto states = buildLR0Graph(productions, kernel);
        return buildSLR1Tables(productions, states, sets, *end);
    }
};

TEST_F(SmallTableGen, PropagatesSetsThroughNullableAndRecursiveRules) {
    const llvm::Record* root    = records.getDef("root");
    const llvm::Record* prefix  = records.getDef("prefix");
    const llvm::Record* middle  = records.getDef("middle");
    const llvm::Record* tail    = records.getDef("tail");
    const llvm::Record* word    = records.getDef("WORD");
    const llvm::Record* comma   = records.getDef("COMMA");
    const llvm::Record* semi    = records.getDef("SEMI");
    const llvm::Record* end     = records.getDef("END");
    const std::vector<Production> productions{
        {root, {prefix, middle, tail, semi}},
        {root, {tail}},
        {prefix, {word}},
        {prefix, {}},
        {middle, {tail}},
        {tail, {middle}},
        {tail, {comma, word}},
        {tail, {}},
    };
    const GrammarSets sets = computeGrammarSets(
        productions, records.getAllDerivedDefinitions("Symbol"), *root, *end);

    expectProperties(sets, root, true, {word, comma, semi}, {end});
    expectProperties(sets, prefix, true, {word}, {comma, semi});
    expectProperties(sets, middle, true, {comma}, {comma, semi, end});
    expectProperties(sets, tail, true, {comma}, {comma, semi, end});
}

TEST_F(SmallTableGen, ReusesStateOnRecursiveTransition) {
    const llvm::Record* root = records.getDef("root");
    const llvm::Record* tail = records.getDef("tail");
    const llvm::Record* word = records.getDef("WORD");
    const std::vector<Production> productions{
        {root, {tail}},
        {tail, {word, tail}},
        {tail, {}},
        {nullptr, {root}},
    };
    const std::vector<LR0State> states = buildLR0Graph(
        productions, {{3, 0}, {3, 0}});
    ASSERT_EQ(states.size(), 5u);
    const LR0State& initial = states.front();
    expectItems(initial, {{0, 0}, {1, 0}, {2, 0}, {3, 0}});

    const auto wordTransition = std::ranges::find(
        initial.transitions, word, &LR0Transition::symbol);
    ASSERT_NE(wordTransition, initial.transitions.end());
    ASSERT_LT(wordTransition->destination, states.size());
    const LR0State& repeat = states[wordTransition->destination];
    expectItems(repeat, {{1, 1}, {1, 0}, {2, 0}});

    const auto loop = std::ranges::find(
        repeat.transitions, word, &LR0Transition::symbol);
    ASSERT_NE(loop, repeat.transitions.end());
    EXPECT_EQ(loop->destination, wordTransition->destination);
}

TEST_F(SmallTableGen, ReportsShiftReduceConflict) {
    const llvm::Record* root    = records.getDef("root");
    const llvm::Record* comma   = records.getDef("COMMA");
    const llvm::Record* word    = records.getDef("WORD");
    llvm::Expected<std::vector<SLR1TableRow>> tables = buildTables(
        {{root, {root, comma, root}}, {root, {word}}});
    ASSERT_FALSE(tables);
    const std::string message = llvm::toString(tables.takeError());
    const llvm::StringRef diagnostic(message);
    EXPECT_TRUE(diagnostic.starts_with("SLR(1) conflict in state ")) << message;
    EXPECT_TRUE(diagnostic.contains("on COMMA: shift to state ")) << message;
    EXPECT_TRUE(diagnostic.contains("(root -> root COMMA root)")) << message;
}

TEST_F(SmallTableGen, ReportsReduceReduceConflict) {
    const llvm::Record* root = records.getDef("root");
    const llvm::Record* prefix = records.getDef("prefix");
    const llvm::Record* tail = records.getDef("tail");
    const llvm::Record* word = records.getDef("WORD");
    llvm::Expected<std::vector<SLR1TableRow>> tables = buildTables(
        {{root, {prefix}}, {root, {tail}}, {prefix, {word}}, {tail, {word}}});
    ASSERT_FALSE(tables);
    const std::string message = llvm::toString(tables.takeError());
    EXPECT_TRUE(llvm::StringRef(message).contains("on END: reduce by ")) << message;
    EXPECT_TRUE(llvm::StringRef(message).contains("(prefix -> WORD)")) << message;
    EXPECT_TRUE(llvm::StringRef(message).contains("(tail -> WORD)")) << message;
}

} // namespace
} // namespace cflat::tblgen
