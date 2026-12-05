#include "lexer/lexer.h"

#include <benchmark/benchmark.h>
#include <llvm/ADT/StringRef.h>
#include <llvm/Support/Error.h>
#include <llvm/Support/MemoryBuffer.h>

#include <cstdint>
#include <string>

namespace {

using cflat::lex::Token;

void scanSource(benchmark::State& state, llvm::StringRef sourceFile) {
    const std::string path = CFLAT_LEXER_INPUTS "/" + sourceFile.str();
    const auto input = llvm::MemoryBuffer::getFile(path);
    if (!input) {
        state.SkipWithError(path + ": " + input.getError().message());
        return;
    }

    const llvm::StringRef source = (*input)->getBuffer();
    for (auto _ : state) {
        llvm::Expected<std::vector<Token>> tokens = cflat::lex::scan(source);
        if (!tokens) {
            state.SkipWithError(llvm::toString(tokens.takeError()));
            return;
        }
        benchmark::DoNotOptimize(*tokens);
    }
    state.SetBytesProcessed(
        state.iterations() * std::int64_t(source.size()));
}

BENCHMARK_CAPTURE(scanSource, practice, "practice.cf");
BENCHMARK_CAPTURE(scanSource, radix, "radix.cf");
BENCHMARK_CAPTURE(scanSource, radix_minspace, "radix_minspace.cf");

} // namespace
