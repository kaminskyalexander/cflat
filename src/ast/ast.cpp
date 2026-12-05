#include "ast.h"

#include <llvm/ADT/STLExtras.h>
#include <llvm/ADT/SmallVector.h>
#include <llvm/Support/ErrorHandling.h>
#include <llvm/Support/raw_ostream.h>

namespace cflat::ast {

const char* typeName(Type type) {
    switch (type) {
    case Type::Void:                    return "void";
    case Type::Int:                     return "int";
    case Type::IntPtr:                  return "int*";
    }
    llvm_unreachable("unknown AST type");
}

const char* spelling(UnaryOperator op) {
    using enum UnaryOperator;
    switch (op) {
    case AddressOf:                     return "&";
    case Dereference:                   return "*";
    case Negate:                        return "-";
    case Positive:                      return "+";
    }
    llvm_unreachable("unknown unary operator");
}

const char* spelling(BinaryOperator op) {
    using enum BinaryOperator;
    switch (op) {
    case Add:                           return "+";
    case Subtract:                      return "-";
    case Multiply:                      return "*";
    case Divide:                        return "/";
    case Remainder:                     return "%";
    }
    llvm_unreachable("unknown binary operator");
}

const char* spelling(Comparison op) {
    using enum Comparison;
    switch (op) {
    case Equal:                         return "==";
    case NotEqual:                      return "!=";
    case Less:                          return "<";
    case LessEqual:                     return "<=";
    case Greater:                       return ">";
    case GreaterEqual:                  return ">=";
    }
    llvm_unreachable("unknown comparison operator");
}

llvm::Error visitPostOrder(
    const Program& program, ExprId root,
    llvm::function_ref<llvm::Error(ExprId, const Expr&)> visit) {
    struct Visit {
        ExprId id;
        bool expanded = false;
    };
    llvm::SmallVector<Visit, 32> pending{{root}};

    // Schedules operands right-to-left so the stack visits them left-to-right.
    const auto pushOperands = llvm::makeVisitor(
        [](const Number&) {},
        [](const Null&) {},
        [](const Variable&) {},
        [&](const Call& call) {
            for (ExprId arg : llvm::reverse(call.arguments))
                pending.push_back({arg});
        },
        [&](const Unary& unary) {
            pending.push_back({unary.operand});
        },
        [&](const Binary& binary) {
            pending.push_back({binary.rhs});
            pending.push_back({binary.lhs});
        });

    while (!pending.empty()) {
        const ExprId id = pending.back().id;
        const Expr& expr = program.expressions[id.idx];

        // First pass: schedule operands without popping the parent.
        if (!pending.back().expanded) {
            pending.back().expanded = true;
            std::visit(pushOperands, expr.data);
            continue;
        }

        // Second pass: visit the parent once all operands are processed.
        if (llvm::Error err = visit(id, expr))
            return err;
        pending.pop_back();
    }
    return llvm::Error::success();
}

namespace {

const char* name(UnaryOperator op) {
    switch (op) {
    case UnaryOperator::AddressOf:      return "AddressOf";
    case UnaryOperator::Dereference:    return "Dereference";
    case UnaryOperator::Negate:         return "Negate";
    case UnaryOperator::Positive:       return "Positive";
    }
    llvm_unreachable("unknown unary operator");
}

const char* name(BinaryOperator op) {
    switch (op) {
    case BinaryOperator::Add:           return "Add";
    case BinaryOperator::Subtract:      return "Subtract";
    case BinaryOperator::Multiply:      return "Multiply";
    case BinaryOperator::Divide:        return "Divide";
    case BinaryOperator::Remainder:     return "Remainder";
    }
    llvm_unreachable("unknown binary operator");
}

const char* name(Comparison op) {
    switch (op) {
    case Comparison::Equal:             return "Equal";
    case Comparison::NotEqual:          return "NotEqual";
    case Comparison::Less:              return "Less";
    case Comparison::LessEqual:         return "LessEqual";
    case Comparison::Greater:           return "Greater";
    case Comparison::GreaterEqual:      return "GreaterEqual";
    }
    llvm_unreachable("unknown comparison operator");
}

// Traverses iteratively so that deeply nested inputs
// do not exhaust the call stack.
class Dumper {
    struct LabeledBlock {
        const char* label;
        const Block& body;
    };

    struct Entry {
        std::variant<ExprId, StmtId, LabeledBlock> node;
        unsigned int indent;
    };

    const Program& program;
    llvm::raw_ostream& out;
    llvm::SmallVector<Entry, 16> pending;
    unsigned int indent = 0;

    void pushBlock(const Block& body, unsigned depth) {
        for (StmtId id : llvm::reverse(body))
            pending.push_back({id, depth});
    }

    void drain() {
        while (!pending.empty()) {
            const Entry entry = pending.pop_back_val();
            out.indent(entry.indent);
            indent = entry.indent + 2;
            std::visit(*this, entry.node);
        }
    }

    void dumpCondition(const Condition& condition) {
        out.indent(indent) << name(condition.op) << '\n';
        pending.push_back({condition.rhs, indent + 2});
        pending.push_back({condition.lhs, indent + 2});
    }

public:
    Dumper(const Program& program, llvm::raw_ostream& out)
        : program(program), out(out) {}

    void dumpFunction(const Function& function) {
        out << "  Function " << function.name.spelling << '\n';
        for (const Parameter& param : function.parameters)
            out << "    Parameter " << typeName(param.type) << ' '
                << param.name.spelling << '\n';
        for (const Decl& decl : function.declarations) {
            out << "    Decl " << typeName(decl.type) << ' '
                << decl.name.spelling << '\n';
            pending.push_back({decl.initializer, 6});
            drain();
        }
        pushBlock(function.body, 4);
        drain();
        out << "    Return\n";
        pending.push_back({function.returnExpr, 6});
        drain();
    }

    void operator()(ExprId id) {
        std::visit(*this, program.expressions[id.idx].data);
    }

    void operator()(StmtId id) {
        std::visit(*this, program.statements[id.idx].data);
    }

    void operator()(LabeledBlock block) {
        out << block.label << '\n';
        pushBlock(block.body, indent);
    }

    void operator()(const Assignment& assignment) {
        out << "Assignment\n";
        pending.push_back({assignment.value, indent});
        pending.push_back({assignment.target, indent});
    }

    void operator()(ExprStmt stmt) {
        out << "ExprStmt\n";
        pending.push_back({stmt.expression, indent});
    }

    void operator()(const IfStmt& stmt) {
        out << "IfStmt\n";
        if (stmt.elseBody)
            pending.push_back({LabeledBlock{"Else", *stmt.elseBody}, indent});
        pending.push_back({LabeledBlock{"Then", stmt.thenBody}, indent});
        dumpCondition(stmt.condition);
    }

    void operator()(const WhileStmt& stmt) {
        out << "WhileStmt\n";
        pending.push_back({LabeledBlock{"Body", stmt.body}, indent});
        dumpCondition(stmt.condition);
    }

    void operator()(Number number) { out << "Number " << number.value << '\n'; }
    void operator()(Null) { out << "Null\n"; }

    void operator()(const Variable& variable) {
        out << "Variable " << variable.name.spelling << '\n';
    }

    void operator()(const Call& call) {
        out << "Call " << call.callee.spelling << '\n';
        for (ExprId argument : llvm::reverse(call.arguments))
            pending.push_back({argument, indent});
    }

    void operator()(Unary unary) {
        out << name(unary.op) << '\n';
        pending.push_back({unary.operand, indent});
    }

    void operator()(Binary binary) {
        out << name(binary.op) << '\n';
        pending.push_back({binary.rhs, indent});
        pending.push_back({binary.lhs, indent});
    }
};

} // namespace

void dump(const Program& program, llvm::raw_ostream& out) {
    out << "Program\n";
    Dumper dumper(program, out);
    for (const Function& function : program.functions)
        dumper.dumpFunction(function);
}

} // namespace cflat::ast
