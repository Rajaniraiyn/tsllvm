#include "tsllvm/Dialect/Dyn/DynOps.h"

#include "mlir/IR/Builders.h"
#include "mlir/IR/OpImplementation.h"

using namespace mlir;
using namespace tsllvm::dyn;

#define GET_OP_CLASSES
#include "tsllvm/Dialect/Dyn/DynOps.cpp.inc"
