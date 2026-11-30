// A private cleanup stack owned by the activation or its suspended frame.
def Dyn_DisposalOpenOp : Dyn_Op<"disposal.open"> {
  let arguments = (ins BoolAttr:$persistent);
  let results = (outs Dyn_RefType:$stack);
  let assemblyFormat = "$persistent attr-dict";
}

def Dyn_DisposalAddOp : Dyn_Op<"disposal.add"> {
  let arguments = (ins Dyn_RefType:$stack, Dyn_ValueType:$resource);
  let results = (outs Dyn_ValueType:$result);
  let assemblyFormat = "$stack `,` $resource attr-dict";
}

def Dyn_DisposalCloseOp : Dyn_Op<"disposal.close"> {
  let arguments = (ins Dyn_RefType:$stack, Dyn_ValueType:$pendingThrow,
                       BoolAttr:$hasPendingThrow, BoolAttr:$persistent);
  let results = (outs Dyn_ValueType:$result);
  let assemblyFormat = "$stack `,` $pendingThrow `,` $hasPendingThrow `,` $persistent attr-dict";
}

def Dyn_DisposalAddAsyncOp : Dyn_Op<"disposal.add_async"> {
  let arguments = (ins Dyn_RefType:$stack, Dyn_ValueType:$resource);
  let results = (outs Dyn_ValueType:$result);
  let assemblyFormat = "$stack `,` $resource attr-dict";
}

def Dyn_DisposalBeginAsyncOp : Dyn_Op<"disposal.begin_async"> {
  let arguments = (ins Dyn_RefType:$stack, Dyn_ValueType:$pendingThrow,
                       BoolAttr:$hasPendingThrow);
  let results = (outs Dyn_RefType:$state);
  let assemblyFormat = "$stack `,` $pendingThrow `,` $hasPendingThrow attr-dict";
}

def Dyn_DisposalAdvanceOp : Dyn_Op<"disposal.advance"> {
  let arguments = (ins Dyn_RefType:$state, I64:$kind, Dyn_ValueType:$input);
  let results = (outs Dyn_ValueType:$next);
  let assemblyFormat = "$state `,` $kind `,` $input attr-dict";
}

def Dyn_DisposalDoneOp : Dyn_Op<"disposal.done", [Pure]> {
  let arguments = (ins Dyn_ValueType:$next);
  let results = (outs Dyn_ValueType:$result);
  let assemblyFormat = "$next attr-dict";
}
