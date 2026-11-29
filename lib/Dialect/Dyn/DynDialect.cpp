#include "tsllvm/Dialect/Dyn/DynDialect.h"
#include "tsllvm/Dialect/Dyn/DynOps.h"
#include "tsllvm/Dialect/Dyn/DynTypes.h"

#include "mlir/IR/Builders.h"
#include "mlir/IR/DialectImplementation.h"
#include "llvm/ADT/TypeSwitch.h"

using namespace mlir;
using namespace tsllvm::dyn;

#include "tsllvm/Dialect/Dyn/DynOpsDialect.cpp.inc"

#define GET_TYPEDEF_CLASSES
#include "tsllvm/Dialect/Dyn/DynOpsTypes.cpp.inc"

void DynDialect::initialize() {
  addOperations<
#define GET_OP_LIST
#include "tsllvm/Dialect/Dyn/DynOps.cpp.inc"
      >();
  addTypes<
#define GET_TYPEDEF_LIST
#include "tsllvm/Dialect/Dyn/DynOpsTypes.cpp.inc"
      >();
}
