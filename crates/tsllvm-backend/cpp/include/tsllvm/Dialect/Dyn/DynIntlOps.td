def Dyn_IntlCanonicalizeLocalesOp : Dyn_Op<"intl.canonicalize_locales"> {
  let summary = "Canonicalize a JavaScript locale list through the native provider";
  let arguments = (ins Dyn_ValueType:$locales);
  let results = (outs Dyn_ValueType:$result);
  let assemblyFormat = "$locales attr-dict";
}
