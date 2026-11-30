def Dyn_IntlDateConfigureOp : Dyn_Op<"intl.date_configure"> {
  let summary = "Resolve DateTimeFormat locales, zone and constructor options";
  let arguments = (ins Dyn_ValueType:$locales, Dyn_ValueType:$options);
  let results = (outs Dyn_ValueType:$locale, Dyn_ValueType:$fields,
                       Dyn_ValueType:$zone, Dyn_ValueType:$flags);
  let assemblyFormat = "$locales `,` $options attr-dict";
}

def Dyn_IntlDateConfiguredOp : Dyn_Op<"intl.date_configured"> {
  let summary = "Format an instant with resolved DateTimeFormat options";
  let arguments = (ins Dyn_ValueType:$locale, Dyn_ValueType:$fields,
                       Dyn_ValueType:$zone, Dyn_ValueType:$flags,
                       Dyn_ValueType:$value, UnitAttr:$parts);
  let results = (outs Dyn_ValueType:$result);
  let assemblyFormat = "$locale `,` $fields `,` $zone `,` $flags `,` $value attr-dict";
}

def Dyn_IntlDateMethodOptionsOp : Dyn_Op<"intl.date_method_options"> {
  let summary = "Format a Date internal time with its locale method defaults";
  let arguments = (ins Dyn_ValueType:$receiver, Dyn_ValueType:$locales,
                       Dyn_ValueType:$options, I32Attr:$mode);
  let results = (outs Dyn_ValueType:$result);
  let assemblyFormat = "$receiver `,` $locales `,` $options `,` $mode attr-dict";
}

def Dyn_IntlDateRangeOp : Dyn_Op<"intl.date_range"> {
  let summary = "Format two instants with resolved DateTimeFormat options";
  let arguments = (ins Dyn_ValueType:$locale, Dyn_ValueType:$fields,
                       Dyn_ValueType:$zone, Dyn_ValueType:$flags,
                       Dyn_ValueType:$start, Dyn_ValueType:$end, UnitAttr:$parts);
  let results = (outs Dyn_ValueType:$result);
  let assemblyFormat = "$locale `,` $fields `,` $zone `,` $flags `,` $start `,` $end attr-dict";
}

def Dyn_IntlDateValueOp : Dyn_Op<"intl.date_value"> {
  let summary = "Materialize the realm's original Intl.DateTimeFormat constructor";
  let results = (outs Dyn_ValueType:$result);
  let assemblyFormat = "attr-dict";
}
