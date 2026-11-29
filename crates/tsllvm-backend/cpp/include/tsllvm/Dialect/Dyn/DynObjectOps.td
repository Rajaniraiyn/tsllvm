#ifndef TSLLVM_DIALECT_DYN_DYNOBJECTOPS_TD
#define TSLLVM_DIALECT_DYN_DYNOBJECTOPS_TD

def Dyn_ObjectNewOp : Dyn_Op<"object.new"> {
  let results = (outs Res<Dyn_ValueType, "", [MemAlloc, MemWrite]>:$result);
  let assemblyFormat = "attr-dict";
}

def Dyn_NamespaceNewOp : Dyn_Op<"namespace.new"> {
  let results = (outs Res<Dyn_ValueType, "", [MemAlloc, MemWrite]>:$result);
  let assemblyFormat = "attr-dict";
}

class Dyn_ObjectUnary<string mnemonic> : Dyn_Op<mnemonic> {
  let arguments = (ins Dyn_ValueType:$value);
  let results = (outs Dyn_ValueType:$result);
  let assemblyFormat = "$value attr-dict";
}

class Dyn_ObjectBinary<string mnemonic> : Dyn_Op<mnemonic> {
  let arguments = (ins Dyn_ValueType:$left, Dyn_ValueType:$right);
  let results = (outs Dyn_ValueType:$result);
  let assemblyFormat = "$left `,` $right attr-dict";
}

def Dyn_PropertyKeyOp : Dyn_ObjectUnary<"property.key">;
def Dyn_ObjectGetOp : Dyn_ObjectBinary<"object.get"> {
  let hasCanonicalizeMethod = 1;
}
def Dyn_ObjectOwnExportOp : Dyn_ObjectBinary<"object.own_export">;
def Dyn_ObjectHasOp : Dyn_ObjectBinary<"object.has">;
def Dyn_InstanceOfOp : Dyn_ObjectBinary<"instanceof">;

class Dyn_ObjectWrite<string mnemonic> : Dyn_Op<mnemonic> {
  let arguments = (ins Dyn_ValueType:$object, Dyn_ValueType:$key,
                       Dyn_ValueType:$value, I64Attr:$mode);
  let results = (outs Dyn_ValueType:$result);
  let assemblyFormat = "$object `,` $key `,` $value `,` $mode attr-dict";
}

def Dyn_ObjectDefineOp : Dyn_ObjectWrite<"object.define"> {
  let summary = "Define an own property on a fresh literal and return the same object";
}
def Dyn_ObjectSetOp : Dyn_ObjectWrite<"object.set">;

def Dyn_ObjectDeleteOp : Dyn_Op<"object.delete"> {
  let arguments = (ins Dyn_ValueType:$object, Dyn_ValueType:$key, I64Attr:$mode);
  let results = (outs Dyn_ValueType:$result);
  let assemblyFormat = "$object `,` $key `,` $mode attr-dict";
}

def Dyn_ErrorConstructorOp : Dyn_Op<"error.constructor"> {
  let arguments = (ins I64Attr:$kind);
  let results = (outs Dyn_ValueType:$result);
  let assemblyFormat = "$kind attr-dict";
}

def Dyn_InvokeOp : Dyn_Op<"invoke"> {
  let arguments = (ins Dyn_ValueType:$callee, Dyn_ValueType:$receiver,
                       Variadic<Dyn_ValueType>:$args, StrAttr:$label);
  let results = (outs Dyn_ValueType:$result);
  let assemblyFormat = "$callee `,` $receiver `(` $args `)` $label attr-dict";
}

def Dyn_ConstructOp : Dyn_Op<"construct"> {
  let arguments = (ins Dyn_ValueType:$callee, Variadic<Dyn_ValueType>:$args, StrAttr:$label);
  let results = (outs Dyn_ValueType:$result);
  let assemblyFormat = "$callee `(` $args `)` $label attr-dict";
}

def Dyn_ForInOp : Dyn_Op<"for_in"> {
  let arguments = (ins Dyn_ValueType:$object);
  let results = (outs Dyn_RefType:$result);
  let assemblyFormat = "$object attr-dict";
}

def Dyn_ForInNextOp : Dyn_Op<"for_in.next"> {
  let arguments = (ins Dyn_RefType:$iterator);
  let results = (outs Dyn_ValueType:$result);
  let assemblyFormat = "$iterator attr-dict";
}

#endif // TSLLVM_DIALECT_DYN_DYNOBJECTOPS_TD
