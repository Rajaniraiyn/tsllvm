#ifndef TSLLVM_DIALECT_DYN_DYNHEAPOPS_TD
#define TSLLVM_DIALECT_DYN_DYNHEAPOPS_TD

def Dyn_HeapRootType : AnyTypeOf<[Dyn_ValueType, Dyn_RefType, LLVM_DefaultPointer]>;

def Dyn_HeapPollOp : Dyn_Op<"heap.poll", [AttrSizedOperandSegments]> {
  let summary = "Collect at a certified safepoint with published live roots";
  let arguments = (ins Optional<Dyn_RefType>:$frame,
                       Variadic<Dyn_HeapRootType>:$roots);
  let assemblyFormat = "(`on` $frame^)? `(` $roots `)` attr-dict `:` type($roots)";
}

def Dyn_HeapRootsPushOp : Dyn_Op<"heap.roots_push"> {
  let summary = "Publish a caller's live roots across a direct call";
  let arguments = (ins Variadic<Dyn_HeapRootType>:$roots);
  let results = (outs LLVM_DefaultPointer:$range);
  let assemblyFormat = "`(` $roots `)` attr-dict `:` type($roots) `->` type($range)";
}

def Dyn_HeapRootsPopOp : Dyn_Op<"heap.roots_pop"> {
  let summary = "Remove the caller's roots after a direct call returns";
  let arguments = (ins LLVM_DefaultPointer:$range);
  let assemblyFormat = "$range attr-dict `:` type($range)";
}

#endif // TSLLVM_DIALECT_DYN_DYNHEAPOPS_TD
