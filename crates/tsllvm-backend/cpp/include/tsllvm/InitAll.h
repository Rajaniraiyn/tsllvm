#ifndef TSLLVM_INITALL_H
#define TSLLVM_INITALL_H

#include "tsllvm/Conversion/Passes.h"
#include "tsllvm/Dialect/Dyn/DynDialect.h"
#include "tsllvm/Dialect/Dyn/Transforms/Passes.h"

#include "mlir/Dialect/Arith/IR/Arith.h"
#include "mlir/Dialect/ControlFlow/IR/ControlFlow.h"
#include "mlir/Dialect/Func/Extensions/InlinerExtension.h"
#include "mlir/Dialect/Func/IR/FuncOps.h"
#include "mlir/Dialect/LLVMIR/LLVMDialect.h"
#include "mlir/IR/DialectRegistry.h"
#include "mlir/Transforms/Passes.h"

namespace tsllvm {

// The dialects a tsllvm module may contain before LLVM translation.
inline void registerAllDialects(mlir::DialectRegistry &registry) {
  registry.insert<dyn::DynDialect, mlir::arith::ArithDialect,
                  mlir::cf::ControlFlowDialect, mlir::func::FuncDialect,
                  mlir::LLVM::LLVMDialect>();
  mlir::func::registerInlinerExtension(registry);
}

// The passes a textual pipeline (--pipeline, tsllvm-opt) may name.
inline void registerAllPasses() {
  mlir::registerTransformsPasses();
  registerDynTransformsPasses();
  registerConversionPasses();
}

} // namespace tsllvm

#endif // TSLLVM_INITALL_H
