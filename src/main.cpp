#include "ast/ast.h"
#include "codegen/ir/emit.h"
#include "codegen/mir/emit.h"
#include "lexer/lexer.h"
#include "parser/parser.h"
#include "sema/sema.h"
#include "source_span.h"

#include <llvm/ADT/StringRef.h>
#include <llvm/Support/CommandLine.h>
#include <llvm/Support/Error.h>
#include <llvm/Support/MemoryBuffer.h>
#include <llvm/Support/SourceMgr.h>
#include <llvm/Support/WithColor.h>
#include <llvm/Support/raw_ostream.h>

#include <string>
#include <utility>
#include <vector>

namespace {

void printSourceError(const llvm::SourceMgr& sources, llvm::StringRef input,
                      cflat::SourceSpan span, llvm::StringRef message) {
    const auto begin = llvm::SMLoc::getFromPointer(input.data() + span.begin);
    const auto end = llvm::SMLoc::getFromPointer(input.data() + span.end());
    sources.PrintMessage(begin, llvm::SourceMgr::DK_Error, message,
                         {{begin, end}});
}

} // namespace

int main(int argc, char* argv[]) {
    llvm::cl::OptionCategory options("cflat options");
    llvm::cl::opt<std::string> sourcePath(
        llvm::cl::Positional,
        llvm::cl::Required,
        llvm::cl::desc("<source-file>"),
        llvm::cl::cat(options));
    llvm::cl::opt<bool> dumpTokens(
        "dump-tokens", llvm::cl::desc("Print lexer tokens"),
        llvm::cl::cat(options));
    llvm::cl::opt<bool> dumpAST(
        "dump-ast", llvm::cl::desc("Print the AST"),
        llvm::cl::cat(options));
    llvm::cl::opt<bool> dumpCheckedAST(
        "dump-checked-ast", llvm::cl::desc("Print the AST after type checking"),
        llvm::cl::cat(options));
    llvm::cl::opt<bool> emitMIR(
        "emit-mir", llvm::cl::desc("Print selected x86-64 Machine IR"),
        llvm::cl::cat(options));
    llvm::cl::opt<bool> optimizeMIR(
        "O", llvm::cl::desc("Optimize selected Machine IR (requires --emit-mir)"),
        llvm::cl::cat(options));
    llvm::cl::opt<bool> checkOnly(
        "check", llvm::cl::desc("Stop after semantic analysis"),
        llvm::cl::cat(options));
    llvm::cl::HideUnrelatedOptions(options);
    llvm::cl::ParseCommandLineOptions(argc, argv, "C Flat compiler\n");

    const std::string& path = sourcePath.getValue();
    if (optimizeMIR && !emitMIR) {
        llvm::WithColor::error() << "-O requires --emit-mir\n";
        return 1;
    }
    if (emitMIR && (dumpTokens || dumpAST || dumpCheckedAST || checkOnly)) {
        llvm::WithColor::error()
            << "--emit-mir cannot be combined with dump options or --check\n";
        return 1;
    }
    auto source = llvm::MemoryBuffer::getFile(path);
    if (!source) {
        llvm::WithColor::error()
            << path << ": " << source.getError().message() << '\n';
        return 1;
    }

    const auto input = (*source)->getBuffer();
    llvm::SourceMgr sources;
    sources.AddNewSourceBuffer(std::move(*source), llvm::SMLoc());

    // Scan
    llvm::Expected<std::vector<cflat::lex::Token>> tokens =
        cflat::lex::scan(input);
    if (!tokens) {
        llvm::handleAllErrors(
            tokens.takeError(), [&](const cflat::lex::LexError& error) {
                printSourceError(sources, input, error.span, error.message());
            });
        return 1;
    }
    if (dumpTokens) {
        cflat::lex::dumpTokens(*tokens, llvm::outs());
        if (!dumpAST && !dumpCheckedAST)
            return 0;
    }

    // Parse
    llvm::Expected<cflat::ast::Program> program = cflat::parser::parse(*tokens);
    if (!program) {
        llvm::Error remaining = llvm::handleErrors(
            program.takeError(), [&](const cflat::parser::ParseError& error) {
                printSourceError(sources, input, error.span, error.message());
            });
        llvm::logAllUnhandledErrors(
            std::move(remaining), llvm::errs(), "cflat: ");
        return 1;
    }
    if (dumpAST) {
        cflat::ast::dump(*program, llvm::outs());
        if (!dumpCheckedAST)
            return 0;
    }

    // Semantic analysis
    llvm::Expected<cflat::sema::Analysis> analysis =
        cflat::sema::analyze(*program);
    if (!analysis) {
        llvm::handleAllErrors(
            analysis.takeError(), [&](const cflat::sema::SemaError& error) {
                printSourceError(sources, input, error.span, error.message());
            });
        return 1;
    }

    if (dumpCheckedAST) {
        cflat::ast::dump(*program, llvm::outs());
        return 0;
    }
    if (checkOnly)
        return 0;

    // Code generation
    llvm::ExitOnError exitOnError("cflat: ");
    if (emitMIR)
        exitOnError(cflat::codegen::mir::emit(
            *program, *analysis, optimizeMIR, llvm::outs()));
    else
        exitOnError(cflat::codegen::ir::emit(
            *program, *analysis, llvm::outs()));
}
