def Dyn_IntlRelativeConfigureOp : Dyn_Op<"intl.relative_configure"> {
  let summary = "Resolve RelativeTimeFormat locales and constructor options";
  let arguments = (ins Dyn_ValueType:$locales, Dyn_ValueType:$options);
  let results = (outs Dyn_ValueType:$locale, Dyn_ValueType:$flags);
  let assemblyFormat = "$locales `,` $options attr-dict";
}

def Dyn_IntlRelativeAtLocaleOp : Dyn_Op<"intl.relative_at_locale"> {
  let summary = "Format a relative unit using resolved native locale and style";
  let arguments = (ins Dyn_ValueType:$locale, Dyn_ValueType:$flags,
                       Dyn_ValueType:$value, Dyn_ValueType:$unit, UnitAttr:$parts);
  let results = (outs Dyn_ValueType:$result);
  let assemblyFormat = "$locale `,` $flags `,` $value `,` $unit attr-dict";
}

def Dyn_IntlRelativeValueOp : Dyn_Op<"intl.relative_value"> {
  let summary = "Materialize the realm's original Intl.RelativeTimeFormat constructor";
  let results = (outs Dyn_ValueType:$result);
  let assemblyFormat = "attr-dict";
}
