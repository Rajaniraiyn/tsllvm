// Lowering of values, operators, exceptions, console output and intrinsics.

#include "LoweringRuntime.h"

#include "tsllvm/Dialect/Dyn/PrimitiveConstant.h"
#include "tsllvm_builtin_module_ids.h"
#include "tsllvm_intrinsic_ids.h"
#include "tsllvm_source_records.h"

#include "mlir/Dialect/ControlFlow/IR/ControlFlowOps.h"
#include "mlir/IR/Matchers.h"

namespace tsllvm::lowering {

#include "PrivateSlotTbaa.inc"
#include "ScalarLowering.inc"

#include "BigIntLowering.inc"
#include "BinaryOperatorLowering.inc"
#include "ConsoleLowering.inc"
#include "ExceptionLowering.inc"
#include "GuardLowering.inc"
#include "MathLowering.inc"
#include "ThrowSiteLowering.inc"
#include "ValueLowering.inc"

#include "IntrinsicLowering.inc"

} // namespace tsllvm::lowering
