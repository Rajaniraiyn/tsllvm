#ifndef TSLLVM_CONVERSION_PASSES_H
#define TSLLVM_CONVERSION_PASSES_H

#include "mlir/Dialect/LLVMIR/LLVMDialect.h"
#include "mlir/IR/BuiltinOps.h"
#include "mlir/Pass/Pass.h"

namespace tsllvm {

// Boxed value layout of runtime/tsllvm_value.h.
enum class ValueEncoding { NanBox, Jsc };

#define GEN_PASS_DECL
#include "tsllvm/Conversion/Passes.h.inc"

#define GEN_PASS_REGISTRATION
#include "tsllvm/Conversion/Passes.h.inc"

} // namespace tsllvm

#endif // TSLLVM_CONVERSION_PASSES_H
