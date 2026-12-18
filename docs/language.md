# The C&#9837; language

A program defines exactly one entry point, `int main()` or `int main(void)`.

## Tokens

### Identifiers

Identifiers are case-sensitive. Use ASCII letters, digits, and `_`. The first
character must be a letter or `_`.

### Keywords

`int`, `void`, `if`, `else`, `while`, `return`, and `NULL`.

The [built-in functions](runtime.md#built-in-functions) also reserve their names.

### Decimal literals

Decimal literals range from `0` to `2147483647`. Leading zeros are invalid.

A leading `+` or `-` is a separate unary operator. Write the smallest signed
32-bit integer as `-2147483647 - 1`.

### Whitespace and comments

Whitespace and comments separate tokens. A `//` comment ends at the next
line break or end of file. A `/*` comment ends at the next `*/`.

## Functions and scope

- Every user-defined function returns a signed 32-bit `int`.
- Parameters and locals have type `int` or `int*`. Calls pass arguments by value.
- A function can call itself, earlier functions, and built-ins.
- Parameters and locals share one scope. Their names must be unique within
  the function and may shadow function names.
- A local becomes visible after its initializer.

## Statements

Each function starts with initialized local declarations, if any, and ends
with a single `return` statement whose expression has type `int`.

- Assignment targets must be variables or dereferenced pointers.
- An expression statement discards its result.
- `if`, `else`, and `while` require braces. Their bodies contain only statements.
- Comparisons occur only in `if` and `while` conditions. Both operands must
  have the same type, either `int` or `int*`.

## Expressions and types

Initializers, assignments, and arguments must match their declared types
exactly. Parentheses preserve assignability.

| Expression        | Operands          | Result            |
| ----------------- | ----------------- | ----------------- |
| `NULL`            |                   | `int*`            |
| `+x`, `-x`        | `int`             | `int`             |
| `&x`              | Assignable `int`  | `int*`            |
| `*p`              | `int*`            | Assignable `int`  |
| `a + b`, `a - b`, `a * b`, `a / b`, `a % b` | `int`, `int` | `int` |
| `p + n`, `p - n`  | `int*`, `int`     | `int*`            |
| `n + p`           | `int`, `int*`     | `int*`            |
| `p - q`           | `int*`, `int*`    | `int` distance in elements |
| `f(...)`          | One argument per parameter, in order | Return type of `f` |

Pointer offsets count elements. For example, `*(p + 2)` accesses the third
integer starting at `p`.
See [arithmetic and memory](runtime.md#arithmetic-and-memory).

### Precedence and evaluation order

| Precedence (highest first) | Operators | Associativity |
| --- | --- | --- |
| Primary | Grouping, function calls, literals, variables | |
| Unary | `+`, `-`, `&`, `*` | Right to left |
| Multiplicative | `*`, `/`, `%` | Left to right |
| Additive | `+`, `-` | Left to right |

Operands and arguments evaluate left to right. Assignment evaluates the
destination address before the right-hand side.

## Grammar

The [TableGen grammar](../data/cflat.td) is a context-free grammar (CFG)
parsed with SLR(1). The parser starts at `program` and accepts at end of input.

Quoted symbols are literal tokens. `IDENTIFIER` and `NUMBER` follow the
[identifier](#identifiers) and [decimal literal](#decimal-literals) rules.
`|` separates alternatives and `ε` denotes an empty production.

```bnf
program         ::= functions
functions       ::= function | functions function
function        ::= "int" IDENTIFIER "(" parameters ")"
                    "{" declarations statements "return" expression ";" "}"

parameters      ::= ε | "void" | parameter_list
parameter_list  ::= parameter | parameter_list "," parameter
parameter       ::= type IDENTIFIER
type            ::= "int" | "int" "*"

declarations    ::= ε | declarations declaration
declaration     ::= type IDENTIFIER "=" expression ";"

statements      ::= ε | statements statement
statement       ::= expression "=" expression ";"
                  | expression ";"
                  | "if" "(" condition ")" "{" statements "}" else_clause
                  | "while" "(" condition ")" "{" statements "}"
else_clause     ::= ε | "else" "{" statements "}"
condition       ::= expression comparison expression
comparison      ::= "==" | "!=" | "<" | "<=" | ">" | ">="

expression      ::= expression "+" term | expression "-" term | term
term            ::= term "*" unary | term "/" unary | term "%" unary | unary
unary           ::= "&" unary | "*" unary | "-" unary | "+" unary | primary
primary         ::= NUMBER | "NULL" | IDENTIFIER
                  | IDENTIFIER "(" arguments ")"
                  | "(" expression ")"

arguments       ::= ε | argument_list
argument_list   ::= expression | argument_list "," expression
```
