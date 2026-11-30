#ifndef TSLLVM_DIALECT_DYN_DYNCLOSUREOPS_TD
#define TSLLVM_DIALECT_DYN_DYNCLOSUREOPS_TD

def Dyn_CaptureType : AnyTypeOf<[Dyn_ValueType, Dyn_RefType, Dyn_ScalarType]>;

def Dyn_CellOp : Dyn_Op<"cell"> {
  let summary = "Allocate and initialize an escaping binding cell";
  let arguments = (ins Dyn_ValueType:$initial);
  let results = (outs Res<Dyn_RefType, "",
                          [MemAlloc<Dyn_BindingResource>, MemWrite<Dyn_BindingResource>]>:$ref);
  let assemblyFormat = "$initial attr-dict";
}

def Dyn_ClosureOp : Dyn_Op<"closure", [
    DeclareOpInterfaceMethods<SymbolUserOpInterface>]> {
  let summary = "Create a function object with a fresh identity";
  let description = [{
    The entry function takes the function object itself, the receiver, a borrowed argument
    vector, its length, and new.target, in that order. Captures are copied into immutable
    environment slots. A reference capture keeps a shared heap cell alive.
  }];
  let arguments = (ins FlatSymbolRefAttr:$entry, StrAttr:$name, StrAttr:$source,
                       I64Attr:$arity, BoolAttr:$ordinary,
                       Variadic<Dyn_CaptureType>:$captures);
  let results = (outs Res<Dyn_ValueType, "", [MemAlloc, MemWrite]>:$result);
  let assemblyFormat = [{
    $entry `,` $name `,` $source `,` $arity `,` $ordinary
    `(` $captures `)` attr-dict `:` functional-type($captures, results)
  }];
}

def Dyn_CaptureOp : Dyn_Op<"capture", [MemoryEffects<[MemRead]>]> {
  let summary = "Read an immutable environment slot from a function object";
  let description = [{
    If environment is present, the function was constructed with that entry
    symbol. The symbol and index together identify the field layout.
  }];
  let arguments = (ins Dyn_ValueType:$function, I64Attr:$index,
                       OptionalAttr<FlatSymbolRefAttr>:$environment);
  let results = (outs Dyn_CaptureType:$result);
  let assemblyFormat = "$function `,` $index attr-dict `:` type($result)";
  let hasVerifier = 1;
}

def Dyn_CallOp : Dyn_Op<"call"> {
  let summary = "Call a value with an already-evaluated argument list";
  let description = [{
    Calls may have any effects and throw TypeError for a non-callable value.
  }];
  let arguments = (ins Dyn_ValueType:$callee, Variadic<Dyn_ValueType>:$args);
  let results = (outs Dyn_ValueType:$result);
  let assemblyFormat = "$callee `(` $args `)` attr-dict";
}

def Dyn_ArgOp : Dyn_Op<"arg", [MemoryEffects<[MemRead]>]> {
  let summary = "Read an argument or return undefined if missing";
  let arguments = (ins Dyn_ArgsType:$args, I64:$count, I64Attr:$index);
  let results = (outs Dyn_ValueType:$result);
  let assemblyFormat = "$args `,` $count `,` $index attr-dict";
  let hasVerifier = 1;
}

#endif // TSLLVM_DIALECT_DYN_DYNCLOSUREOPS_TD
