// Lowering of objects, classes, closures, calls and bindings.

#include "LoweringRuntime.h"

#include "mlir/Dialect/ControlFlow/IR/ControlFlowOps.h"
#include "mlir/Dialect/Func/IR/FuncOps.h"
#include "llvm/TargetParser/Host.h"
#include "llvm/TargetParser/Triple.h"

namespace tsllvm::lowering {

#include "ClosureLowering.inc"

#include "ArrayLowering.inc"
#include "BinaryLowering.inc"
#include "BindingLowering.inc"
#include "ClassLowering.inc"
#include "CommonJSLowering.inc"
#include "FfiLowering.inc"
#include "NativeStorageLowering.inc"
#include "ObjectLowering.inc"
#include "RegExpLowering.inc"
#include "StableOwnData.inc"

} // namespace tsllvm::lowering
