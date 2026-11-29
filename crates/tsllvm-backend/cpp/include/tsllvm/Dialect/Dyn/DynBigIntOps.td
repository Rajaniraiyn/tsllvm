#ifndef TSLLVM_DIALECT_DYN_BIGINTOPS_TD
#define TSLLVM_DIALECT_DYN_BIGINTOPS_TD

def Dyn_BigIntOp : Dyn_Op<"bigint"> {
  let summary = "An exact BigInt literal in decimal notation";
  let arguments = (ins StrAttr:$value);
  let results = (outs Dyn_ValueType:$result);
  let assemblyFormat = "$value attr-dict";
}

def Dyn_BigIntConstructorOp : Dyn_Op<"bigint.constructor"> {
  let summary = "Get the native BigInt function object";
  let results = (outs Dyn_ValueType:$result);
  let assemblyFormat = "attr-dict";
}

def Dyn_JsonObjectOp : Dyn_Op<"json.object"> {
  let summary = "Get the native JSON object";
  let results = (outs Dyn_ValueType:$result);
  let assemblyFormat = "attr-dict";
}

#endif
