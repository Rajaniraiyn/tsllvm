#ifndef TSLLVM_CONVERSION_PASSES_TD
#define TSLLVM_CONVERSION_PASSES_TD

include "mlir/Pass/PassBase.td"

def LocalizeEntrySlots : Pass<"tsllvm-localize-entry-slots", "::mlir::ModuleOp"> {
  let summary = "Make private lexical bindings promotable in the process entry";
}

def SplitSuspensions : Pass<"tsllvm-split-suspensions", "::mlir::ModuleOp"> {
  let summary = "Split dyn suspensions into native resume functions and frame layouts";
  let dependentDialects = ["::mlir::arith::ArithDialect", "::mlir::cf::ControlFlowDialect",
                           "::mlir::func::FuncDialect"];
}

def DynToLLVM : Pass<"tsllvm-lower-to-llvm", "::mlir::ModuleOp"> {
  let summary = "Lower dyn, func, cf and arith to the LLVM dialect";
  let description = [{
    Boxed values become `i64` in the tagged encoding of runtime/core/tsllvm_rt.h.
    Operators become calls into the runtime, which is linked as LLVM bitcode,
    so LTO inlines the fast paths.
  }];
  let options = [
    Option<"valueEncoding", "value-encoding", "::tsllvm::ValueEncoding",
           "::tsllvm::ValueEncoding::NanBox", "Boxed value layout",
           [{::llvm::cl::values(
             clEnumValN(::tsllvm::ValueEncoding::NanBox, "nanbox",
                        "NaN-boxed doubles"),
             clEnumValN(::tsllvm::ValueEncoding::Jsc, "jsc",
                        "JavaScriptCore-style offset doubles"))}]>,
    Option<"useSlotFacts", "slot-facts", "bool", "true",
           "Use SSA facts from promoted binding slots">,
    Option<"closedCallFacts", "closed-call-facts", "bool", "true",
           "Propagate value facts from complete sets of native callers">,
    Option<"nativeCallContracts", "native-call-contracts", "bool", "true",
           "Export native argument and result proofs as LLVM ABI attributes">,
    Option<"exceptionBranchWeights", "exception-branch-weights", "bool", "true",
           "Weight explicit exception edges as unlikely">,
    Option<"inlineArgumentLoads", "inline-argument-loads", "bool", "true",
           "Lower native call argument reads directly">,
    Option<"inlineInvoke", "inline-invoke", "bool", "true",
           "Inline callable dispatch at generic invoke sites">,
    Option<"directClosureCalls", "direct-closure-calls", "bool", "true",
           "Use the proved native entry of an ordinary closure">,
    Option<"wideBitwise", "wide-bitwise", "bool", "true",
           "Use a single checked conversion for Number bitwise operands">,
    Option<"nativeWordReuse", "native-word-reuse", "bool", "true",
           "Keep exact int32 joins and reuse already available bitwise words">,
    Option<"literalPropertyCache", "literal-property-cache", "bool", "true",
           "Use private access plans for constant property names">,
    Option<"nativeIndexedAccess", "native-indexed-access", "bool", "true",
           "Use native i32 indices when property keys have an exact range">,
    Option<"privateObjectFields", "private-object-fields", "bool", "true",
           "Replace private own data fields with promotable binding slots">,
    Option<"privatePackedArrays", "private-packed-arrays", "bool", "true",
           "Keep private packed int32 array literals in native stack storage">,
    Option<"foldConsole", "fold-console", "bool", "true",
           "Preformat constant console lines">,
    Option<"guardArrayMethods", "guard-array-methods", "bool", "true",
           "Use guarded native Array method calls">,
    Option<"coldPathWeights", "cold-path-weights", "bool", "true",
           "Weight guard misses and heap collection edges">,
    Option<"stableOwnData", "stable-own-data", "bool", "true",
           "Reuse proven stable own-data property reads">,
    Option<"forceIntrinsicMiss", "force-intrinsic-miss", "bool", "false",
           "Take the generic path at guarded native call sites">
  ];
  let dependentDialects = ["::mlir::LLVM::LLVMDialect", "::mlir::arith::ArithDialect",
                           "::mlir::cf::ControlFlowDialect", "::mlir::func::FuncDialect"];
}

#endif // TSLLVM_CONVERSION_PASSES_TD
