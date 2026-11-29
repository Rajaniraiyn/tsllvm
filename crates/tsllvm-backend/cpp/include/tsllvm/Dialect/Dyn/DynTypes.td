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
    A value of any type in the source language. Lowers to a 64-bit tagged
    encoding (see runtime/tsllvm_rt.h).
  }];
}

def Dyn_RefType : Dyn_Type<"Ref", "ref"> {
  let summary = "A storage slot holding a !dyn.value";
  let description = [{
    A variable binding. Function-local slots can be promoted to SSA values.
    Remaining local slots lower to stack allocations and script-scope slots
    lower to globals.
  }];
}

def Dyn_ArgsType : Dyn_Type<"Args", "args"> {
  let summary = "Borrowed native call arguments";
  let description = [{
    A pointer to the argument vector, valid for the duration of a call.
    Its length is passed as a separate i64 operand.
  }];
}

#endif // TSLLVM_DIALECT_DYN_DYNTYPES_TD
