#pragma once

namespace llvm {
class RecordKeeper;
class raw_ostream;
} // namespace llvm

namespace cflat::tblgen {

bool emitX86(llvm::raw_ostream& output, const llvm::RecordKeeper& records);

} // namespace cflat::tblgen
