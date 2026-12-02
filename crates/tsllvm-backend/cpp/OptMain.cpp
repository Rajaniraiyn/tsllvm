// tsllvm-opt: mlir-opt with the tsllvm dialects and passes registered.

#include "tsllvm/InitAll.h"

#include "mlir/Tools/mlir-opt/MlirOptMain.h"

extern "C" int tsllvm_opt_main(int argc, char **argv) {
  tsllvm::registerAllPasses();

  mlir::DialectRegistry registry;
  tsllvm::registerAllDialects(registry);

  return mlir::asMainReturnCode(
      mlir::MlirOptMain(argc, argv, "tsllvm optimizer driver\n", registry));
}
