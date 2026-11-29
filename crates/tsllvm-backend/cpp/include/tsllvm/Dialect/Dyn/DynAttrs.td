#ifndef TSLLVM_DIALECT_DYN_DYNATTRS_TD
#define TSLLVM_DIALECT_DYN_DYNATTRS_TD

include "mlir/IR/EnumAttr.td"
include "tsllvm/Dialect/Dyn/DynDialect.td"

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
  I32EnumAttrCase<"Tostring", 6, "tostring">
]> {
  let cppNamespace = "::tsllvm::dyn";
  let genSpecializedAttr = 0;
}
def Dyn_UnaryKindAttr : EnumAttr<Dyn_Dialect, Dyn_UnaryKind, "unary_kind">;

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
