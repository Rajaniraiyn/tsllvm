def Dyn_IntlLocaleConfigureOp : Dyn_Op<"intl.locale_configure"> {
  let summary = "Read Intl.Locale options and create its canonical locale tag";
  let arguments = (ins Dyn_ValueType:$tag, Dyn_ValueType:$options);
  let results = (outs Dyn_ValueType:$locale);
  let assemblyFormat = "$tag `,` $options attr-dict";
}
