#ifndef TSLLVM_CONVERSION_PASSES_H
#define TSLLVM_CONVERSION_PASSES_H

#include "mlir/Dialect/LLVMIR/LLVMDialect.h"
#include "mlir/IR/BuiltinOps.h"
#include "mlir/Pass/Pass.h"

namespace tsllvm {

#define GEN_PASS_DECL
#include "tsllvm/Conversion/Passes.h.inc"

std::unique_ptr<mlir::Pass> createDynToLLVM(bool useJscEncoding);

#define GEN_PASS_REGISTRATION
#include "tsllvm/Conversion/Passes.h.inc"

} // namespace tsllvm

#endif // TSLLVM_CONVERSION_PASSES_H
