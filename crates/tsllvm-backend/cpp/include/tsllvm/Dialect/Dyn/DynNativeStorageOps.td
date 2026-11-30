#ifndef TSLLVM_DIALECT_DYN_DYNNATIVESTORAGEOPS_TD
#define TSLLVM_DIALECT_DYN_DYNNATIVESTORAGEOPS_TD

def Dyn_NativeCellOp : Dyn_Op<"cell.native"> {
  let summary = "Allocate a binding cell whose layout is fixed by its initial value";
  let arguments = (ins Dyn_ScalarType:$initial);
  let results = (outs Res<Dyn_RefType, "",
                          [MemAlloc<Dyn_BindingResource>, MemWrite<Dyn_BindingResource>]>:$ref);
  let assemblyFormat = "$initial attr-dict `:` type($initial)";
}

def Dyn_NativeLoadOp : Dyn_Op<"load.native"> {
  let arguments = (ins Arg<Dyn_RefType, "", [MemRead<Dyn_BindingResource>]>:$ref);
  let results = (outs Dyn_ScalarType:$value);
  let assemblyFormat = "$ref attr-dict `:` type($value)";
}

def Dyn_NativeStoreOp : Dyn_Op<"store.native"> {
  let arguments = (ins Dyn_ScalarType:$value,
                       Arg<Dyn_RefType, "", [MemWrite<Dyn_BindingResource>]>:$ref);
  let assemblyFormat = "$value `,` $ref attr-dict `:` type($value)";
}

#endif // TSLLVM_DIALECT_DYN_DYNNATIVESTORAGEOPS_TD
