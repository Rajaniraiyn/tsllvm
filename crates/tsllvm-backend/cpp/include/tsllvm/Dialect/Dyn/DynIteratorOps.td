// Synchronous iterator records are private to the activation. The JS
// iterator and its cached next method remain distinct from this reference.
def Dyn_IteratorOpenOp : Dyn_Op<"iterator.open"> {
  let arguments = (ins Dyn_ValueType:$source, StrAttr:$message, BoolAttr:$persistent);
  let results = (outs Dyn_RefType:$record);
  let assemblyFormat = "$source `,` $message `,` $persistent attr-dict";
}

def Dyn_IteratorStepOp : Dyn_Op<"iterator.step"> {
  let arguments = (ins Dyn_RefType:$record, I64Attr:$readValue);
  let results = (outs Dyn_ValueType:$result);
  let assemblyFormat = "$record `,` $readValue attr-dict";
}

class Dyn_IteratorRecordOp<string mnemonic> : Dyn_Op<mnemonic> {
  let arguments = (ins Dyn_RefType:$record);
  let results = (outs Dyn_ValueType:$result);
  let assemblyFormat = "$record attr-dict";
}

def Dyn_IteratorDoneOp : Dyn_IteratorRecordOp<"iterator.done">;
def Dyn_IteratorCloseOp : Dyn_IteratorRecordOp<"iterator.close">;
def Dyn_IteratorCloseAbruptOp : Dyn_IteratorRecordOp<"iterator.close_abrupt">;
def Dyn_IteratorCollectOp : Dyn_IteratorRecordOp<"iterator.collect">;

def Dyn_InvokeSpreadOp : Dyn_Op<"invoke_spread"> {
  let arguments = (ins Dyn_ValueType:$callee, Dyn_ValueType:$receiver,
                       Dyn_ValueType:$list, StrAttr:$label);
  let results = (outs Dyn_ValueType:$result);
  let assemblyFormat = "$callee `,` $receiver `,` $list `,` $label attr-dict";
}

def Dyn_ConstructSpreadOp : Dyn_Op<"construct_spread"> {
  let arguments = (ins Dyn_ValueType:$callee, Dyn_ValueType:$list, StrAttr:$label);
  let results = (outs Dyn_ValueType:$result);
  let assemblyFormat = "$callee `,` $list `,` $label attr-dict";
}

def Dyn_SuperSpreadOp : Dyn_Op<"super.spread"> {
  let arguments = (ins Dyn_ValueType:$base, Dyn_ValueType:$constructor,
                       Dyn_ValueType:$newTarget, Dyn_RefType:$receiver,
                       Dyn_ValueType:$list);
  let results = (outs Dyn_ValueType:$result);
  let assemblyFormat = "$base `,` $constructor `,` $newTarget `,` $receiver `,` $list attr-dict";
}

def Dyn_RestOp : Dyn_Op<"rest"> {
  let arguments = (ins Dyn_ArgsType:$args, I64:$count, I64Attr:$start);
  let results = (outs Dyn_ValueType:$result);
  let assemblyFormat = "$args `,` $count `,` $start attr-dict";
}
