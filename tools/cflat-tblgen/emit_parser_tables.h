#pragma once

#include "slr1.h"

namespace llvm {
class RecordKeeper;
class raw_ostream;
}

namespace cflat::tblgen {

void emitParserTables(
    llvm::raw_ostream& output,
    const llvm::RecordKeeper& records,
    llvm::ArrayRef<Production> productions,
    llvm::ArrayRef<SLR1TableRow> tables);

} // namespace cflat::tblgen
