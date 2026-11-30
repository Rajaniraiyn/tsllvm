def Dyn_IntlCanonicalizeLocalesOp : Dyn_Op<"intl.canonicalize_locales"> {
  let summary = "Canonicalize a JavaScript locale list through the native provider";
  let arguments = (ins Dyn_ValueType:$locales);
  let results = (outs Dyn_ValueType:$result);
  let assemblyFormat = "$locales attr-dict";
}

def Dyn_IntlNumberEnUSOp : Dyn_Op<"intl.number_en_us"> {
  let summary = "Format a mathematical value with default en-US NumberFormat";
  let arguments = (ins Dyn_ValueType:$value);
  let results = (outs Dyn_ValueType:$result);
  let assemblyFormat = "$value attr-dict";
}
