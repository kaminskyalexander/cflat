#pragma once

#include "source_span.h"

#include <llvm/ADT/ArrayRef.h>
#include <llvm/ADT/StringRef.h>
#include <llvm/Support/Error.h>

#include <cstdint>
#include <system_error>
#include <variant>
#include <vector>

namespace llvm {
class raw_ostream;
}

namespace cflat::lex {

enum class TokenKind {
#define GET_TOKEN_KINDS
#include "token_kinds.generated.inc"
};

struct Identifier {
    llvm::StringRef spelling;
    friend bool operator==(Identifier, Identifier) = default;
};

struct Number {
    std::int32_t value;
    friend constexpr bool operator==(Number, Number) = default;
};

using TokenData = std::variant<TokenKind, Identifier, Number>;

struct Token {
    TokenData data;
    SourceSpan span;
};

class LexError : public llvm::ErrorInfo<LexError> {
public:
    static char ID;

    enum class Kind {
        LeadingZero,
        IntegerOutOfRange,
        UnterminatedBlockComment,
        UnexpectedCharacter,
    };

    LexError(Kind kind, SourceSpan span) : kind(kind), span(span) {}

    void log(llvm::raw_ostream& out) const override;
    std::error_code convertToErrorCode() const override;

    const Kind kind;
    const SourceSpan span;
};

/// Names used in `.tokens` files.
/// @{
[[nodiscard]] llvm::StringRef tokenKindName(TokenKind kind);
[[nodiscard]] llvm::StringRef tokenName(const TokenData& token);
/// @}

[[nodiscard]] llvm::Expected<std::vector<Token>> scan(llvm::StringRef source);

/// Write tokens in `.tokens` format, one per line.
void dumpTokens(llvm::ArrayRef<Token> tokens, llvm::raw_ostream& out);

} // namespace cflat::lex
