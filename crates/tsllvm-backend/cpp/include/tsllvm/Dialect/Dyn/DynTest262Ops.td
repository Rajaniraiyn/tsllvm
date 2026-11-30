def Dyn_Test262InstallOp : Dyn_Op<"test262.install"> {
  let assemblyFormat = "attr-dict";
}

def Dyn_Test262ScriptOp : Dyn_Op<"test262.script"> {
  let arguments = (ins StrAttr:$source, FlatSymbolRefAttr:$entry);
  let assemblyFormat = "$source `,` $entry attr-dict";
}
