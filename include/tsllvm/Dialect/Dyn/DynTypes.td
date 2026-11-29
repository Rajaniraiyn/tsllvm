#ifndef TSLLVM_DIALECT_DYN_DYNTYPES_TD
#define TSLLVM_DIALECT_DYN_DYNTYPES_TD

include "mlir/IR/AttrTypeBase.td"
include "tsllvm/Dialect/Dyn/DynDialect.td"

class Dyn_Type<string name, string typeMnemonic, list<Trait> traits = []>
    : TypeDef<Dyn_Dialect, name, traits> {
  let mnemonic = typeMnemonic;
}

def Dyn_ValueType : Dyn_Type<"Value", "value"> {
  let summary = "A boxed dynamic value";
  let description = [{
    A value of any type in the source language. Lowers to a single 64-bit
    LLVM byte type (`b64`) holding a tagged encoding.
  }];
}

#endif // TSLLVM_DIALECT_DYN_DYNTYPES_TD
