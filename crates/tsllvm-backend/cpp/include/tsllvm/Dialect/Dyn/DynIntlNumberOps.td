def Dyn_IntlNumberConfigureOp : Dyn_Op<"intl.number_configure"> {
  let summary = "Resolve NumberFormat locales and options before formatting";
  let arguments = (ins Dyn_ValueType:$locales, Dyn_ValueType:$options,
                       StrAttr:$service, UnitAttr:$retain_public_locale);
  let results = (outs Dyn_ValueType:$locale, Dyn_ValueType:$skeleton,
                       Dyn_ValueType:$public_locale);
  let assemblyFormat = "$locales `,` $options attr-dict";
}

def Dyn_IntlNumberRangeOp : Dyn_Op<"intl.number_range"> {
  let summary = "Format a NumberFormat range with the resolved formatter settings";
  let arguments = (ins Dyn_ValueType:$locale, Dyn_ValueType:$public_locale,
                       Dyn_ValueType:$skeleton, Dyn_ValueType:$start,
                       Dyn_ValueType:$end, UnitAttr:$parts);
  let results = (outs Dyn_ValueType:$result);
  let assemblyFormat = "$locale `,` $public_locale `,` $skeleton `,` $start `,` $end attr-dict";
}

def Dyn_IntlNumberConfiguredOp : Dyn_Op<"intl.number_configured"> {
  let summary = "Format a mathematical value with runtime NumberFormat settings";
  let arguments = (ins Dyn_ValueType:$locale, Dyn_ValueType:$skeleton,
                       Dyn_ValueType:$value, UnitAttr:$parts);
  let results = (outs Dyn_ValueType:$result);
  let assemblyFormat = "$locale `,` $skeleton `,` $value attr-dict";
}

def Dyn_IntlNumberValueOp : Dyn_Op<"intl.number_value"> {
  let summary = "Materialize the realm's original Intl.NumberFormat constructor";
  let results = (outs Dyn_ValueType:$result);
  let assemblyFormat = "attr-dict";
}
