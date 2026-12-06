#pragma once

#include "ast/ast.h"
#include "lexer/lexer.h"
#include "source_span.h"

#include <llvm/ADT/ArrayRef.h>
#include <llvm/Support/Error.h>

#include <system_error>

namespace cflat::parser {

class ParseError : public llvm::ErrorInfo<ParseError> {
public:
    static char ID;

    enum class Kind {
        UnexpectedToken,
        UnexpectedEndOfInput,
    };

    ParseError(Kind kind, SourceSpan span) : kind(kind), span(span) {}

    void log(llvm::raw_ostream& out) const override;
    std::error_code convertToErrorCode() const override;

    const Kind kind;
    const SourceSpan span;
};

/// Builds an AST from a lexer token stream ending in an End token.
[[nodiscard]] llvm::Expected<ast::Program>
parse(llvm::ArrayRef<lex::Token> tokens);

} // namespace cflat::parser
