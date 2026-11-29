#ifndef TSLLVM_DIALECT_DYN_DYNARRAYOPS_TD
#define TSLLVM_DIALECT_DYN_DYNARRAYOPS_TD

def Dyn_ArrayNewOp : Dyn_Op<"array.new"> {
  let results = (outs Res<Dyn_ValueType, "", [MemAlloc, MemWrite]>:$result);
  let assemblyFormat = "attr-dict";
}

def Dyn_ArrayConstructorOp : Dyn_Op<"array.constructor"> {
  let results = (outs Dyn_ValueType:$result);
  let assemblyFormat = "attr-dict";
}

def Dyn_ArrayAppendOp : Dyn_ObjectBinary<"array.append">;
def Dyn_ArraySpreadOp : Dyn_Op<"array.spread"> {
  let arguments = (ins Dyn_ValueType:$target, Dyn_ValueType:$source, StrAttr:$message);
  let results = (outs Dyn_ValueType:$result);
  let assemblyFormat = "$target `,` $source `,` $message attr-dict";
}
def Dyn_ArrayElideOp : Dyn_ObjectUnary<"array.elide">;

def Dyn_ArrayMethodOp : Dyn_Op<"array.method"> {
  let arguments = (ins Dyn_ValueType:$receiver, Dyn_ValueType:$key, I64Attr:$id);
  let results = (outs Dyn_ValueType:$result);
  let assemblyFormat = "$receiver `,` $key `,` $id attr-dict";
}

def Dyn_ArrayInvokeOp : Dyn_Op<"array.invoke"> {
  let arguments = (ins Dyn_ValueType:$callee, Dyn_ValueType:$receiver,
                       Variadic<Dyn_ValueType>:$args, StrAttr:$label, I64Attr:$id);
  let results = (outs Dyn_ValueType:$result);
  let assemblyFormat = "$callee `,` $receiver `(` $args `)` $label `,` $id attr-dict";
}

#endif
