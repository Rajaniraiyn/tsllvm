#ifndef TSLLVM_DIALECT_DYN_TRANSFORMS_PASSES_H
#define TSLLVM_DIALECT_DYN_TRANSFORMS_PASSES_H

#include "mlir/IR/BuiltinOps.h"
#include "mlir/Pass/Pass.h"

namespace tsllvm {

#define GEN_PASS_DECL
#include "tsllvm/Dialect/Dyn/Transforms/Passes.h.inc"

#define GEN_PASS_REGISTRATION
#include "tsllvm/Dialect/Dyn/Transforms/Passes.h.inc"

} // namespace tsllvm

#endif // TSLLVM_DIALECT_DYN_TRANSFORMS_PASSES_H
