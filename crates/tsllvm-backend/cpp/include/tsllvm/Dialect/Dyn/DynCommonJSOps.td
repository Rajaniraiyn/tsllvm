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

def Dyn_CommonJSValidateResolveOp : Dyn_ObjectUnary<"cjs.validate_resolve"> {
  let summary = "Validate the Node CommonJS require.resolve request argument";
}

def Dyn_CommonJSMissingOp : Dyn_ObjectBinary<"cjs.missing"> {
  let summary = "Throw MODULE_NOT_FOUND with the importing record's require stack";
}

def Dyn_CommonJSAsyncModuleOp : Dyn_ObjectBinary<"cjs.async_module"> {
  let summary = "Throw ERR_REQUIRE_ASYNC_MODULE with the importing record's require stack";
}

def Dyn_CommonJSExecutingOp : Dyn_ObjectUnary<"cjs.executing"> {
  let summary = "Read whether a CommonJS wrapper is currently running";
}

def Dyn_CommonJSStageWrapperOp : Dyn_ObjectBinary<"cjs.stage_wrapper"> {
  let summary = "Attach a linked wrapper to its unevaluated CommonJS cache record";
}

def Dyn_CommonJSTakeWrapperOp : Dyn_ObjectUnary<"cjs.take_wrapper"> {
  let summary = "Claim a previously linked CommonJS wrapper for evaluation";
}

def Dyn_CommonJSPathNotExportedOp : Dyn_ObjectUnary<"cjs.path_not_exported"> {
  let summary = "Throw ERR_PACKAGE_PATH_NOT_EXPORTED for a resolved package boundary";
}

def Dyn_CommonJSSetExecutingOp : Dyn_ObjectBinary<"cjs.set_executing"> {
  let summary = "Mark entry or exit of a CommonJS wrapper";
}

def Dyn_CommonJSCycleOp : Dyn_ObjectUnary<"cjs.cycle"> {
  let summary = "Throw the Node mixed-module cycle error";
}

def Dyn_CommonJSSaveExportsOp : Dyn_ObjectBinary<"cjs.save_exports"> {
  let summary = "Save the just-evaluated exports for the synthetic ESM module";
}

def Dyn_CommonJSTakeExportsOp : Dyn_ObjectUnary<"cjs.take_exports"> {
  let summary = "Consume the CommonJS export value saved for ESM evaluation";
}

def Dyn_CommonJSPartialExportsOp : Dyn_ObjectUnary<"cjs.partial_exports"> {
  let summary = "Read partial exports with Node's circular require warning prototype";
}

def Dyn_CommonJSRestoreExportsOp : Dyn_ObjectUnary<"cjs.restore_exports"> {
  let summary = "Restore the ordinary exports prototype after CommonJS evaluation";
}

#endif // TSLLVM_DIALECT_DYN_DYNCOMMONJSOPS_TD
