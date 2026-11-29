#ifndef TSLLVM_DIALECT_DYN_DYNOPS_TD
#define TSLLVM_DIALECT_DYN_DYNOPS_TD

include "mlir/Interfaces/SideEffectInterfaces.td"
include "tsllvm/Dialect/Dyn/DynDialect.td"
include "tsllvm/Dialect/Dyn/DynTypes.td"

def Dyn_UndefinedOp : Dyn_Op<"undefined", [Pure]> {
  let summary = "The undefined value";
  let results = (outs Dyn_ValueType:$result);
  let assemblyFormat = "attr-dict";
}

def Dyn_NumberOp : Dyn_Op<"number", [Pure]> {
  let summary = "A boxed IEEE-754 double constant";
  let arguments = (ins F64Attr:$value);
  let results = (outs Dyn_ValueType:$result);
  let assemblyFormat = "$value attr-dict";
}

def Dyn_AddOp : Dyn_Op<"add"> {
  let summary = "Generic addition with source-language semantics";
  let description = [{
    In JavaScript this is the `+` operator: ToPrimitive on both operands,
    then string concatenation or numeric addition. ToPrimitive can call
    user code, so the op is not pure.
  }];
  let arguments = (ins Dyn_ValueType:$lhs, Dyn_ValueType:$rhs);
  let results = (outs Dyn_ValueType:$result);
  let assemblyFormat = "$lhs `,` $rhs attr-dict";
}

#endif // TSLLVM_DIALECT_DYN_DYNOPS_TD
