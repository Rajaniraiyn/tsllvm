def Dyn_ModuleAllocateOp : Dyn_Op<"module.allocate"> {
  let arguments = (ins I64Attr:$count);
  let assemblyFormat = "$count attr-dict";
}

def Dyn_ModuleDefineOp : Dyn_Op<"module.define"> {
  let arguments = (ins I64Attr:$id, FlatSymbolRefAttr:$body,
                       FlatSymbolRefAttr:$prepare, BoolAttr:$tla,
                       BoolAttr:$commonjs, I64Attr:$count);
  let assemblyFormat = "$id `,` $body `,` $prepare `,` $tla `,` $commonjs `,` $count attr-dict";
}

def Dyn_ModuleEdgeOp : Dyn_Op<"module.edge"> {
  let arguments = (ins I64Attr:$id, I64Attr:$index, I64Attr:$dependency);
  let assemblyFormat = "$id `,` $index `,` $dependency attr-dict";
}

def Dyn_ModuleEvaluateOp : Dyn_Op<"module.evaluate"> {
  let arguments = (ins I64Attr:$id);
  let results = (outs Dyn_ValueType:$result);
  let assemblyFormat = "$id attr-dict";
}

def Dyn_ModuleRequireOp : Dyn_Op<"module.require"> {
  let arguments = (ins I64Attr:$id, BoolAttr:$asynchronous,
                       Optional<Dyn_ValueType>:$origin);
  let results = (outs Dyn_ValueType:$result);
  let assemblyFormat = "$id `,` $asynchronous (`from` $origin^)? attr-dict";
}

def Dyn_ModuleEvaluatingOp : Dyn_Op<"module.evaluating"> {
  let arguments = (ins I64Attr:$id);
  let results = (outs Dyn_ValueType:$result);
  let assemblyFormat = "$id attr-dict";
}

def Dyn_ModuleRequireOriginOp : Dyn_Op<"module.require_origin"> {
  let arguments = (ins I64Attr:$id);
  let results = (outs Dyn_ValueType:$result);
  let assemblyFormat = "$id attr-dict";
}

def Dyn_ModuleEntryOp : Dyn_Op<"module.entry"> {
  let arguments = (ins I64Attr:$id);
  let assemblyFormat = "$id attr-dict";
}

def Dyn_ModuleImportOp : Dyn_Op<"module.import"> {
  let arguments = (ins I64Attr:$id, FlatSymbolRefAttr:$loader,
                       FlatSymbolRefAttr:$namespaceEntry, I64Attr:$depth);
  let results = (outs Dyn_ValueType:$result);
  let assemblyFormat = "$id `,` $loader `,` $namespaceEntry `,` $depth attr-dict";
}

def Dyn_ModuleAwaitLocationOp : Dyn_Op<"module.await_location"> {
  let arguments = (ins I64Attr:$id, StrAttr:$warning);
  let assemblyFormat = "$id `,` $warning attr-dict";
}
