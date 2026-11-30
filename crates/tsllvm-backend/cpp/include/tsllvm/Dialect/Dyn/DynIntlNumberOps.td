def Dyn_IntlNumberConfigureOp : Dyn_Op<"intl.number_configure"> {
  let summary = "Resolve NumberFormat locales and options before formatting";
  let arguments = (ins Dyn_ValueType:$locales, Dyn_ValueType:$options,
                       StrAttr:$service);
  let results = (outs Dyn_ValueType:$locale, Dyn_ValueType:$skeleton);
  let assemblyFormat = "$locales `,` $options attr-dict";
}

def Dyn_IntlNumberConfiguredOp : Dyn_Op<"intl.number_configured"> {
  let summary = "Format a mathematical value with runtime NumberFormat settings";
  let arguments = (ins Dyn_ValueType:$locale, Dyn_ValueType:$skeleton,
                       Dyn_ValueType:$value, UnitAttr:$parts);
  let results = (outs Dyn_ValueType:$result);
  let assemblyFormat = "$locale `,` $skeleton `,` $value attr-dict";
}
