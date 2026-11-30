#ifndef TSLLVM_DIALECT_DYN_DYNSCALAROPS_TD
#define TSLLVM_DIALECT_DYN_DYNSCALAROPS_TD

// Introduced by representation selection. The unbox requires a semantic
// proof of the corresponding JS type on the path that executes it.
def Dyn_UnboxScalarOp : Dyn_Op<"unbox_scalar", [Pure]> {
  let arguments = (ins Dyn_ValueType:$value);
  let results = (outs AnyTypeOf<[I1, F64]>:$result);
  let assemblyFormat = "$value attr-dict `:` type($result)";
}

def Dyn_BoxScalarOp : Dyn_Op<"box_scalar", [Pure]> {
  let arguments = (ins AnyTypeOf<[I1, F64]>:$value, UnitAttr:$non_nan);
  let results = (outs Dyn_ValueType:$result);
  let assemblyFormat = "$value attr-dict `:` type($value)";
}

#endif // TSLLVM_DIALECT_DYN_DYNSCALAROPS_TD
