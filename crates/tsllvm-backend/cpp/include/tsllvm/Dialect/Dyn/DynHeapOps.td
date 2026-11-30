#ifndef TSLLVM_DIALECT_DYN_DYNHEAPOPS_TD
#define TSLLVM_DIALECT_DYN_DYNHEAPOPS_TD

def Dyn_HeapRootType : AnyTypeOf<[Dyn_ValueType, Dyn_RefType, LLVM_DefaultPointer]>;

def Dyn_HeapPollOp : Dyn_Op<"heap.poll"> {
  let summary = "Collect at a native entry safepoint with published live roots";
  let arguments = (ins Variadic<Dyn_HeapRootType>:$roots);
  let assemblyFormat = "`(` $roots `)` attr-dict `:` type($roots)";
}

#endif // TSLLVM_DIALECT_DYN_DYNHEAPOPS_TD
