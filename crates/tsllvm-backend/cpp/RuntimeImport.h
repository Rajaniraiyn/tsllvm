#ifndef TSLLVM_RUNTIME_IMPORT_H
#define TSLLVM_RUNTIME_IMPORT_H

#include "llvm/Support/Error.h"
#include <memory>

namespace llvm {
class Module;
}

namespace tsllvm {

/// Retain runtime call contracts and link bounded definitions for inlining.
/// The native runtime provides symbols for uses that survive optimization.
llvm::Expected<unsigned> importRuntime(llvm::Module &program,
                                       std::unique_ptr<llvm::Module> runtime);
} // namespace tsllvm

#endif
