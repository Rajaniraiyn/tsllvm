#ifndef TSLLVM_RUNTIME_IMPORT_H
#define TSLLVM_RUNTIME_IMPORT_H

#include "llvm/Support/Error.h"
#include <memory>

namespace llvm {
class Module;
}

namespace tsllvm {

/// Link definitions for inlining only. The native runtime provides symbols
/// for calls and address uses that survive optimization.
llvm::Expected<unsigned> importRuntime(llvm::Module &program,
                                       std::unique_ptr<llvm::Module> runtime);
} // namespace tsllvm

#endif
