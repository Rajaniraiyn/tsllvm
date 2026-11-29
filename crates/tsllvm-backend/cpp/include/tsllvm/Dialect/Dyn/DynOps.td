#ifndef TSLLVM_DIALECT_DYN_DYNOPS_TD
#define TSLLVM_DIALECT_DYN_DYNOPS_TD

include "mlir/IR/SymbolInterfaces.td"
include "mlir/Interfaces/SideEffectInterfaces.td"
include "tsllvm/Dialect/Dyn/DynDialect.td"
include "tsllvm/Dialect/Dyn/DynTypes.td"

//===----------------------------------------------------------------------===//
// Constants
//===----------------------------------------------------------------------===//

class Dyn_ConstOp<string mnemonic> : Dyn_Op<mnemonic, [Pure]> {
  let results = (outs Dyn_ValueType:$result);
  let assemblyFormat = "attr-dict";
}

def Dyn_UndefinedOp : Dyn_ConstOp<"undefined"> { let summary = "undefined"; }
def Dyn_NullOp : Dyn_ConstOp<"null"> { let summary = "null"; }
def Dyn_HoleOp : Dyn_ConstOp<"hole"> {
  let summary = "Marker for an uninitialized lexical binding (TDZ)";
}

def Dyn_BoolOp : Dyn_Op<"bool", [Pure]> {
  let summary = "A boolean constant";
  let arguments = (ins BoolAttr:$value);
  let results = (outs Dyn_ValueType:$result);
  let assemblyFormat = "$value attr-dict";
}

def Dyn_NumberOp : Dyn_Op<"number", [Pure]> {
  let summary = "An IEEE-754 double constant";
  let arguments = (ins F64Attr:$value);
  let results = (outs Dyn_ValueType:$result);
  let assemblyFormat = "$value attr-dict";
}

def Dyn_StringOp : Dyn_Op<"string", [Pure]> {
  let summary = "A string constant";
  let description = [{
    `value` holds the string as WTF-8 so that lone surrogates survive. The
    runtime materializes it once per site as a UTF-16 string.
  }];
  let arguments = (ins StrAttr:$value);
  let results = (outs Dyn_ValueType:$result);
  let assemblyFormat = "$value attr-dict";
}

//===----------------------------------------------------------------------===//
// Operators
//===----------------------------------------------------------------------===//

def Dyn_BinaryOp : Dyn_Op<"binary"> {
  let summary = "A binary operator with full source-language semantics";
  let description = [{
    `kind` names the operator: add, sub, mul, div, mod, exp, lt, gt, le, ge,
    eq, ne, seq, sne, bitand, bitor, bitxor, shl, sar, shr. Operands may be
    coerced (ToPrimitive, ToNumeric), which can run user code, so the op is
    not pure.
  }];
  let arguments = (ins StrAttr:$kind, Dyn_ValueType:$lhs, Dyn_ValueType:$rhs);
  let results = (outs Dyn_ValueType:$result);
  let assemblyFormat = "$kind $lhs `,` $rhs attr-dict";
  let hasVerifier = 1;
}

def Dyn_UnaryOp : Dyn_Op<"unary"> {
  let summary = "A unary operator with full source-language semantics";
  let description = [{
    `kind` is one of neg, plus, not, bitnot, typeof, tonumeric, tostring.
  }];
  let arguments = (ins StrAttr:$kind, Dyn_ValueType:$operand);
  let results = (outs Dyn_ValueType:$result);
  let assemblyFormat = "$kind $operand attr-dict";
  let hasVerifier = 1;
}

def Dyn_TruthyOp : Dyn_Op<"truthy", [Pure]> {
  let summary = "ToBoolean";
  let arguments = (ins Dyn_ValueType:$value);
  let results = (outs I1:$result);
  let assemblyFormat = "$value attr-dict";
}

//===----------------------------------------------------------------------===//
// Bindings
//===----------------------------------------------------------------------===//

def Dyn_LocalOp : Dyn_Op<"local"> {
  let summary = "A function-local binding slot";
  let results = (outs Dyn_RefType:$ref);
  let assemblyFormat = "attr-dict";
}

def Dyn_GlobalOp : Dyn_Op<"global", [Symbol]> {
  let summary = "A script-scope binding slot";
  let arguments = (ins SymbolNameAttr:$sym_name);
  let assemblyFormat = "$sym_name attr-dict";
}

def Dyn_GlobalRefOp : Dyn_Op<"global_ref", [Pure]> {
  let summary = "Address of a script-scope binding";
  let arguments = (ins FlatSymbolRefAttr:$name);
  let results = (outs Dyn_RefType:$ref);
  let assemblyFormat = "$name attr-dict";
}

def Dyn_LoadOp : Dyn_Op<"load"> {
  let summary = "Read a binding";
  let arguments = (ins Dyn_RefType:$ref);
  let results = (outs Dyn_ValueType:$result);
  let assemblyFormat = "$ref attr-dict";
}

def Dyn_StoreOp : Dyn_Op<"store"> {
  let summary = "Write a binding";
  let arguments = (ins Dyn_ValueType:$value, Dyn_RefType:$ref);
  let assemblyFormat = "$value `,` $ref attr-dict";
}

def Dyn_CheckInitOp : Dyn_Op<"check_init"> {
  let summary = "Throw ReferenceError if a lexical binding is in its TDZ";
  let arguments = (ins Dyn_ValueType:$value, StrAttr:$name);
  let results = (outs Dyn_ValueType:$result);
  let assemblyFormat = "$value `,` $name attr-dict";
}

//===----------------------------------------------------------------------===//
// Effects
//===----------------------------------------------------------------------===//

def Dyn_PrintOp : Dyn_Op<"print"> {
  let summary = "console.log with Node.js util.format semantics";
  let arguments = (ins Variadic<Dyn_ValueType>:$args);
  // Parenthesized so that a zero-argument print can't swallow the next line.
  let assemblyFormat = "`(` $args `)` attr-dict";
}

def Dyn_ThrowErrorOp : Dyn_Op<"throw_error", [Terminator]> {
  let summary = "Throw a new built-in error (currently always uncaught: exits)";
  let arguments = (ins StrAttr:$kind, StrAttr:$message);
  let assemblyFormat = "$kind `,` $message attr-dict";
}

#endif // TSLLVM_DIALECT_DYN_DYNOPS_TD
