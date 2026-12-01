#ifndef TSLLVM_DIALECT_DYN_DYNINTRINSICOPS_TD
#define TSLLVM_DIALECT_DYN_DYNINTRINSICOPS_TD

def Dyn_IntrinsicPristineOp : Dyn_Op<"intrinsic.pristine", [MemoryEffects<[MemRead]>]> {
  let summary = "Read a native intrinsic watchpoint before evaluating call arguments";
  let arguments = (ins I64Attr:$id);
  let results = (outs I1:$result);
  let assemblyFormat = "$id attr-dict";
  let hasVerifier = 1;
}

def Dyn_RealmGlobalOp : Dyn_Op<"realm.global"> {
  let summary = "Materialize and read the realm's global object identity";
  let results = (outs Dyn_ValueType:$result);
  let assemblyFormat = "attr-dict";
}

def Dyn_RealmGetOp : Dyn_Op<"realm.get"> {
  let summary = "Resolve an object-backed global binding";
  let arguments = (ins StrAttr:$name, I64Attr:$allowMissing);
  let results = (outs Dyn_ValueType:$result);
  let assemblyFormat = "$name `,` $allowMissing attr-dict";
}

def Dyn_SloppyReceiverOp : Dyn_Op<"realm.sloppy_receiver"> {
  let arguments = (ins Dyn_ValueType:$value);
  let results = (outs Dyn_ValueType:$result);
  let assemblyFormat = "$value attr-dict";
}

def Dyn_BuiltinLinkOp : Dyn_Op<"builtin.link"> {
  let summary = "Instantiate a built-in ESM facade and initialize its live cells";
  let arguments = (ins I64Attr:$moduleId);
  let results = (outs Dyn_ValueType:$result);
  let assemblyFormat = "$moduleId attr-dict";
}

def Dyn_BuiltinGetOp : Dyn_Op<"builtin.get"> {
  let summary = "Read a built-in module object (slot zero) or a live named export";
  let description = [{
    Slot -2 loads a built-in property alias through CommonJS, which can throw
    even when the alias result is unused.
  }];
  let arguments = (ins I64Attr:$moduleId, I64Attr:$slot);
  let results = (outs Dyn_ValueType:$result);
  let assemblyFormat = "$moduleId `,` $slot attr-dict";
}

def Dyn_IntrinsicValueOp : Dyn_Op<"intrinsic.value"> {
  let arguments = (ins I64Attr:$id);
  let results = (outs Dyn_ValueType:$result);
  let assemblyFormat = "$id attr-dict";
  let hasVerifier = 1;
}

def Dyn_IntrinsicCallOp : Dyn_Op<"intrinsic.call"> {
  let arguments = (ins I64Attr:$id, Variadic<Dyn_ValueType>:$args);
  let results = (outs Dyn_ValueType:$result);
  let assemblyFormat = "$id `(` $args `)` attr-dict";
  let hasFolder = 1;
  let hasVerifier = 1;
}

#endif // TSLLVM_DIALECT_DYN_DYNINTRINSICOPS_TD
