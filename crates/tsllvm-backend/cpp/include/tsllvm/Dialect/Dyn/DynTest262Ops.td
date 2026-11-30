def Dyn_Test262InstallOp : Dyn_Op<"test262.install"> {
  let assemblyFormat = "attr-dict";
}

def Dyn_Test262ScriptOp : Dyn_Op<"test262.script"> {
  let arguments = (ins StrAttr:$source, FlatSymbolRefAttr:$entry);
  let assemblyFormat = "$source `,` $entry attr-dict";
}

def Dyn_Test262LexicalRefOp : Dyn_Op<"test262.lexical_ref"> {
  let arguments = (ins StrAttr:$name);
  let results = (outs Dyn_RefType:$result);
  let assemblyFormat = "$name attr-dict";
}
