#ifndef TSLLVM_DIALECT_DYN_DYNGUARDOPS_TD
#define TSLLVM_DIALECT_DYN_DYNGUARDOPS_TD

def Dyn_NumberPairOp : Dyn_Op<"number_pair", [Pure]> {
  let summary = "Test whether both boxed inputs are numbers";
  let arguments = (ins Dyn_ValueType:$lhs, Dyn_ValueType:$rhs);
  let results = (outs I1:$result);
  let assemblyFormat = "$lhs `,` $rhs attr-dict";
}

def Dyn_NumberSubOp : Dyn_Op<"number_sub", [Pure]> {
  let summary = "Subtract two proven boxed numbers without coercion";
  let arguments = (ins Dyn_ValueType:$lhs, Dyn_ValueType:$rhs);
  let results = (outs Dyn_ValueType:$result);
  let assemblyFormat = "$lhs `,` $rhs attr-dict";
  let hasFolder = 1;
}

#endif // TSLLVM_DIALECT_DYN_DYNGUARDOPS_TD
