include "mlir/Dialect/LLVMIR/LLVMOpBase.td"

def Dyn_RegExpNewOp : Dyn_Op<"regexp.new"> {
  let summary = "Allocate a RegExp with an ahead-of-time compiled matcher";
  let arguments = (ins FlatSymbolRefAttr:$entry, StrAttr:$source,
                       I64Attr:$flags, I64Attr:$registers, I64Attr:$captures,
                       I64Attr:$states, StrAttr:$names);
  let results = (outs Dyn_ValueType:$result);
  let assemblyFormat = "$entry `,` $source `,` $flags `,` $registers `,` $captures `,` $states `,` $names attr-dict";
}

def Dyn_RegExpStepOp : Dyn_Op<"regexp.step"> {
  let summary = "Access matcher state with a statically selected operation";
  let arguments = (ins StrAttr:$action, LLVM_DefaultPointer:$state, I64:$a, I64:$b);
  let results = (outs I64:$result);
  let assemblyFormat = "$action $state `,` $a `,` $b attr-dict";
}

def Dyn_RegExpCharacterOp : Dyn_Op<"regexp.character"> {
  let summary = "Consume one character in the precomputed set";
  let arguments = (ins LLVM_DefaultPointer:$state, StrAttr:$ranges, I64Attr:$mode);
  let results = (outs I64:$result);
  let assemblyFormat = "$state `,` $ranges `,` $mode attr-dict";
}

def Dyn_RegExpDynamicOp : Dyn_Op<"regexp.dynamic"> {
  let summary = "Invoke the RegExp intrinsic with runtime pattern or flags";
  let arguments = (ins Dyn_ValueType:$pattern, Dyn_ValueType:$flags,
                       I64Attr:$construct);
  let results = (outs Dyn_ValueType:$result);
  let assemblyFormat = "$pattern `,` $flags `,` $construct attr-dict";
}
