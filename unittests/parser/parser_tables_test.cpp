#include "parser/parser_tables.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <cstddef>
#include <span>

namespace cflat::parser::tables {
namespace {

std::span<const Action> actionsFor(const StateRow& row) {
    return std::span(actions).subspan(row.actionOffset, row.actionCount);
}

TEST(ParserTables, ShiftsStarAndReducesOnIdentifier) {
    // Verify the left-hand side and length of both type productions.
    const auto intType = std::ranges::find(
        productions, "IntType", &Production::name);
    const auto ptrType = std::ranges::find(
        productions, "PtrType", &Production::name);
    ASSERT_NE(intType, productions.end());
    ASSERT_NE(ptrType, productions.end());
    ASSERT_LT(intType->lhs, nonterminalNames.size());
    EXPECT_EQ(nonterminalNames[intType->lhs], "type");
    EXPECT_EQ(ptrType->lhs, intType->lhs);
    EXPECT_EQ(intType->rhsLength, 1u);
    EXPECT_EQ(ptrType->rhsLength, 2u);

    // Look up the terminal IDs for Star and Identifier.
    const auto star         = std::ranges::find(terminalNames, "Star");
    const auto identifier   = std::ranges::find(terminalNames, "Identifier");
    ASSERT_NE(star, terminalNames.end());
    ASSERT_NE(identifier, terminalNames.end());
    const std::size_t starId        = star          - terminalNames.begin();
    const std::size_t identifierId  = identifier    - terminalNames.begin();
    const std::size_t intTypeId     = intType       - productions.begin();

    // Find the state that reduces IntType on an identifier.
    const auto afterInt = std::ranges::find_if(
        states, [identifierId, intTypeId](const StateRow& row) {
            const std::span<const Action> entries = actionsFor(row);
            const auto action = std::ranges::find(
                entries, identifierId, &Action::terminal);
            return action != entries.end() &&
                   action->kind == ActionKind::Reduce &&
                   action->target == intTypeId;
        });
    ASSERT_NE(afterInt, states.end());

    // In that state, a star shifts to a new state.
    const std::span<const Action> entries = actionsFor(*afterInt);
    const auto shift = std::ranges::find(entries, starId, &Action::terminal);
    ASSERT_NE(shift, entries.end());
    ASSERT_EQ(shift->kind, ActionKind::Shift);
    ASSERT_LT(shift->target, states.size());

    // After shifting the star, an identifier triggers PtrType reduction.
    const std::span<const Action> afterStar = actionsFor(states[shift->target]);
    const auto reduce = std::ranges::find(
        afterStar, identifierId, &Action::terminal);
    ASSERT_NE(reduce, afterStar.end());
    EXPECT_EQ(reduce->kind, ActionKind::Reduce);
    EXPECT_EQ(reduce->target, ptrType - productions.begin());
}

TEST(ParserTables, GotoProgramReachesAccept) {
    ASSERT_FALSE(states.empty());
    const auto program  = std::ranges::find(nonterminalNames, "program");
    const auto end      = std::ranges::find(terminalNames, "End");
    ASSERT_NE(program, nonterminalNames.end());
    ASSERT_NE(end, terminalNames.end());
    const StateRow initial = states.front();
    const std::span<const Goto> entries = std::span(gotos).subspan(
        initial.gotoOffset, initial.gotoCount);
    const auto destination = std::ranges::find(
        entries, program - nonterminalNames.begin(), &Goto::nonterminal);
    ASSERT_NE(destination, entries.end());
    ASSERT_LT(destination->destination, states.size());

    const std::span<const Action> accept = actionsFor(
        states[destination->destination]);
    ASSERT_EQ(accept.size(), 1u);
    EXPECT_EQ(accept.front().terminal, end - terminalNames.begin());
    EXPECT_EQ(accept.front().kind, ActionKind::Accept);
}

} // namespace
} // namespace cflat::parser::tables
