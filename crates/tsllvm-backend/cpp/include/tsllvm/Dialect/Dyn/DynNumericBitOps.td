#ifndef TSLLVM_DIALECT_DYN_DYNNUMERICBITOPS_TD
#define TSLLVM_DIALECT_DYN_DYNNUMERICBITOPS_TD

def Dyn_NumberToInt32Op : Dyn_Op<"number_to_int32", [Pure]> {
  let summary = "Truncate a native Number and take its low 32 bits";
  let arguments = (ins F64:$number);
  let results = (outs I32:$result);
  let assemblyFormat = "$number attr-dict";
}

#endif
