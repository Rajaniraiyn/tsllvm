def Dyn_IntlLocaleConfigureOp : Dyn_Op<"intl.locale_configure"> {
  let summary = "Read Intl.Locale options and create its canonical locale tag";
  let arguments = (ins Dyn_ValueType:$tag, Dyn_ValueType:$options);
  let results = (outs Dyn_ValueType:$locale);
  let assemblyFormat = "$tag `,` $options attr-dict";
}

def Dyn_IntlLocaleInfoOp : Dyn_Op<"intl.locale_info"> {
  let summary = "Read the canonical locale's week or text information";
  let arguments = (ins Dyn_ValueType:$locale, UnitAttr:$week);
  let results = (outs Dyn_ValueType:$result);
  let assemblyFormat = "$locale attr-dict";
}
