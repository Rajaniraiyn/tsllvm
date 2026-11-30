#ifndef TSLLVM_DIALECT_DYN_DYNSCALAROPS_TD
#define TSLLVM_DIALECT_DYN_DYNSCALAROPS_TD

include "mlir/Dialect/LLVMIR/LLVMOpBase.td"

def Dyn_ScalarType : AnyTypeOf<[I1, I32, F64, LLVM_DefaultPointer]>;

// Introduced by representation selection. The unbox requires a semantic
// proof of the corresponding JS type on the path that executes it.
def Dyn_UnboxScalarOp : Dyn_Op<"unbox_scalar", [Pure]> {
  let arguments = (ins Dyn_ValueType:$value);
  let results = (outs Dyn_ScalarType:$result);
  let assemblyFormat = "$value attr-dict `:` type($result)";
}

def Dyn_BoxScalarOp : Dyn_Op<"box_scalar", [Pure]> {
  let arguments = (ins Dyn_ScalarType:$value, UnitAttr:$non_nan);
  let results = (outs Dyn_ValueType:$result);
  let assemblyFormat = "$value attr-dict `:` type($value)";
}

def Dyn_StringRefLiteralOp : Dyn_Op<"string_ref.literal"> {
  let arguments = (ins StrAttr:$value);
  let results = (outs LLVM_DefaultPointer:$result);
  let assemblyFormat = "$value attr-dict";
}

def Dyn_StringRefTruthyOp : Dyn_Op<"string_ref.truthy", [MemoryEffects<[MemRead]>]> {
  let arguments = (ins LLVM_DefaultPointer:$value);
  let results = (outs I1:$result);
  let assemblyFormat = "$value attr-dict";
}

def Dyn_StringRefEqualOp : Dyn_Op<"string_ref.equal", [MemoryEffects<[MemRead]>]> {
  let arguments = (ins LLVM_DefaultPointer:$lhs, LLVM_DefaultPointer:$rhs);
  let results = (outs I1:$result);
  let assemblyFormat = "$lhs `,` $rhs attr-dict";
}

#endif // TSLLVM_DIALECT_DYN_DYNSCALAROPS_TD
