#ifndef TSLLVM_DIALECT_DYN_BIGINTOPS_TD
#define TSLLVM_DIALECT_DYN_BIGINTOPS_TD

def Dyn_BigIntOp : Dyn_Op<"bigint"> {
  let summary = "An exact BigInt literal in decimal notation";
  let arguments = (ins StrAttr:$value);
  let results = (outs Dyn_ValueType:$result);
  let assemblyFormat = "$value attr-dict";
}

#endif // TSLLVM_DIALECT_DYN_BIGINTOPS_TD
