#ifndef TSLLVM_DIALECT_DYN_DYNATTRS_TD
#define TSLLVM_DIALECT_DYN_DYNATTRS_TD

include "mlir/IR/EnumAttr.td"
include "tsllvm/Dialect/Dyn/DynDialect.td"

// A checker prediction. Every consumer must prove the runtime representation
// before using it, and must preserve the original semantics on guard failure.
def Dyn_Hint : I32EnumAttr<"Hint", "advisory source type", [
  I32EnumAttrCase<"Any", 0, "any">,
  I32EnumAttrCase<"Number", 1, "number">,
  I32EnumAttrCase<"IntLike", 2, "int_like">,
  I32EnumAttrCase<"String", 3, "string">,
  I32EnumAttrCase<"Boolean", 4, "boolean">,
  I32EnumAttrCase<"BigInt", 5, "bigint">,
  I32EnumAttrCase<"Function", 6, "function">,
  I32EnumAttrCase<"Object", 7, "object">
]> {
  let cppNamespace = "::tsllvm::dyn";
  let genSpecializedAttr = 0;
}
def Dyn_HintAttr : EnumAttr<Dyn_Dialect, Dyn_Hint, "hint"> {
  let assemblyFormat = "`<` $value `>`";
}

def Dyn_BinaryKind : I32EnumAttr<"BinaryKind", "binary operator", [
  I32EnumAttrCase<"Add", 0, "add">,
  I32EnumAttrCase<"Sub", 1, "sub">,
  I32EnumAttrCase<"Mul", 2, "mul">,
  I32EnumAttrCase<"Div", 3, "div">,
  I32EnumAttrCase<"Mod", 4, "mod">,
  I32EnumAttrCase<"Exp", 5, "exp">,
  I32EnumAttrCase<"Lt", 6, "lt">,
  I32EnumAttrCase<"Gt", 7, "gt">,
  I32EnumAttrCase<"Le", 8, "le">,
  I32EnumAttrCase<"Ge", 9, "ge">,
  I32EnumAttrCase<"Eq", 10, "eq">,
  I32EnumAttrCase<"Ne", 11, "ne">,
  I32EnumAttrCase<"Seq", 12, "seq">,
  I32EnumAttrCase<"Sne", 13, "sne">,
  I32EnumAttrCase<"Bitand", 14, "bitand">,
  I32EnumAttrCase<"Bitor", 15, "bitor">,
  I32EnumAttrCase<"Bitxor", 16, "bitxor">,
  I32EnumAttrCase<"Shl", 17, "shl">,
  I32EnumAttrCase<"Sar", 18, "sar">,
  I32EnumAttrCase<"Shr", 19, "shr">
]> {
  let cppNamespace = "::tsllvm::dyn";
  let genSpecializedAttr = 0;
}
def Dyn_BinaryKindAttr : EnumAttr<Dyn_Dialect, Dyn_BinaryKind, "binary_kind">;

def Dyn_UnaryKind : I32EnumAttr<"UnaryKind", "unary operator", [
  I32EnumAttrCase<"Neg", 0, "neg">,
  I32EnumAttrCase<"Plus", 1, "plus">,
  I32EnumAttrCase<"Not", 2, "not">,
  I32EnumAttrCase<"Bitnot", 3, "bitnot">,
  I32EnumAttrCase<"Typeof", 4, "typeof">,
  I32EnumAttrCase<"Tonumeric", 5, "tonumeric">,
  I32EnumAttrCase<"Tostring", 6, "tostring">,
  I32EnumAttrCase<"Inc", 7, "inc">,
  I32EnumAttrCase<"Dec", 8, "dec">
]> {
  let cppNamespace = "::tsllvm::dyn";
  let genSpecializedAttr = 0;
}
def Dyn_UnaryKindAttr : EnumAttr<Dyn_Dialect, Dyn_UnaryKind, "unary_kind">;

def Dyn_ConsoleMethod : I32EnumAttr<"ConsoleMethod", "native console method", [
  I32EnumAttrCase<"Log", 0, "log">,
  I32EnumAttrCase<"Error", 1, "error">,
  I32EnumAttrCase<"Assert", 2, "assert">,
  I32EnumAttrCase<"Group", 3, "group">,
  I32EnumAttrCase<"GroupEnd", 4, "groupEnd">,
  I32EnumAttrCase<"Count", 5, "count">,
  I32EnumAttrCase<"CountReset", 6, "countReset">,
  I32EnumAttrCase<"Dir", 7, "dir">
]> {
  let cppNamespace = "::tsllvm::dyn";
  let genSpecializedAttr = 0;
}
def Dyn_ConsoleMethodAttr : EnumAttr<Dyn_Dialect, Dyn_ConsoleMethod, "console_method"> {
  let assemblyFormat = "`<` $value `>`";
}

def Dyn_ErrorKind : I32EnumAttr<"ErrorKind", "built-in error kind", [
  I32EnumAttrCase<"Error", 0, "Error">,
  I32EnumAttrCase<"EvalError", 1, "EvalError">,
  I32EnumAttrCase<"RangeError", 2, "RangeError">,
  I32EnumAttrCase<"ReferenceError", 3, "ReferenceError">,
  I32EnumAttrCase<"SyntaxError", 4, "SyntaxError">,
  I32EnumAttrCase<"TypeError", 5, "TypeError">,
  I32EnumAttrCase<"URIError", 6, "URIError">,
  I32EnumAttrCase<"AggregateError", 7, "AggregateError">
]> {
  let cppNamespace = "::tsllvm::dyn";
  let genSpecializedAttr = 0;
}
def Dyn_ErrorKindAttr : EnumAttr<Dyn_Dialect, Dyn_ErrorKind, "error_kind">;

def Dyn_SentinelKind : I32EnumAttr<"SentinelKind", "boxed sentinel constant", [
  I32EnumAttrCase<"Undefined", 0, "undefined">,
  I32EnumAttrCase<"Null", 1, "null">,
  I32EnumAttrCase<"Hole", 2, "hole">
]> {
  let cppNamespace = "::tsllvm::dyn";
  let genSpecializedAttr = 0;
}
def Dyn_SentinelKindAttr : EnumAttr<Dyn_Dialect, Dyn_SentinelKind, "sentinel">;
#endif // TSLLVM_DIALECT_DYN_DYNATTRS_TD
