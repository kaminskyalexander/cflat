#include "parser.h"

#include "ast_builder.h"
#include "parser_tables.h"

#include <llvm/ADT/SmallVector.h>
#include <llvm/Support/raw_ostream.h>

#include <algorithm>
#include <cstddef>
#include <string_view>
#include <utility>
#include <variant>

namespace cflat::parser {
namespace {

const tables::Action* findAction(std::size_t state, std::size_t terminal) {
    const tables::StateRow& row = tables::states[state];
    const llvm::ArrayRef<tables::Action> entries =
        llvm::ArrayRef(tables::actions).slice(
            row.actionOffset, row.actionCount);
    const auto action = std::ranges::find(
        entries, terminal, &tables::Action::terminal);
    return (action == entries.end()) ? nullptr : action;
}

llvm::Expected<std::size_t> gotoState(
        std::size_t state, std::size_t nonterminal) {
    const tables::StateRow& row = tables::states[state];
    const llvm::ArrayRef<tables::Goto> entries =
        llvm::ArrayRef(tables::gotos).slice(row.gotoOffset, row.gotoCount);
    const auto entry = std::ranges::find(
        entries, nonterminal, &tables::Goto::nonterminal);
    if (entry == entries.end()) {
        return llvm::createStringError(
            "internal compiler error: missing GOTO after reduction in "
            "state %zu for nonterminal %zu",
            state, nonterminal);
    }
    return entry->destination;
}

} // namespace

char ParseError::ID = 0;

void ParseError::log(llvm::raw_ostream& out) const {
    switch (kind) {
    case Kind::UnexpectedToken:
        out << "unexpected token";
        return;
    case Kind::UnexpectedEndOfInput:
        out << "unexpected end of input";
        return;
    }
}

std::error_code ParseError::convertToErrorCode() const {
    return llvm::inconvertibleErrorCode();
}

llvm::Expected<ast::Program> parse(llvm::ArrayRef<lex::Token> tokens) {
    ASTBuilder builder;
    llvm::SmallVector<std::size_t, 32> states{0};
    // SLR(1) shift/reduce loop
    // https://en.wikipedia.org/wiki/LR_parser#LR_parser_loop
    for (std::size_t idx = 0; idx < tokens.size(); ++idx) {
        const lex::Token& lookahead = tokens[idx];
        const std::string_view name = lex::tokenName(lookahead.data);
        const auto terminal = std::ranges::find(tables::terminalNames, name);
        const std::size_t terminalId = terminal - tables::terminalNames.begin();
        const tables::Action* action = findAction(states.back(), terminalId);

        while (action && action->kind == tables::ActionKind::Reduce) {
            const auto& production = tables::productions[action->target];
            if (production.rhsLength >= states.size()) {
                return llvm::createStringError(
                    "internal compiler error: reduction by production %zu "
                    "would underflow the parser state stack in state %zu",
                    action->target, states.back());
            }
            if (llvm::Error error = builder.reduce(
                    static_cast<tables::ProductionKind>(action->target),
                    production.rhsLength, lookahead.span))
                return error;
            states.pop_back_n(production.rhsLength);
            llvm::Expected<std::size_t> destination = gotoState(
                states.back(), production.lhs);
            if (!destination)
                return destination.takeError();
            states.push_back(*destination);
            action = findAction(states.back(), terminalId);
        }

        if (!action) {
            const lex::TokenKind* tokenKind =
                std::get_if<lex::TokenKind>(&lookahead.data);
            if (tokenKind && *tokenKind == lex::TokenKind::End)
                return llvm::make_error<ParseError>(
                    ParseError::Kind::UnexpectedEndOfInput, lookahead.span);
            else
                return llvm::make_error<ParseError>(
                    ParseError::Kind::UnexpectedToken, lookahead.span);
        }

        if (action->kind == tables::ActionKind::Accept) {
            if (idx + 1 == tokens.size())
                return std::move(builder).finish();
            return llvm::make_error<ParseError>(
                ParseError::Kind::UnexpectedToken, tokens[idx + 1].span);
        }

        builder.shift(lookahead);
        states.push_back(action->target);
    }

    const std::size_t end = tokens.empty() ? 0 : tokens.back().span.end();
    return llvm::make_error<ParseError>(
        ParseError::Kind::UnexpectedEndOfInput, SourceSpan{end, 0});
}

} // namespace cflat::parser
