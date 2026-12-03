// Lowering of suspension, async functions, modules and the process.

#include "LoweringRuntime.h"

#include "tsllvm_heap_roots.h"
#include "tsllvm_source_records.h"

namespace tsllvm::lowering {

#include "FrameLayoutLowering.inc"

#include "AsyncLowering.inc"
#include "DisposalLowering.inc"
#include "HeapSafepoints.inc"
#include "IteratorLowering.inc"
#include "ModuleEvaluationLowering.inc"
#include "ProcessLowering.inc"
#include "StackLowering.inc"
#include "SuspensionLowering.inc"
#include "Test262Lowering.inc"

} // namespace tsllvm::lowering
