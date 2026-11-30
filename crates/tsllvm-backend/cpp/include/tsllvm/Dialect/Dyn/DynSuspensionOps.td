// A suspended activation is resumed through a completion kind and payload.
// The synchronous generator adapter owns these resumptions.
def Dyn_GeneratorStartOp : Dyn_Op<"generator.start", [Terminator]> {
  let arguments = (ins Dyn_ValueType:$function);
  let successors = (successor AnySuccessor:$body);
  let assemblyFormat = "$function `,` $body attr-dict";
}

def Dyn_SuspendOp : Dyn_Op<"suspend", [Terminator]> {
  let arguments = (ins Dyn_ValueType:$value, I64Attr:$transfer);
  let successors = (successor AnySuccessor:$resume);
  let assemblyFormat = "$value `,` $transfer `,` $resume attr-dict";
}

def Dyn_GeneratorFunctionOp : Dyn_Op<"generator.function"> {
  let arguments = (ins Dyn_ValueType:$function);
  let results = (outs Dyn_ValueType:$result);
  let assemblyFormat = "$function attr-dict";
}

def Dyn_DelegateStepOp : Dyn_Op<"delegate.step"> {
  let arguments = (ins Dyn_RefType:$record, I64:$kind, Dyn_ValueType:$value);
  let results = (outs Dyn_ValueType:$result);
  let assemblyFormat = "$record `,` $kind `,` $value attr-dict";
}

def Dyn_FrameCreateOp : Dyn_Op<"frame.create"> {
  let arguments = (ins Dyn_ValueType:$function, FlatSymbolRefAttr:$entry,
                       ArrayAttr:$layout);
  let results = (outs Dyn_ValueType:$result);
  let assemblyFormat = "$function `,` $entry `,` $layout attr-dict";
}

def Dyn_FrameRefOp : Dyn_Op<"frame.ref"> {
  let arguments = (ins Dyn_ValueType:$owner);
  let results = (outs Dyn_RefType:$result);
  let assemblyFormat = "$owner attr-dict";
}

def Dyn_FrameSlotType : AnyTypeOf<[Dyn_ValueType, Dyn_RefType, Dyn_ArgsType, AnyInteger, F64, LLVM_DefaultPointer]>;

def Dyn_FrameSaveOp : Dyn_Op<"frame.save"> {
  let arguments = (ins Dyn_RefType:$frame, Dyn_FrameSlotType:$value, I64Attr:$slot,
                       OptionalAttr<FlatSymbolRefAttr>:$entry);
  let assemblyFormat = "$frame `,` $value `,` $slot attr-dict `:` type($value)";
}

def Dyn_FrameRestoreOp : Dyn_Op<"frame.restore"> {
  let description = [{
    With a known entry, the index names a slot in that resume frame's layout.
    Each executed restore is preceded by a save to the same frame instance.
  }];
  let arguments = (ins Dyn_RefType:$frame, I64Attr:$slot,
                       OptionalAttr<FlatSymbolRefAttr>:$entry);
  let results = (outs Dyn_FrameSlotType:$result);
  let assemblyFormat = "$frame `,` $slot attr-dict `:` type($result)";
}

def Dyn_FrameSuspendOp : Dyn_Op<"frame.suspend"> {
  let arguments = (ins Dyn_RefType:$frame, Dyn_ValueType:$value,
                       I64Attr:$state, I64Attr:$transfer);
  let results = (outs Dyn_ValueType:$result);
  let assemblyFormat = "$frame `,` $value `,` $state `,` $transfer attr-dict";
}

def Dyn_GeneratorFoldGuardOp : Dyn_Op<"generator.fold_guard"> {
  let arguments = (ins Dyn_ValueType:$function, Dyn_ValueType:$accumulator,
                       Dyn_ValueType:$limit);
  let results = (outs Dyn_ValueType:$result);
  let assemblyFormat = "$function `,` $accumulator `,` $limit attr-dict";
}

def Dyn_NumberUnboxOp : Dyn_Op<"number.unbox", [Pure]> {
  let arguments = (ins Dyn_ValueType:$number);
  let results = (outs F64:$result);
  let assemblyFormat = "$number attr-dict";
}

def Dyn_NumberBoxOp : Dyn_Op<"number.box", [Pure]> {
  let arguments = (ins F64:$number);
  let results = (outs Dyn_ValueType:$result);
  let assemblyFormat = "$number attr-dict";
}
