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
    encoding (see runtime/core/tsllvm_rt.h).
  }];
}

def Dyn_RefType : Dyn_Type<"Ref", "ref"> {
  let summary = "A reference to a binding or internal storage slot";
  let description = [{
    Binding operations use boxed slots before representation selection. A
    proven native cell keeps the same reference type and is accessed with
    load.native and store.native. Function-local slots can be promoted to SSA.
  }];
}

def Dyn_ArgsType : Dyn_Type<"Args", "args"> {
  let summary = "Borrowed native call arguments";
  let description = [{
    A pointer to the argument vector, valid for the duration of a call.
    Its length is passed as a separate i64 operand.
  }];
}

def Dyn_StackPCType : Dyn_Type<"StackPC", "stack_pc"> {
  let summary = "A logical program counter for a source-backed stack frame";
}

def Dyn_StackFrameType : Dyn_Type<"StackFrame", "stack_frame"> {
  let summary = "The native scope of an active logical stack frame";
}

#endif // TSLLVM_DIALECT_DYN_DYNTYPES_TD
