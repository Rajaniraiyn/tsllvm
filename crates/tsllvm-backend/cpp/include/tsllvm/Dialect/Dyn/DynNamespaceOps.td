#ifndef TSLLVM_DIALECT_DYN_DYNNAMESPACEOPS_TD
#define TSLLVM_DIALECT_DYN_DYNNAMESPACEOPS_TD

def Dyn_NamespaceNewOp : Dyn_Op<"namespace.new"> {
  let results = (outs Res<Dyn_ValueType, "", [MemAlloc, MemWrite]>:$result);
  let assemblyFormat = "attr-dict";
}

def Dyn_NamespaceExportOp : Dyn_Op<"namespace.export", [
    DeclareOpInterfaceMethods<SymbolUserOpInterface>]> {
  let summary = "Install a native reader for a live export before publication";
  let arguments = (ins Dyn_ValueType:$object, Dyn_ValueType:$key,
                       FlatSymbolRefAttr:$reader);
  let assemblyFormat = "$object `,` $key `,` $reader attr-dict";
}

def Dyn_NamespaceMarkerOp : Dyn_Op<"namespace.marker"> {
  let summary = "Install the synthetic true marker on a require facade";
  let arguments = (ins Dyn_ValueType:$object, Dyn_ValueType:$key);
  let assemblyFormat = "$object `,` $key attr-dict";
}

#endif // TSLLVM_DIALECT_DYN_DYNNAMESPACEOPS_TD
