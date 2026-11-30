def Dyn_IntlPluralConfigureOp : Dyn_Op<"intl.plural_configure"> {
  let summary = "Resolve PluralRules locale, precision and rule type";
  let arguments = (ins Dyn_ValueType:$locales, Dyn_ValueType:$options);
  let results = (outs Dyn_ValueType:$locale, Dyn_ValueType:$skeleton,
                       Dyn_ValueType:$ordinal);
  let assemblyFormat = "$locales `,` $options attr-dict";
}

def Dyn_IntlPluralAtLocaleOp : Dyn_Op<"intl.plural_at_locale"> {
  let summary = "Select a cardinal or ordinal category for the rounded input";
  let arguments = (ins Dyn_ValueType:$locale, Dyn_ValueType:$skeleton,
                       Dyn_ValueType:$ordinal, Dyn_ValueType:$value);
  let results = (outs Dyn_ValueType:$result);
  let assemblyFormat = "$locale `,` $skeleton `,` $ordinal `,` $value attr-dict";
}

def Dyn_IntlPluralRangeOp : Dyn_Op<"intl.plural_range"> {
  let summary = "Select a CLDR plural range category for two rounded numbers";
  let arguments = (ins Dyn_ValueType:$locale, Dyn_ValueType:$skeleton,
                       Dyn_ValueType:$ordinal, Dyn_ValueType:$start,
                       Dyn_ValueType:$end);
  let results = (outs Dyn_ValueType:$result);
  let assemblyFormat = "$locale `,` $skeleton `,` $ordinal `,` $start `,` $end attr-dict";
}

def Dyn_IntlPluralValueOp : Dyn_Op<"intl.plural_value"> {
  let summary = "Materialize the realm's original Intl.PluralRules constructor";
  let results = (outs Dyn_ValueType:$result);
  let assemblyFormat = "attr-dict";
}
