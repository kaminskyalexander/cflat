#pragma once

#include "ast/ast.h"

#include <llvm/Support/Error.h>

#include <cstddef>
#include <string>
#include <utility>
#include <variant>
#include <vector>

namespace cflat::sema {

enum class Builtin { Alloc, Free, GetChar, PutChar, PrintLn };

/// Parameters and locals are indexed within the enclosing function.
struct ParameterId {
    std::size_t idx;
};

struct LocalId {
    std::size_t idx;
};

/// Index into Program::functions.
struct FunctionId {
    std::size_t idx;
};

using Binding = std::variant<
    std::monostate, ParameterId, LocalId, FunctionId, Builtin>;

struct ExprInfo {
    ast::Type type;
    bool assignable = false;
    Binding binding = {};
};

struct Analysis {
    /// Indexed by ExprId, in parallel with Program::expressions.
    std::vector<ExprInfo> expressions;
    FunctionId entry;
};

class SemaError : public llvm::ErrorInfo<SemaError> {
public:
    static char ID;

    SemaError(SourceSpan span, std::string message)
        : span(span), diagnostic(std::move(message)) {}

    void log(llvm::raw_ostream& out) const override;
    std::error_code convertToErrorCode() const override;

    const SourceSpan span;

private:
    std::string diagnostic;
};

/// Resolve names and type-check a complete translation unit.
[[nodiscard]] llvm::Expected<Analysis> analyze(const ast::Program& program);

} // namespace cflat::sema
