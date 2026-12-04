#ifndef TSLLVM_DIALECT_DYN_TRANSFORMS_PASSES_TD
#define TSLLVM_DIALECT_DYN_TRANSFORMS_PASSES_TD

include "mlir/Pass/PassBase.td"

def LocalizeEntrySlots : Pass<"tsllvm-localize-entry-slots", "::mlir::ModuleOp"> {
  let summary = "Make private lexical bindings promotable in the process entry";
}

def SplitSuspensions : Pass<"tsllvm-split-suspensions", "::mlir::ModuleOp"> {
  let summary = "Split dyn suspensions into native resume functions and frame layouts";
  let dependentDialects = ["::mlir::arith::ArithDialect", "::mlir::cf::ControlFlowDialect",
                           "::mlir::func::FuncDialect"];
}

def InsertStackGuards : Pass<"tsllvm-insert-stack-guards", "::mlir::ModuleOp"> {
  let summary = "Check the native stack limit on entry to reentrant functions";
  let dependentDialects = ["::mlir::cf::ControlFlowDialect"];
}

#endif // TSLLVM_DIALECT_DYN_TRANSFORMS_PASSES_TD
