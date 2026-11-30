#ifndef TSLLVM_DIALECT_DYN_DYNCOMMONJSOPS_TD
#define TSLLVM_DIALECT_DYN_DYNCOMMONJSOPS_TD

def Dyn_CommonJSChildOp : Dyn_Op<"cjs.child"> {
  let summary = "Publish, revisit, or unlink a CommonJS dependency record";
  let arguments = (ins Dyn_ValueType:$parent, Dyn_ValueType:$child, I64Attr:$mode);
  let results = (outs Dyn_ValueType:$result);
  let assemblyFormat = "$parent `,` $child `,` $mode attr-dict";
}

def Dyn_CommonJSInstallParentOp : Dyn_ObjectUnary<"cjs.install_parent"> {
  let summary = "Install the inherited CommonJS parent accessor";
}

def Dyn_CommonJSValidateOp : Dyn_ObjectUnary<"cjs.validate"> {
  let summary = "Validate the Node CommonJS require id argument";
}

def Dyn_CommonJSMissingOp : Dyn_ObjectBinary<"cjs.missing"> {
  let summary = "Throw MODULE_NOT_FOUND with the importing record's require stack";
}

#endif // TSLLVM_DIALECT_DYN_DYNCOMMONJSOPS_TD
