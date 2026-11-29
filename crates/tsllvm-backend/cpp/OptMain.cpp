// tsllvm-opt: mlir-opt with the tsllvm dialects and passes registered.

#include "mlir/Dialect/Arith/IR/Arith.h"
#include "mlir/Dialect/ControlFlow/IR/ControlFlow.h"
#include "mlir/Dialect/Func/IR/FuncOps.h"
#include "mlir/Dialect/LLVMIR/LLVMDialect.h"
#include "mlir/IR/DialectRegistry.h"
#include "mlir/Tools/mlir-opt/MlirOptMain.h"
#include "mlir/Transforms/Passes.h"

#include "tsllvm/Conversion/Passes.h"
#include "tsllvm/Dialect/Dyn/DynDialect.h"

extern "C" int tsllvm_opt_main(int argc, char **argv) {
  mlir::registerTransformsPasses();
  tsllvm::registerConversionPasses();

  mlir::DialectRegistry registry;
  registry.insert<tsllvm::dyn::DynDialect, mlir::arith::ArithDialect,
                  mlir::cf::ControlFlowDialect, mlir::func::FuncDialect,
                  mlir::LLVM::LLVMDialect>();

  return mlir::asMainReturnCode(
      mlir::MlirOptMain(argc, argv, "tsllvm optimizer driver\n", registry));
}
