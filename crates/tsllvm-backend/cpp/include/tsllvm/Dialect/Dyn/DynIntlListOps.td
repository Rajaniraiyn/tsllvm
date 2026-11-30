def Dyn_IntlListResolveLocaleOp : Dyn_Op<"intl.list_resolve_locale"> {
  let summary = "Canonicalize and select a ListFormat locale after reading localeMatcher";
  let arguments = (ins Dyn_ValueType:$locales, Dyn_ValueType:$options);
  let results = (outs Dyn_ValueType:$result);
  let assemblyFormat = "$locales `,` $options attr-dict";
}

def Dyn_IntlListStyleOp : Dyn_Op<"intl.list_style"> {
  let summary = "Read ListFormat type and style after locale resolution";
  let arguments = (ins Dyn_ValueType:$options);
  let results = (outs Dyn_ValueType:$result);
  let assemblyFormat = "$options attr-dict";
}

def Dyn_IntlListAtLocaleOp : Dyn_Op<"intl.list_at_locale"> {
  let summary = "Format a synchronous iterable of strings at the resolved locale";
  let arguments = (ins Dyn_ValueType:$locale, Dyn_ValueType:$options,
                       Dyn_ValueType:$iterable, UnitAttr:$parts);
  let results = (outs Dyn_ValueType:$result);
  let assemblyFormat = "$locale `,` $options `,` $iterable attr-dict";
}

def Dyn_IntlListValueOp : Dyn_Op<"intl.list_value"> {
  let summary = "Materialize the realm's original Intl.ListFormat constructor";
  let results = (outs Dyn_ValueType:$result);
  let assemblyFormat = "attr-dict";
}
