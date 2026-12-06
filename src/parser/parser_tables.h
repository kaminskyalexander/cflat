#pragma once

#include <array>
#include <cstddef>
#include <string_view>

namespace cflat::parser::tables {

enum class ActionKind { Shift, Reduce, Accept };

struct Action {
    std::size_t terminal;
    ActionKind kind;
    std::size_t target; ///< State for Shift, production for Reduce.
};

struct Goto {
    std::size_t nonterminal;
    std::size_t destination;
};

struct Production {
    std::string_view name;
    std::size_t lhs;
    std::size_t rhsLength;
};

struct StateRow {
    std::size_t actionOffset;
    std::size_t actionCount;
    std::size_t gotoOffset;
    std::size_t gotoCount;
};

/// Production names in table order.
enum class ProductionKind : std::size_t {
#define GET_PRODUCTION_KINDS
#include "parser_tables.generated.inc"
};

#define GET_PARSER_TABLES
#include "parser_tables.generated.inc"

} // namespace cflat::parser::tables
